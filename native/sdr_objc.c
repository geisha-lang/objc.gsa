/*
 * Sidra Objective-C Runtime & Apple Blocks ABI Bridge (`objc.sdr`)
 *
 * Self-contained C11 bridge for Apple platforms (macOS / iOS / iOS Simulator).
 * Forward-declares the public Sidra GC FFI symbols (`gc_foreign_ptr_new`,
 * `gc_handle_free`) so this package compiles standalone outside `sidra.sdr`.
 * On non-Apple platforms, compiles to harmless stubs for cross-platform checks.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef void (*gc_cleanup_fn)(void *arg);
extern void *gc_foreign_ptr_new(void *raw_ptr, gc_cleanup_fn fn, size_t external_bytes);
extern void gc_handle_free(int64_t handle);

int32_t sdr_objc_ptr_is_null(const void *p)
{
    return p == NULL ? 1 : 0;
}

#if defined(__APPLE__)

#include <dispatch/dispatch.h>
#include <objc/message.h>
#include <objc/objc.h>
#include <objc/runtime.h>
#include <pthread.h>

extern void *objc_retain(void *obj);
extern void objc_release(void *obj);
extern id objc_initWeak(id *location, id val);
extern id objc_loadWeakRetained(id *location);
extern void objc_destroyWeak(id *location);
extern void *objc_autoreleasePoolPush(void);
extern void objc_autoreleasePoolPop(void *pool);

/* Official Apple Blocks runtime symbols (libSystem / libclosure) */
extern void *_NSConcreteStackBlock[32];
extern void *_Block_copy(const void *aBlock);
extern void _Block_release(const void *aBlock);

void *sdr_objc_autorelease_push(void)
{
    return objc_autoreleasePoolPush();
}

void sdr_objc_autorelease_pop(void *pool)
{
    objc_autoreleasePoolPop(pool);
}

void *sdr_objc_retain_foreign(void *obj, int64_t external_bytes)
{
    if (obj == NULL) return gc_foreign_ptr_new(NULL, NULL, 0);
    objc_retain(obj);
    return gc_foreign_ptr_new(obj, (gc_cleanup_fn)objc_release,
                              external_bytes > 0 ? (size_t)external_bytes : 0);
}

void *sdr_objc_adopt_foreign(void *obj, int64_t external_bytes)
{
    if (obj == NULL) return gc_foreign_ptr_new(NULL, NULL, 0);
    return gc_foreign_ptr_new(obj, (gc_cleanup_fn)objc_release,
                              external_bytes > 0 ? (size_t)external_bytes : 0);
}

static void sdr_weak_cell_cleanup(void *p)
{
    if (p != NULL) {
        objc_destroyWeak((id *)p);
        free(p);
    }
}

void *sdr_objc_weak_new(void *obj)
{
    if (obj == NULL) return gc_foreign_ptr_new(NULL, NULL, 0);
    id *slot = (id *)calloc(1, sizeof(id));
    if (slot == NULL) abort();
    objc_initWeak(slot, (id)obj);
    return gc_foreign_ptr_new(slot, sdr_weak_cell_cleanup, sizeof(id));
}

void *sdr_objc_weak_load(void *slot)
{
    if (slot == NULL) return NULL;
    return (void *)objc_loadWeakRetained((id *)slot);
}

void *sdr_objc_adopt_nsdata(void *obj)
{
    if (obj == NULL) return gc_foreign_ptr_new(NULL, NULL, 0);
    SEL lenSel = sel_registerName("length");
    typedef uint64_t (*len_fn)(id, SEL);
    uint64_t n = ((len_fn)objc_msgSend)((id)obj, lenSel);
    return gc_foreign_ptr_new(obj, (gc_cleanup_fn)objc_release, 64 + (size_t)n);
}

void *sdr_objc_retain_nsdata(void *obj)
{
    if (obj == NULL) return gc_foreign_ptr_new(NULL, NULL, 0);
    objc_retain(obj);
    SEL lenSel = sel_registerName("length");
    typedef uint64_t (*len_fn)(id, SEL);
    uint64_t n = ((len_fn)objc_msgSend)((id)obj, lenSel);
    return gc_foreign_ptr_new(obj, (gc_cleanup_fn)objc_release, 64 + (size_t)n);
}

void *sdr_objc_nsstring_from_utf8_data(void *nsdata)
{
    if (nsdata == NULL) return NULL;
    Class nsStrCls = objc_getClass("NSString");
    if (nsStrCls == Nil) return NULL;
    typedef id (*alloc_fn)(id, SEL);
    typedef id (*init_fn)(id, SEL, id, uint64_t);
    id alloc = ((alloc_fn)objc_msgSend)((id)nsStrCls, sel_registerName("alloc"));
    if (alloc == nil) return NULL;
    /* NSUTF8StringEncoding == 4 */
    id s = ((init_fn)objc_msgSend)(alloc, sel_registerName("initWithData:encoding:"), (id)nsdata, 4ULL);
    return (void *)s;
}

void *sdr_objc_nsstring_from_utf8_len(const char *utf8, int64_t len)
{
    if (utf8 == NULL || len < 0) {
        utf8 = "";
        len = 0;
    }
    Class nsStrCls = objc_getClass("NSString");
    if (nsStrCls == Nil) return NULL;
    typedef id (*alloc_fn)(id, SEL);
    typedef id (*init_bytes_fn)(id, SEL, const void *, uint64_t, uint64_t);
    id alloc = ((alloc_fn)objc_msgSend)((id)nsStrCls, sel_registerName("alloc"));
    if (alloc == nil) return NULL;
    /* NSUTF8StringEncoding == 4; returns pure +1 owned NSString without touching autoreleasepool */
    id s = ((init_bytes_fn)objc_msgSend)(
        alloc, sel_registerName("initWithBytes:length:encoding:"),
        (const void *)utf8, (uint64_t)len, 4ULL
    );
    return (void *)s;
}

void *sdr_objc_nsstring_from_utf8(const char *utf8)
{
    if (utf8 == NULL) utf8 = "";
    return sdr_objc_nsstring_from_utf8_len(utf8, (int64_t)strlen(utf8));
}

const char *sdr_objc_nsstring_to_utf8(void *nsstr)
{
    if (nsstr == NULL) return "";
    SEL sel = sel_registerName("UTF8String");
    typedef const char *(*msg_fn)(id, SEL);
    const char *cstr = ((msg_fn)objc_msgSend)((id)nsstr, sel);
    return cstr != NULL ? cstr : "";
}

int32_t sdr_objc_add_protocol(void *cls, const char *proto_name)
{
    if (cls == NULL || proto_name == NULL) return 0;
    Protocol *p = objc_getProtocol(proto_name);
    if (p == NULL) return 0;
    return class_addProtocol((Class)cls, p) ? 1 : 0;
}

/* ---- Auto-releasing Associated GC Handle Box ---- */

static pthread_once_t g_assoc_box_once = PTHREAD_ONCE_INIT;
static Class g_assoc_box_cls = Nil;
static Ivar g_assoc_box_ivar = NULL;

static void sdr_assoc_box_dealloc(id self, SEL _cmd)
{
    if (g_assoc_box_ivar != NULL) {
        ptrdiff_t off = ivar_getOffset(g_assoc_box_ivar);
        int64_t *slot = (int64_t *)((char *)self + off);
        int64_t h = *slot;
        *slot = 0;
        if (h != 0) {
            gc_handle_free(h);
        }
    }
    struct objc_super sup;
    sup.receiver = self;
    sup.super_class = objc_getClass("NSObject");
    typedef void (*super_fn)(struct objc_super *, SEL);
    ((super_fn)objc_msgSendSuper)(&sup, _cmd);
}

static void init_assoc_box_class(void)
{
    Class nsObj = objc_getClass("NSObject");
    if (nsObj == Nil) return;
    Class cls = objc_allocateClassPair(nsObj, "SidraAssocHandleBox", 0);
    if (cls == Nil) {
        g_assoc_box_cls = objc_getClass("SidraAssocHandleBox");
        if (g_assoc_box_cls != Nil) {
            g_assoc_box_ivar = class_getInstanceVariable(g_assoc_box_cls, "_sdr_handle");
        }
        return;
    }
    class_addIvar(cls, "_sdr_handle", sizeof(int64_t), 3, "q");
    class_addMethod(cls, sel_registerName("dealloc"), (IMP)sdr_assoc_box_dealloc, "v@:");
    objc_registerClassPair(cls);
    g_assoc_box_cls = cls;
    g_assoc_box_ivar = class_getInstanceVariable(cls, "_sdr_handle");
}

void sdr_objc_set_associated_handle(void *obj, const void *key, int64_t handle)
{
    if (obj == NULL || key == NULL) {
        if (handle != 0) gc_handle_free(handle);
        return;
    }
    if (handle == 0) {
        objc_setAssociatedObject((id)obj, key, nil, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        return;
    }
    pthread_once(&g_assoc_box_once, init_assoc_box_class);
    if (g_assoc_box_cls == Nil || g_assoc_box_ivar == NULL) {
        gc_handle_free(handle);
        return;
    }
    typedef id (*alloc_fn)(id, SEL);
    id box = ((alloc_fn)objc_msgSend)((id)g_assoc_box_cls, sel_registerName("alloc"));
    box = ((alloc_fn)objc_msgSend)(box, sel_registerName("init"));
    if (box == nil) {
        gc_handle_free(handle);
        return;
    }
    ptrdiff_t off = ivar_getOffset(g_assoc_box_ivar);
    *(int64_t *)((char *)box + off) = handle;
    objc_setAssociatedObject((id)obj, key, box, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    objc_release(box);
}

int64_t sdr_objc_get_associated_handle(void *obj, const void *key)
{
    if (obj == NULL || key == NULL) return 0;
    pthread_once(&g_assoc_box_once, init_assoc_box_class);
    if (g_assoc_box_ivar == NULL) return 0;
    id box = objc_getAssociatedObject((id)obj, key);
    if (box == nil) return 0;
    ptrdiff_t off = ivar_getOffset(g_assoc_box_ivar);
    return *(int64_t *)((char *)box + off);
}

/* ---- Multi-hook LIFO Dealloc Callback Box (objcOnDealloc / ObjcScope / DeallocProbe) ---- */

typedef struct sdr_dealloc_hook_node {
    void (*trampoline)(int64_t);
    int64_t gc_handle;
    struct sdr_dealloc_hook_node *next;
} sdr_dealloc_hook_node_t;

static pthread_once_t g_dealloc_box_once = PTHREAD_ONCE_INIT;
static pthread_mutex_t g_dealloc_box_mu = PTHREAD_MUTEX_INITIALIZER;
static Class g_dealloc_box_cls = Nil;
static Ivar g_dealloc_box_ivar = NULL;
static char g_dealloc_hook_assoc_key = 0;

static void sdr_dealloc_box_dealloc(id self, SEL _cmd)
{
    sdr_dealloc_hook_node_t *head = NULL;
    if (g_dealloc_box_ivar != NULL) {
        ptrdiff_t off = ivar_getOffset(g_dealloc_box_ivar);
        pthread_mutex_lock(&g_dealloc_box_mu);
        sdr_dealloc_hook_node_t **slot = (sdr_dealloc_hook_node_t **)((char *)self + off);
        head = *slot;
        *slot = NULL;
        pthread_mutex_unlock(&g_dealloc_box_mu);
    }
    if (head != NULL) {
        void *pool = objc_autoreleasePoolPush();
        while (head != NULL) {
            sdr_dealloc_hook_node_t *cur = head;
            head = cur->next;
            void (*tramp)(int64_t) = cur->trampoline;
            int64_t h = cur->gc_handle;
            free(cur);
            if (tramp != NULL) {
                tramp(h);
            }
            if (h != 0) {
                gc_handle_free(h);
            }
        }
        objc_autoreleasePoolPop(pool);
    }
    struct objc_super sup;
    sup.receiver = self;
    sup.super_class = objc_getClass("NSObject");
    typedef void (*super_fn)(struct objc_super *, SEL);
    ((super_fn)objc_msgSendSuper)(&sup, _cmd);
}

static void init_dealloc_box_class(void)
{
    Class nsObj = objc_getClass("NSObject");
    if (nsObj == Nil) return;
    Class cls = objc_allocateClassPair(nsObj, "SidraDeallocHookBox", 0);
    if (cls == Nil) {
        g_dealloc_box_cls = objc_getClass("SidraDeallocHookBox");
        if (g_dealloc_box_cls != Nil) {
            g_dealloc_box_ivar = class_getInstanceVariable(g_dealloc_box_cls, "_sdr_hooks");
        }
        return;
    }
    class_addIvar(cls, "_sdr_hooks", sizeof(void *), 3, "^v");
    class_addMethod(cls, sel_registerName("dealloc"), (IMP)sdr_dealloc_box_dealloc, "v@:");
    objc_registerClassPair(cls);
    g_dealloc_box_cls = cls;
    g_dealloc_box_ivar = class_getInstanceVariable(cls, "_sdr_hooks");
}

void sdr_objc_add_dealloc_hook(void *obj, void *trampoline, int64_t gc_handle)
{
    if (obj == NULL || trampoline == NULL) {
        if (gc_handle != 0) gc_handle_free(gc_handle);
        return;
    }
    pthread_once(&g_dealloc_box_once, init_dealloc_box_class);
    if (g_dealloc_box_cls == Nil || g_dealloc_box_ivar == NULL) {
        if (gc_handle != 0) gc_handle_free(gc_handle);
        return;
    }
    sdr_dealloc_hook_node_t *node = (sdr_dealloc_hook_node_t *)malloc(sizeof(sdr_dealloc_hook_node_t));
    if (node == NULL) abort();
    node->trampoline = (void (*)(int64_t))trampoline;
    node->gc_handle = gc_handle;

    ptrdiff_t off = ivar_getOffset(g_dealloc_box_ivar);
    pthread_mutex_lock(&g_dealloc_box_mu);
    id box = objc_getAssociatedObject((id)obj, &g_dealloc_hook_assoc_key);
    if (box == nil) {
        typedef id (*alloc_fn)(id, SEL);
        box = ((alloc_fn)objc_msgSend)((id)g_dealloc_box_cls, sel_registerName("alloc"));
        box = ((alloc_fn)objc_msgSend)(box, sel_registerName("init"));
        if (box == nil) {
            pthread_mutex_unlock(&g_dealloc_box_mu);
            free(node);
            if (gc_handle != 0) gc_handle_free(gc_handle);
            return;
        }
        *(sdr_dealloc_hook_node_t **)((char *)box + off) = NULL;
        objc_setAssociatedObject((id)obj, &g_dealloc_hook_assoc_key, box, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        objc_release(box);
    }
    sdr_dealloc_hook_node_t **slot = (sdr_dealloc_hook_node_t **)((char *)box + off);
    node->next = *slot;
    *slot = node;
    pthread_mutex_unlock(&g_dealloc_box_mu);
}

/* ---- Objective-C Block ABI Bridge (refcounted + GC-handle rooted) ---- */

#define SDR_BLOCK_HAS_COPY_DISPOSE (1 << 25)

typedef struct sdr_block_desc {
    unsigned long reserved;
    unsigned long size;
    void (*copy_helper)(void *dst, void *src);
    void (*dispose_helper)(void *src);
} sdr_block_desc_t;

typedef struct sdr_block_state {
    int64_t gc_handle;
    void *trampoline;
    int32_t refcount;
} sdr_block_state_t;

typedef struct sdr_block_literal {
    void *isa;
    int flags;
    int reserved;
    void *invoke;
    sdr_block_desc_t *descriptor;
    sdr_block_state_t *state;
} sdr_block_literal_t;

static void sdr_block_copy_helper(void *dst, void *src)
{
    sdr_block_literal_t *d = (sdr_block_literal_t *)dst;
    sdr_block_literal_t *s = (sdr_block_literal_t *)src;
    d->state = s->state;
    if (d->state != NULL) {
        __atomic_add_fetch(&d->state->refcount, 1, __ATOMIC_RELAXED);
    }
}

static void sdr_block_dispose_helper(void *src)
{
    sdr_block_literal_t *s = (sdr_block_literal_t *)src;
    sdr_block_state_t *st = s->state;
    if (st != NULL) {
        if (__atomic_sub_fetch(&st->refcount, 1, __ATOMIC_ACQ_REL) == 0) {
            if (st->gc_handle != 0) {
                gc_handle_free(st->gc_handle);
            }
            free(st);
        }
    }
}

static sdr_block_desc_t g_gs_block_desc = {
    0,
    sizeof(sdr_block_literal_t),
    sdr_block_copy_helper,
    sdr_block_dispose_helper
};

static void *sdr_block_wrap_heap(void *invoke_fn, void *trampoline, int64_t gc_handle)
{
    sdr_block_state_t *st = (sdr_block_state_t *)malloc(sizeof(sdr_block_state_t));
    if (st == NULL) abort();
    st->gc_handle = gc_handle;
    st->trampoline = trampoline;
    st->refcount = 1;

    sdr_block_literal_t stack_blk;
    stack_blk.isa = _NSConcreteStackBlock;
    stack_blk.flags = SDR_BLOCK_HAS_COPY_DISPOSE;
    stack_blk.reserved = 0;
    stack_blk.invoke = invoke_fn;
    stack_blk.descriptor = &g_gs_block_desc;
    stack_blk.state = st;

    void *heap_blk = _Block_copy(&stack_blk);
    /* Drop initial stack ref; heap_blk now holds the sole reference */
    if (__atomic_sub_fetch(&st->refcount, 1, __ATOMIC_ACQ_REL) == 0) {
        if (st->gc_handle != 0) gc_handle_free(st->gc_handle);
        free(st);
        return gc_foreign_ptr_new(NULL, NULL, 0);
    }
    return gc_foreign_ptr_new(heap_blk, (gc_cleanup_fn)_Block_release,
                              sizeof(sdr_block_literal_t) + sizeof(sdr_block_state_t));
}

static void sdr_blk_inv_0(void *blk)
{
    sdr_block_state_t *st = ((sdr_block_literal_t *)blk)->state;
    if (st == NULL || st->trampoline == NULL) return;
    void *pool = objc_autoreleasePoolPush();
    typedef void (*cb_t)(int64_t);
    ((cb_t)st->trampoline)(st->gc_handle);
    objc_autoreleasePoolPop(pool);
}

static void sdr_blk_inv_1p(void *blk, void *a0)
{
    sdr_block_state_t *st = ((sdr_block_literal_t *)blk)->state;
    if (st == NULL || st->trampoline == NULL) return;
    void *pool = objc_autoreleasePoolPush();
    typedef void (*cb_t)(int64_t, void *);
    ((cb_t)st->trampoline)(st->gc_handle, a0);
    objc_autoreleasePoolPop(pool);
}

static void sdr_blk_inv_2p(void *blk, void *a0, void *a1)
{
    sdr_block_state_t *st = ((sdr_block_literal_t *)blk)->state;
    if (st == NULL || st->trampoline == NULL) return;
    void *pool = objc_autoreleasePoolPush();
    typedef void (*cb_t)(int64_t, void *, void *);
    ((cb_t)st->trampoline)(st->gc_handle, a0, a1);
    objc_autoreleasePoolPop(pool);
}

static void sdr_blk_inv_1i64(void *blk, int64_t a0)
{
    sdr_block_state_t *st = ((sdr_block_literal_t *)blk)->state;
    if (st == NULL || st->trampoline == NULL) return;
    void *pool = objc_autoreleasePoolPush();
    typedef void (*cb_t)(int64_t, int64_t);
    ((cb_t)st->trampoline)(st->gc_handle, a0);
    objc_autoreleasePoolPop(pool);
}

static void sdr_blk_inv_1b(void *blk, bool a0)
{
    sdr_block_state_t *st = ((sdr_block_literal_t *)blk)->state;
    if (st == NULL || st->trampoline == NULL) return;
    void *pool = objc_autoreleasePoolPush();
    typedef void (*cb_t)(int64_t, int32_t);
    ((cb_t)st->trampoline)(st->gc_handle, a0 ? 1 : 0);
    objc_autoreleasePoolPop(pool);
}

void *sdr_objc_block_new_0(void *trampoline, int64_t gc_handle)
{
    return sdr_block_wrap_heap((void *)sdr_blk_inv_0, trampoline, gc_handle);
}

void *sdr_objc_block_new_1p(void *trampoline, int64_t gc_handle)
{
    return sdr_block_wrap_heap((void *)sdr_blk_inv_1p, trampoline, gc_handle);
}

void *sdr_objc_block_new_2p(void *trampoline, int64_t gc_handle)
{
    return sdr_block_wrap_heap((void *)sdr_blk_inv_2p, trampoline, gc_handle);
}

void *sdr_objc_block_new_1i64(void *trampoline, int64_t gc_handle)
{
    return sdr_block_wrap_heap((void *)sdr_blk_inv_1i64, trampoline, gc_handle);
}

void *sdr_objc_block_new_1b(void *trampoline, int64_t gc_handle)
{
    return sdr_block_wrap_heap((void *)sdr_blk_inv_1b, trampoline, gc_handle);
}

void *sdr_objc_block_new_custom(void *custom_invoke, int64_t gc_handle)
{
    return sdr_block_wrap_heap(custom_invoke, NULL, gc_handle);
}

int64_t sdr_objc_block_get_handle(void *blk)
{
    if (blk == NULL) return 0;
    sdr_block_state_t *st = ((sdr_block_literal_t *)blk)->state;
    return st != NULL ? st->gc_handle : 0;
}

/* ---- Grand Central Dispatch (GC-managed DispatchQueue + per-task @autoreleasepool) ---- */

typedef struct sdr_gcd_task {
    void (*trampoline)(int64_t);
    int64_t gc_handle;
} sdr_gcd_task_t;

static void sdr_gcd_invoke_and_free(void *ctx)
{
    sdr_gcd_task_t *t = (sdr_gcd_task_t *)ctx;
    if (t == NULL) return;
    void (*tramp)(int64_t) = t->trampoline;
    int64_t h = t->gc_handle;
    free(t);
    void *pool = objc_autoreleasePoolPush();
    if (tramp != NULL) {
        tramp(h);
    }
    objc_autoreleasePoolPop(pool);
    if (h != 0) {
        gc_handle_free(h);
    }
}

static void sdr_dispatch_queue_release(void *q)
{
    if (q != NULL) {
        dispatch_release((dispatch_queue_t)q);
    }
}

void *sdr_objc_dispatch_queue_serial_new(const char *label, int32_t qos_class)
{
    qos_class_t qos = QOS_CLASS_UTILITY;
    switch (qos_class) {
        case 0: qos = QOS_CLASS_BACKGROUND; break;
        case 1: qos = QOS_CLASS_UTILITY; break;
        case 2: qos = QOS_CLASS_DEFAULT; break;
        case 3: qos = QOS_CLASS_USER_INITIATED; break;
        case 4: qos = QOS_CLASS_USER_INTERACTIVE; break;
        default: qos = QOS_CLASS_UTILITY; break;
    }
    dispatch_queue_attr_t attr = dispatch_queue_attr_make_with_autorelease_frequency(
        DISPATCH_QUEUE_SERIAL, DISPATCH_AUTORELEASE_FREQUENCY_WORK_ITEM
    );
    attr = dispatch_queue_attr_make_with_qos_class(attr, qos, 0);
    dispatch_queue_t q = dispatch_queue_create(label != NULL ? label : "sidra.serial", attr);
    if (q == NULL) return gc_foreign_ptr_new(NULL, NULL, 0);
    return gc_foreign_ptr_new((void *)q, sdr_dispatch_queue_release, 256);
}

void sdr_objc_dispatch_main_async(void *trampoline, int64_t gc_handle)
{
    sdr_gcd_task_t *t = (sdr_gcd_task_t *)malloc(sizeof(sdr_gcd_task_t));
    if (t == NULL) {
        if (gc_handle != 0) gc_handle_free(gc_handle);
        return;
    }
    t->trampoline = (void (*)(int64_t))trampoline;
    t->gc_handle = gc_handle;
    dispatch_async_f(dispatch_get_main_queue(), t, sdr_gcd_invoke_and_free);
}

void sdr_objc_dispatch_main_after_ms(int64_t delay_ms, void *trampoline, int64_t gc_handle)
{
    sdr_gcd_task_t *t = (sdr_gcd_task_t *)malloc(sizeof(sdr_gcd_task_t));
    if (t == NULL) {
        if (gc_handle != 0) gc_handle_free(gc_handle);
        return;
    }
    t->trampoline = (void (*)(int64_t))trampoline;
    t->gc_handle = gc_handle;
    int64_t ns = (delay_ms > 0 ? delay_ms : 0) * 1000000LL;
    dispatch_after_f(dispatch_time(DISPATCH_TIME_NOW, ns), dispatch_get_main_queue(), t, sdr_gcd_invoke_and_free);
}

void sdr_objc_dispatch_async_on(void *queue, void *trampoline, int64_t gc_handle)
{
    if (queue == NULL) {
        sdr_objc_dispatch_main_async(trampoline, gc_handle);
        return;
    }
    sdr_gcd_task_t *t = (sdr_gcd_task_t *)malloc(sizeof(sdr_gcd_task_t));
    if (t == NULL) {
        if (gc_handle != 0) gc_handle_free(gc_handle);
        return;
    }
    t->trampoline = (void (*)(int64_t))trampoline;
    t->gc_handle = gc_handle;
    dispatch_async_f((dispatch_queue_t)queue, t, sdr_gcd_invoke_and_free);
}

void sdr_objc_dispatch_sync_on(void *queue, void *trampoline, int64_t gc_handle)
{
    if (queue == NULL) {
        void *pool = objc_autoreleasePoolPush();
        if (trampoline != NULL) ((void (*)(int64_t))trampoline)(gc_handle);
        objc_autoreleasePoolPop(pool);
        if (gc_handle != 0) gc_handle_free(gc_handle);
        return;
    }
    sdr_gcd_task_t *t = (sdr_gcd_task_t *)malloc(sizeof(sdr_gcd_task_t));
    if (t == NULL) {
        if (gc_handle != 0) gc_handle_free(gc_handle);
        return;
    }
    t->trampoline = (void (*)(int64_t))trampoline;
    t->gc_handle = gc_handle;
    dispatch_sync_f((dispatch_queue_t)queue, t, sdr_gcd_invoke_and_free);
}

#else

void *sdr_objc_autorelease_push(void) { return NULL; }
void sdr_objc_autorelease_pop(void *pool) { (void)pool; }
void *sdr_objc_retain_foreign(void *obj, int64_t external_bytes) { (void)obj; (void)external_bytes; return NULL; }
void *sdr_objc_adopt_foreign(void *obj, int64_t external_bytes) { (void)obj; (void)external_bytes; return NULL; }
void *sdr_objc_weak_new(void *obj) { (void)obj; return NULL; }
void *sdr_objc_weak_load(void *slot) { (void)slot; return NULL; }
void *sdr_objc_adopt_nsdata(void *obj) { (void)obj; return NULL; }
void *sdr_objc_retain_nsdata(void *obj) { (void)obj; return NULL; }
void *sdr_objc_nsstring_from_utf8_len(const char *utf8, int64_t len) { (void)utf8; (void)len; return NULL; }
void *sdr_objc_nsstring_from_utf8(const char *utf8) { (void)utf8; return NULL; }
void *sdr_objc_nsstring_from_utf8_data(void *nsdata) { (void)nsdata; return NULL; }
const char *sdr_objc_nsstring_to_utf8(void *nsstr) { (void)nsstr; return ""; }
int32_t sdr_objc_add_protocol(void *cls, const char *proto_name) { (void)cls; (void)proto_name; return 0; }
void sdr_objc_set_associated_handle(void *obj, const void *key, int64_t handle) { (void)obj; (void)key; if (handle != 0) gc_handle_free(handle); }
int64_t sdr_objc_get_associated_handle(void *obj, const void *key) { (void)obj; (void)key; return 0; }
void sdr_objc_add_dealloc_hook(void *obj, void *trampoline, int64_t gc_handle) { (void)obj; (void)trampoline; if (gc_handle != 0) gc_handle_free(gc_handle); }
void *sdr_objc_block_new_0(void *trampoline, int64_t gc_handle) { (void)trampoline; if (gc_handle != 0) gc_handle_free(gc_handle); return NULL; }
void *sdr_objc_block_new_1p(void *trampoline, int64_t gc_handle) { (void)trampoline; if (gc_handle != 0) gc_handle_free(gc_handle); return NULL; }
void *sdr_objc_block_new_2p(void *trampoline, int64_t gc_handle) { (void)trampoline; if (gc_handle != 0) gc_handle_free(gc_handle); return NULL; }
void *sdr_objc_block_new_1i64(void *trampoline, int64_t gc_handle) { (void)trampoline; if (gc_handle != 0) gc_handle_free(gc_handle); return NULL; }
void *sdr_objc_block_new_1b(void *trampoline, int64_t gc_handle) { (void)trampoline; if (gc_handle != 0) gc_handle_free(gc_handle); return NULL; }
void *sdr_objc_block_new_custom(void *custom_invoke, int64_t gc_handle) { (void)custom_invoke; if (gc_handle != 0) gc_handle_free(gc_handle); return NULL; }
int64_t sdr_objc_block_get_handle(void *blk) { (void)blk; return 0; }
void *sdr_objc_dispatch_queue_serial_new(const char *label, int32_t qos_class) { (void)label; (void)qos_class; return NULL; }
void sdr_objc_dispatch_main_async(void *trampoline, int64_t gc_handle) { (void)trampoline; if (gc_handle != 0) gc_handle_free(gc_handle); }
void sdr_objc_dispatch_main_after_ms(int64_t delay_ms, void *trampoline, int64_t gc_handle) { (void)delay_ms; (void)trampoline; if (gc_handle != 0) gc_handle_free(gc_handle); }
void sdr_objc_dispatch_async_on(void *queue, void *trampoline, int64_t gc_handle) { (void)queue; (void)trampoline; if (gc_handle != 0) gc_handle_free(gc_handle); }
void sdr_objc_dispatch_sync_on(void *queue, void *trampoline, int64_t gc_handle) { (void)queue; (void)trampoline; if (gc_handle != 0) gc_handle_free(gc_handle); }

#endif

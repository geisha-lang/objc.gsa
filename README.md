# objc.sdr

Native Objective-C Runtime & Apple Blocks ABI bridge for Sidra (`macOS` / `iOS` / `iOS Simulator`).

## Features

- **GC-managed & `$Scoped` Objective-C handles**: `Id a`, `Ref a` (`$Scoped` zero-cost auto-borrow from `Id a`), `withRefFromRaw` (zero-retain `$Scoped` borrow from raw `Ptr` inside IMP callbacks), `WeakId a`, `Sel` (`@encode` `":"`), `Class` (`@encode` `"#"`), `ObjcSuper` / `withObjcSuper` (pure-Sidra `objc_msgSendSuper` without C shims), `idRetain`, `idAdopt`, `idAdoptNonNull`, `idRetainNonNull`, `withBoolErrorOut` / `withObjErrorOut` (lifting `NSError **` into Sidra `Result`), `weakId`, `weakIdLoad`, `withWeakId`, `withId`, `withAutoreleasePool`
- **`NSString` & `NSData` bridging**: `nsString` (direct `+1` `initWithBytes:length:encoding:`, zero autoreleasepool pollution), `fromNSString`, `fromNSStringPtr`, `idAdoptData`, `idRetainData`, `fromNSDataUtf8` (with true external byte accounting for Sidra's GC)
- **Managed GCD queues**: `DispatchQueue`, `dispatchQueueSerial` (`DISPATCH_AUTORELEASE_FREQUENCY_WORK_ITEM` + GC-managed `dispatch_release`), `dispatchMainAsync`, `dispatchMainAfterMs`, `dispatchAsync`, `dispatchSync` (each task wrapped in `@autoreleasepool`)
- **Dynamic ObjC subclassing & userland `@encode`**: `ObjcEncode`, `ObjcReturn`, `ObjcFields`, `ObjcPtrLike`, `ObjcMethodSig`, `objcMethodEncoding`, `objcMethodEncodingProxy`, `objcSelectorArity`, `objcEncodingArity`, `objcAddMethodAuto`, `objcAddMethodAutoChecked`, `ClassBuilder` / `StateKey` (`classBuilderNew`, `classBuilderAddMethod`, `classBuilderAddProtocol`, `classBuilderRegister`, `stateSet`, `stateGet`, `stateClear`), `objcAllocateClass`, `objcAddMethod`, `objcAddMethodTyped`, `objcAddProtocol`, `objcRegisterClass` (zero compiler ObjC intrinsics)
- **Pure-Sidra Apple SDK Binding Generator (`tools/objc-bindgen/`)**: Zero-dependency Sidra CLI scanning Xcode SDK Clang AST (`-fobjc-arc -ast-dump=json`) via zero-copy `sys.fs.withMmap` and generating strongly-typed macOS (`AppKit`/`Foundation`/`QuartzCore`) and iOS (`UIKit`/`Foundation`/`QuartzCore`) Sidra modules from a declarative `objc-bindgen.toml` manifest (Concept inheritance hierarchy, protocol Concepts, ARC `+1`/`+0` ownership, `_Nullable` → `Option`, `NSError **` → `Result`, `NS_ENUM`/`NS_OPTIONS` transparent newtypes, fused `alloc+init*` constructors, and ObjC Block closures)
- **Auto-releasing associated GC handles**: `objcSetAssocHandle`, `objcClearAssocHandle`, `objcSetAssocPinned`, `objcAttachPinned`, `objcGetAssocHandle`, `objcGetAssocPinned` (releases the Sidra GC root automatically when ObjC `dealloc` runs)
- **Scoped lifecycle & dealloc hooks**: `objcOnDealloc` (multi-hook LIFO `dealloc` callbacks on any ObjC instance), `ObjcScope` (`objcScopeNew`, `objcScopeAttach`, `objcScopeDispose`, `objcScopeOnDispose`, `objcScopeWithWeak`, `objcScopePinAssoc`, `objcScopeAdopt`, `objcScopeRetain` — deterministic LIFO teardown immune to immortal/leaked child ObjC objects), and `DeallocProbe` (`objcDeallocProbe`, `probeIsDeallocated`, `probeIsAlive`) for leak regression tests
- **Apple Objective-C Blocks ABI**: `objcBlock0`, `objcBlock1Ptr`, `objcBlock2Ptr`, `objcBlock1I64`, `objcBlock1Bool`, `objcBlockCustom` (refcounted `_Block_copy` / `_Block_release`, compatible with `libdispatch`, `AppKit`, `UIKit`, `ScreenCaptureKit`, `AVFoundation`, etc.)
- **Typed `objc_msgSend` helpers**: `msgSend0`, `msgSend1Ptr`, `msgSendVoid1Ptr`, `msgSendInt0`, etc. (for custom `extern data` struct signatures like `CGRect`, declare your own `extern "objc_msgSend" def ...`)

## Usage

Add via CLI:

```sh
sidra add https://github.com/sidra-lang/objc.sdr.git --as objc
```

Or in `sidra.toml`:

```toml
[deps]
objc = { git = "https://github.com/sidra-lang/objc.sdr.git", version = "0.1.0" }
```

```sidra
use objc.{withAutoreleasePool, nsString, fromNSString, objcBlock0}

def main(): Void = withAutoreleasePool(() -> {
    printLn(fromNSString(nsString("Hello from Sidra + Foundation")))
})
```

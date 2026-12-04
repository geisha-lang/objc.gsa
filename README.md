# objc.sdr

Native Objective-C Runtime & Apple Blocks ABI bridge for Sidra (`macOS` / `iOS` / `iOS Simulator`).

## Features

- **GC-managed Objective-C objects**: `Id a`, `WeakId a`, `idRetain`, `idAdopt`, `weakId`, `weakIdLoad`, `withWeakId`, `withId`, `withAutoreleasePool`
- **`NSString` & `NSData` bridging**: `nsString`, `fromNSString`, `fromNSStringPtr`, `idAdoptData`, `idRetainData`, `fromNSDataUtf8` (with true external byte accounting for Sidra's GC)
- **Managed GCD queues**: `DispatchQueue`, `dispatchQueueSerial` (`DISPATCH_AUTORELEASE_FREQUENCY_WORK_ITEM` + GC-managed `dispatch_release`), `dispatchMainAsync`, `dispatchMainAfterMs`, `dispatchAsync`, `dispatchSync` (each task wrapped in `@autoreleasepool`)
- **Dynamic ObjC subclassing & userland `@encode`**: `ObjcEncode`, `ObjcReturn`, `ObjcFields`, `ObjcPtrLike`, `ObjcMethodSig`, `objcMethodEncoding`, `objcMethodEncodingProxy`, `objcAllocateClass`, `objcAddMethod`, `objcAddMethodTyped`, `objcAddMethodAuto`, `objcAddProtocol`, `objcRegisterClass` (derive `extern data CGRect : ObjcEncode, ObjcReturn { ... }` via `std.generic.{Proxy, CStruct}`, zero compiler ObjC intrinsics; requires Sidra compiler with `std.generic.{Proxy, CStruct}` & `zeroext` C ABI)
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

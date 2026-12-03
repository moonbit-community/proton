# Proton Native

`moonbit-community/proton/internal/native` owns Proton's private MoonBit/native
boundary. Applications use the root `moonbit-community/proton` facade instead.

The private ownership layer uses Proton-owned `Runtime` and `Window` values.
The root facade does not expose these values or raw native handles.

Public value types live in `proton/types` and are re-exported by the root facade.
The facade and native layer share their definitions; platform encodings, native
handles, and lifecycle state remain private to this package.

```mbt check
///|
test "native boundary is linked" {
  let info = @native.runtime_info()
  assert_true(info.platform.length() > 0)
  assert_true(info.features.contains("event_polling"))
  assert_true(info.features.contains("bridge_events"))
}
```

MoonBit validates runtime, window, view, bridge, and web request configuration,
parses colors, and traverses menu and Jump List definitions. The typed private
FFI receives validated values and explicit parent/category selections. C owns
native storage and platform calls; rule matching invoked on CEF threads stays
native. The synchronous navigation decision is the sole native callback into
MoonBit: it runs on the runtime's owner/UI thread, cannot suspend or raise, and
returns before the original navigation continues. Notifications and asynchronous
decisions remain queued.

Pure-memory builders and dequeued events are managed MoonBit values. Cookie
snapshots remain owned by their event. Bridge and web request holders release
one native reference; CEF retains only native values, with atomic reference
counts for cross-thread web request access. Queued events stay C-owned until
polled. Runtime, window, view, and CEF image teardown remains explicit.

`ffi/src/proton_event.h` defines the private event tags and named payload fields.
Its field lists also define storage, readers, and owned-text disposal. The private
FFI mirrors tags and selectors as enums; native tests compare every binding with
the C contract. Producers and MoonBit decoding use semantic names rather than
reinterpreting generic slots. Keep the queue and scheduler wakeup route when
adding events; this contract does not authorize callbacks into MoonBit.

Portable C sources belong to the private `ffi` package. macOS Objective-C
sources belong to the separate `ffi_mac` package, whose package-local compiler
flags select Objective-C without changing the compiler used by the application
or other native stubs. The CEF Objective-C++ loader has its own compilation
boundary for the same reason.

Omitting `cache_dir` creates an isolated temporary browser profile that is
removed after native runtime shutdown. A non-empty `cache_dir` must be an
absolute path owned by one running process; it enables persistent browser state.
For persistent profiles, `persist_session_cookies` defaults to `true`, so
session cookies without an expiry are stored alongside permanent cookies.

For packaged applications, the private runtime config resolves CEF resources
and the matching subprocess executable from the application bundle.

The default configuration resolves the CEF runtime and matching subprocess executable from the
packaged application or the environment installed by Proton tooling. Explicit
runtime configs must include both `runtime_root` and `subprocess_path`; creating the
runtime validates the complete configuration before initializing CEF.
The runtime root uses the assembled store/bundle layout: `bin/libcef.dll` in the
Windows store or `libcef.dll` beside the executable in a Windows package,
`bin/libcef.so` on Linux, and
`Frameworks/Chromium Embedded Framework.framework` on macOS. Raw CEF SDK
directories and former Proton prebuilt layouts are not runtime roots.

The root facade installs the process-wide native host loop directly into the
MoonBit async scheduler before application code starts. There is no second
runtime-owned pump API.

Windows can host additional web contents views, following the Electron
`WebContentsView` model: each view is an independent browser positioned with
top-left coordinates inside the window's content area and stacked above the
window's main browser. Engine support is reported through the
`web_contents_view` runtime feature. Applications access views through the root
facade's `WindowHandle` and `ViewHandle`; they never construct the private
ownership objects directly.

## macOS deployment target

Proton uses the compiler's deployment target rather than overriding it for
only its own native stubs and the final link. To target an older macOS release,
set `MACOSX_DEPLOYMENT_TARGET` for the entire Moon build, including dependencies
and subprocess installation. Rebuild from a clean build directory when changing
this value. For example:

```sh
MACOSX_DEPLOYMENT_TARGET=12.0 moon -C examples build --target native
```

This applies the same target to every compiler invocation. The selected CEF
runtime and all dependencies must also support that OS version;
a successful build alone does not establish runtime compatibility.

## macOS resource boundaries

Synchronous calls from MoonBit run outside the event-pump autorelease pool.
Window and view operations that enter AppKit or CEF establish a local
`@autoreleasepool`; it must cover the operation that creates temporary objects,
not merely later teardown. Event-pump and main-queue callbacks need a pool on
the thread executing them too. Do not let borrowed Objective-C results escape
a pool: copy into caller-owned buffers or explicitly retain owned results.

CEF browser host views obtained from `get_window_handle` are borrowed. The
AppKit hierarchy holds them; Proton must not send them an unmatched `release`.
Closing detaches the host while its pointer is valid and clears the pointer.
Main-window teardown also detaches remaining child hosts, including those whose
CEF close callback is deferred. Browser finalization still waits for CEF's
`on_before_close`; neither a hidden window nor a cleared pointer proves closure.

The opt-in graphical regression in `e2e/repro_fullscreen_close` exercises real
host-view destruction and verifies application and subprocess exit. Headless tests
cannot validate this ownership path.

## Handle and record lifetime

A window retains its MoonBit runtime owner, a view retains its window, and a
borrowed window reference retains the same owning window. Operations validate
these shared states before entering C. Explicit destruction unregisters native
slots; retaining a MoonBit handle does not retain a closed CEF implementation.

After the native pump unwinds, finalized and released view implementations and
closed window storage are reclaimed. Browser lifecycle records remain until
their owner is detached, DevTools is closed, and CEF has released its client
references. GC never closes browsers or destroys UI objects.

## Queued bridge requests

A queued request is an observation, not permission to execute a handler. The
facade calls `Runtime::prepare_bridge_request` inside the dispatch task, before
entering user code. Admission reads the existing native pending table and the
window's current bridge snapshot without pumping events. A canceled request is
already gone; a closing window or failed/replaced page cannot start new work.
Admission does not consume the pending record: completion and cancellation still
own its removal. Initialization commands remain valid before bridge readiness.

`Window::bridge_lifecycle_state` returns `None` for a known closing or destroyed
window. Invalid handles and other native failures still raise errors. Queued
close/cancel events must continue through normal facade cleanup even when a
request was rejected by admission. Admission failures propagate as runtime
errors; failures from the command task group, including its child tasks and
cleanup callbacks, remain request-level `handler_failed` responses.

## Shared page operations

PDF printing uses the private `Contents` target, which retains either a `Window`
or a `View`. Its method validates settings and converts arguments once, then
uses one typed FFI declaration. The existing native slot checks and platform
adapters resolve the live browser; CEF printing and callback ownership remain
in the shared browser-session implementation. Adding a PDF option therefore
requires one MoonBit conversion and one FFI declaration, rather than separate
window and view implementations. Platform signatures still need to match.

Page search and inserted stylesheets also use `Contents` for both targets.
MoonBit assigns stylesheet keys and quotes the CSS as a JavaScript string.
The engine executes the script in the current main frame. Search request IDs and
result events belong to the target browser's native session.

The facade's private `Completion` stores the first result and wakes its waiter.
PDF and cookie operations share that rule but retain their own request routing,
shutdown errors, and cancellation cleanup. Cancelling a PDF waiter unregisters
it without promising to stop CEF's file write.

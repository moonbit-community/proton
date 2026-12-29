# Proton Maintainer Guide

This document is for contributors and release maintainers working on the Proton
repository itself. It defines the architecture boundaries, source layout,
validation expectations, generated-file policy, and release procedure.

Application developers should start with [README.md](README.md). Do not move
repository build steps, native FFI internals, or package publication
instructions into the root README unless an application
developer must perform them.

## Maintainer Workflow

- Read the nearest package README before changing a subsystem, and treat this
  file as the repository-wide maintenance rules.
- Preserve the single source-built native runtime route and the public root facade.
- Use the smallest relevant checks while iterating, then expand validation in
  proportion to the affected runtime, platform, generated code, or release
  surface.
- Keep generated sources and user-facing examples synchronized with their
  templates and implementation.
- Every substantive user-facing change (features, public APIs, CLI usage,
  configuration, platform support, or significant behavior changes) must update
  both the relevant website documentation and release notes in the same PR,
  keeping the English and Chinese versions aligned, and update `skills/proton/`
  when application developer workflows, contracts, or configuration change.
  Describe usage, behavior and migration requirements for application
  developers, not implementation history or development logs. Small, subtle bug
  fixes, internal design improvements and code-style changes are exempt when
  they do not change the documented usage or contract. Record unreleased changes
  as unreleased; do not imply they are available in an already published
  version.
- Never publish from an unverified dependency chain or use repository-local
  overrides for the final release smoke test.

## Project Structure
- `proton/`: root `moonbit-community/proton` MoonBit module. The public facade owns the
  app API (`html`, `url`, `file`, `asset`, `config`), command-extension bridge
  wiring, and application lifecycle.
- `proton/internal/native/`: private MoonBit ownership, state, event, and error
  layer over the portable C stubs in `proton/internal/native/ffi/` and the
  isolated macOS Objective-C stubs in `proton/internal/native/ffi_mac/`.
- `proton/internal/cef_process/`: source-built MoonBit executable used as CEF's
  subprocess executable. It is packaged beside the application executable.
- `proton/manifest/`, `proton/core/`, `proton/command/`, `proton/ipc/`:
  supporting packages for metadata, command bridge wiring, and transport-neutral
  IPC protocol helpers. Do not reintroduce the old app runtime route without an explicit
  design decision.
- `codegen/`: `moonbit-community/proton_codegen`; WASM executable invoked through
  `moonx` by application prebuild rules, plus its reusable parser/renderer library.
- `cli/`: `moonbit-community/proton_cli`; independent native developer CLI
  module. Its `package` package owns the complete Proton project packaging
  workflow, including CEF runtime and subprocess assembly over `proton_package`.
- `package/`: standalone `moonbit-community/proton_package` module. It packages
  already-built executables from explicit metadata and payloads; it does not
  discover Proton projects, invoke Moon builds, or assemble CEF runtimes.
- `cefsetup/`: `moonbit-community/proton_cefsetup`; its root executable installs
  the CEF release selected by the module version. The `store` package owns the
  CEF requirements and immutable user-wide installation store.
- `extensions/`: `moonbit-community/proton_ext`; command extensions for examples and
  applications. Platform capability extensions are backed by the bindings
  under `sys/`.
- `sys/<pkg>/`: native system capability binding modules
  (`moonbit-community/proton_auto_launch`, `moonbit-community/proton_clipboard`,
  `moonbit-community/proton_safe_storage`,
  `moonbit-community/proton_global_hotkey`, `moonbit-community/proton_keepawake`,
  `moonbit-community/proton_microphone`, `moonbit-community/proton_power_monitor`,
  `moonbit-community/proton_screen_monitor`,
  `moonbit-community/proton_shell`,
  `moonbit-community/proton_tray`) plus the
  shared FFI helper module `moonbit-community/proton_ffi` (`sys/ffi/`). All are
  published from this repository under the Apache-2.0 license, on the workspace
  version shared by every module. They carry the `proton_` prefix because that
  is what they are: components of Proton, released on Proton's cadence. A bare
  name like `clipboard` or `ffi` under an organization namespace would promise a
  standalone community library, which none of these is. Their upstream names
  (`justjavac/moonbit-<pkg>`) and independent version lineages are history;
  attribution stays in each module's README and LICENSE.
- `cdp/`: `moonbit-community/proton_cdp`; Chrome DevTools Protocol client and generated
  protocol bindings for optional external automation and the `e2e/` tests. It is
  maintained here under the Apache-2.0 license as a workspace member and is
  published in the lockstep release chain, independently of the app runtime.
  The `src/protocol/` tree is generated; regenerate it with the scripts under `cdp/tools/` instead of
  editing it by hand.
- `examples/`: runnable demos. Keep [examples/README.md](examples/README.md)
  aligned with the actual examples.
- `skills/proton/`: Mooncakes Agent Skill bundle (`moonbit-community/proton` on
  `mooncakes.io/skills`) guiding agents that build desktop applications with Proton.
- `lib/`, `build/`, and `_build/`: generated or vendored artifacts. Packaged
  application artifacts are written to `dist/`.
- `~/.proton/store/`: immutable user-level CEF SDK and runtime installations.
  `~/.proton/subprocesses/`: immutable subprocess executables selected by platform and
  Proton version. Projects do not contain runtime copies, subprocess copies, or
  runtime-selection manifests.

## Build And Test
- `PROTON_CEF_SETUP_BOOTSTRAP=1 moon -C cefsetup run . --target native -- --runtime-only`
- `moon install --path proton/internal/cef_process --bin <output-dir>`
- `moon -C proton test internal/native --target native --diagnostic-limit 80`
- `moon -C proton check --target native --diagnostic-limit 80`
- `moon -C examples build --target native --diagnostic-limit 80`
- `moon -C codegen test lib --target wasm`
- `moon -C cefsetup test store --target native --diagnostic-limit 80`
- `moon -C cli test -p moonbit-community/proton_cli moonbit-community/proton_cli/arguments moonbit-community/proton_cli/build_cmd moonbit-community/proton_cli/cef moonbit-community/proton_cli/dev moonbit-community/proton_cli/doctor moonbit-community/proton_cli/fsutil moonbit-community/proton_cli/new moonbit-community/proton_cli/output moonbit-community/proton_cli/package --target native --no-parallelize --diagnostic-limit 80`
- `moon -C package test lib --target native --diagnostic-limit 80`
- `moon check --target native`
- `moon run --target native scripts/verify_generated.mbtx`
- `moon -C extensions test -p moonbit-community/proton_ext moonbit-community/proton_ext/auto_launch moonbit-community/proton_ext/clipboard moonbit-community/proton_ext/desktop_capturer moonbit-community/proton_ext/dialog moonbit-community/proton_ext/fs moonbit-community/proton_ext/global_hotkey moonbit-community/proton_ext/keepawake moonbit-community/proton_ext/microphone moonbit-community/proton_ext/notification moonbit-community/proton_ext/path moonbit-community/proton_ext/safe_storage moonbit-community/proton_ext/process moonbit-community/proton_ext/shell moonbit-community/proton_ext/tray --target native`
- `moon test -p moonbit-community/proton_ffi moonbit-community/proton_auto_launch moonbit-community/proton_clipboard moonbit-community/proton_safe_storage moonbit-community/proton_global_hotkey moonbit-community/proton_keepawake moonbit-community/proton_microphone moonbit-community/proton_tray --target native`
- `moon -C examples build --target native`
- `moon -C e2e build --target native`
- `moon -C e2e run test --target native --diagnostic-limit 200 -- --self-hosted`
- `moon fmt` or `moon fmt --check`

Use the smallest relevant validation set while iterating, then run broader
native checks before handing off larger refactors.

## Generated Files And Release Flow
- Published `proton` and `proton_ext` packages must not require repository-local `dev_build` or `rule` commands. Generated `.mbt` files are committed and consumed directly by downstream users.
- When changing extension command annotations, `proton.ext.json` metadata, helper JavaScript assets, or the Proton core JS bridge templates, regenerate and commit the matching generated files before publishing.
- Before publishing `proton` or `proton_ext`, run `moon run --target native scripts/verify_generated.mbtx`; it regenerates outputs in a temp directory and fails if committed generated files are stale.
- Publish releases only through the manually dispatched
  `.github/workflows/publish.yml` workflow on `main`. The workflow owns the
  Mooncakes credentials and publishes modules in dependency order, refreshing
  the registry with `moon update` after every successful publication.
- Keep release validation for standalone users explicit: smoke-check an
  independent app with remote `moonbit-community/proton` and
  `moonbit-community/proton_ext` dependencies after publishing.
- Keep `examples/` and `e2e/` out of release publishing unless explicitly requested; they are validation/demo modules, not release packages.

### Release Checklist

- `.github/workflows/publish.yml` publishes the lockstep dependency chain in this order:
  `proton_config`, `proton_codegen`, `proton_contract`, `proton_pki`, `proton_rsa`,
  `proton_updater`, `proton_cefsetup`, `proton_package`, the ten `sys` modules,
  `proton_client`, `proton_rabbita`, `proton`, `proton_ext`, `proton_cli`, and
  `proton_cdp`. The `examples` and `e2e` modules are not published.
- All modules in `moon.work` use one lockstep version. Prepare a lockstep release only
  through `moonx Milky2018/lockstep <version>`, where `<version>` is the explicit
  target `MAJOR.MINOR.PATCH`; do not edit individual lockstep module versions by
  hand. Run the command from the repository root containing `moon.work`. It updates
  the workspace module versions and internal requirements as one transaction.
- Run the release checks before the first publish:

  ```sh
  moon fmt --check
  moon run --target native scripts/verify_generated.mbtx
  moon -C cli test -p moonbit-community/proton_cli \
    moonbit-community/proton_cli/arguments moonbit-community/proton_cli/build_cmd \
    moonbit-community/proton_cli/cef \
    moonbit-community/proton_cli/dev moonbit-community/proton_cli/doctor \
    moonbit-community/proton_cli/fsutil moonbit-community/proton_cli/new \
    moonbit-community/proton_cli/output moonbit-community/proton_cli/package \
    --target native --no-parallelize --diagnostic-limit 80
  moon -C proton check --target native --diagnostic-limit 80
  ```

- After the release commit reaches `main`, dispatch the `publish-packages`
  workflow. Do not publish these modules from a contributor workstation.

- `proton_cli new` invokes `moon-new@0.1.0` using `templates/` on `main`.
  Direct creation is also supported:
  `moonx moonbit-community/moon-new <path> --template moonbit-community/proton --branch main --subdir templates/isomorphic`.
  Use `templates/minimal` for the minimal template and `--user` instead of
  `--author`. Document both creation routes; keep CLI release acceptance using
  `proton_cli new` so it exercises the published wrapper too.
  Templates reference published dependencies and are not lockstep workspace
  members. Update those requirements only after the dependencies are published.
  Validate template changes with
  `moon run --target native scripts/e2e_scaffold_source_smoke.mbtx -- --scaffold-only`; the full command
  also checks the packaged isomorphic application on macOS.
  The registry acceptance checks the generated scaffold, then upgrades its
  Proton dependencies through `moon add` to verify the newly published release.

- After all packages are visible, install the registry CLI and run a smoke test
  from a temporary directory outside this repository and outside any parent
  `moon.work`. Do not use symlinks, local module members, or source overrides:

  ```sh
  moon install moonbit-community/proton_cli
  moon run --target native scripts/e2e_scaffold_registry_smoke.mbtx
  tmp_dir="$(mktemp -d)"
  # Alternatively, replace the next line with:
  # moonx moonbit-community/moon-new "$tmp_dir/release-smoke" --template moonbit-community/proton --branch main --subdir templates/isomorphic
  proton_cli -C "$tmp_dir" new release-smoke
  proton_cli -C "$tmp_dir/release-smoke" setup
  proton_cli -C "$tmp_dir/release-smoke" build
  proton_cli -C "$tmp_dir/release-smoke" package --release --format app --dry-run
  proton_cli -C "$tmp_dir/release-smoke" package --release --format app
  ```

- The release is not complete until the independent scaffold passes
  `moon check --target js,native`, native build, package-plan validation, and
  real package creation using registry dependencies and the setup-managed
  runtime. The same acceptance script builds an independent registry-only CDP
  consumer and verifies page evaluation against headless Chrome (`google-chrome`,
  or `PROTON_REGISTRY_CHROME` for another executable).

- When `skills/proton/` has changed since the last published
  `moonbit-community/proton` skill version (inspect with
  `moonx moonbit-community/skills list --json`), dispatch
  `.github/workflows/publish-skill.yml` on `main` with a new canonical SemVer
  `version` after template updates land so the published skill stays aligned
  with the latest release.

## Coding Conventions
- Use MoonBit with 2-space indentation and `///|` top-level separators.
- Keep public APIs documented with `///|` comments.
- Use `PascalCase` for types and enum variants, `snake_case` for functions,
  methods, fields, and locals.
- Prefer small JSON bridge structs deriving `ToJson`, `FromJson`, `Eq`, and
  `Show`.
- Prefer the current public facade. Private native operations belong under
  `moonbit-community/proton/internal/native`.
- Do not add old low-level compatibility APIs.

## Architectural Rules
- There is one runtime route: MoonBit builds Proton's private C, Objective-C, or
  C++ stubs directly into the application and the matching `cef_process`
  executable. CEF remains a dynamically loaded third-party runtime.
- `proton_cefsetup` installs the release's immutable CEF runtime and matching
  subprocess executable in the user-level stores. `proton_cli setup` is a
  prewarming command for the same operation and writes no project state.
  CLI `dev`, `build`, and `package` prepare missing installations automatically;
  `doctor` and `package --dry-run` remain read-only.
- Lockstep tooling consumes the requirement embedded in `proton_cefsetup`.
  Never locate a project's Proton dependency by parsing Moon build output or
  scanning workspace and module files.
- Keep platform-specific setup decisions centralized in the CLI/native platform
  helpers. Platform ids should stay predictable: `win32-x64`, `darwin-arm64`,
  and `linux-x64`; add `darwin-x64` only when it is supported.
- CEF is a native implementation detail. Do not expose CEF in public facade names.
- `proton/build.mbtx` is the CEF runtime's MoonBit native-link integration point. It
  resolves the release's generated CEF requirement in the immutable store and
  supplies compiler and linker configuration to the private source packages.
- System capability modules declare their own platform link flags in module
  build hooks, so they also link when used without the Proton facade. Use SDK
  headers and direct calls for supported macOS frameworks and Windows APIs;
  do not recreate system declarations or add symbol tables for these APIs.
  Linux X11/RandR and GTK/GObject use SDK headers and direct linking too.
  Keep dynamic loading only for optional dependencies or explicit compatibility
  paths: D-Bus, ALSA, AppIndicator and libnotify can be absent, and the legacy
  macOS display-thumbnail API is unavailable in newer SDKs. CEF retains its
  separate runtime loading contract.
- Windows project builds pass a private `PROTON_WINDOWS_APP_RESOURCE` JSON
  request only to the application Moon subprocess. The native-link hook compiles
  the ICO with `rc.exe` and attaches the resource to the root app facade, not
  the shared native FFI package or CEF subprocess executable. Generated resources are keyed by
  icon content under the application's build directory. CLI packaging omits
  ICOs from the subsequent standalone packager request because they are already
  linked; standalone `proton_package` retains its prebuilt-executable behavior.
- Validate this path with `moon run --target native proton/windows_resources_test.mbtx` and,
  after CEF setup on Windows, `moon run --target native scripts/windows_icon_smoke.mbtx`.
- Keep private FFI functions MoonBit-friendly: status codes, external pointers,
  UTF-8 strings, and typed MoonBit wrappers. Do not expose them publicly.
- Runtime, window, view, bridge, and menu configuration crosses the private FFI
  as typed values, not JSON.
- The root `proton` facade is the only public app surface. Do not reintroduce a
  second runtime path or a public native escape API.
- Bridge and command-extension APIs may be documented only when implemented by
  the source-built native route. Do not document old `window.__MoonBit__` flows that no
  longer match the current runtime.
- Do not reintroduce local WebSocket IPC as an app runtime path. DevTools test
  automation may use WebSocket to talk to Chromium, but Proton app IPC belongs
  to the source-built native bridge route.
- Keep the root facade wake-driven through Proton's external event loop. The
  facade's `fn init` hands it to `moonbitlang/core/async` -- that is the only place
  guaranteed to run before async starts its loop, and installing afterwards
  aborts -- and `proton_host_loop_poll` is the only thing that advances the
  platform while it is running: every native notification reaches MoonBit as a
  scheduler wakeup raised from that poll. Do not require application code to
  install the loop itself, do not add fixed-sleep polling as a fallback, and do
  not move application code back onto a thread of its own.
- The `e2e/` module is a workspace member. Do not make scripts mutate
  `moon.work` at runtime to add it.

## Native Source And FFI Rules
- Treat `proton/internal/native` as the ownership boundary. Other MoonBit
  packages must not link CEF, load CEF directly, or call platform browser APIs.
- Keep the private C ABI small and MoonBit-friendly: plain status codes,
  external pointers, UTF-8 strings, typed arguments, and caller-owned buffers.
- Treat every `char*` string as UTF-8 end to end. On Windows, never call the
  ANSI (`...A`) Win32 variants: they reinterpret text through the process
  codepage and mangle non-ASCII paths and messages. Call the `...W` variant
  explicitly (do not rely on the `UNICODE` macro) and convert at the boundary
  with `MultiByteToWideChar(CP_UTF8, ...)` / `WideCharToMultiByte(CP_UTF8,
  ...)`. The same rule covers ANSI CRT file calls: use `_wfopen`, `_wstat64`,
  and `_wremove` instead of `fopen`, `stat`, and `remove` for Windows paths.
- Do not expose C++ types, CEF structs, Objective-C objects, Win32 handles, or
  owned pointers outside the private FFI package. Platform details belong behind
  `src/proton_engine.h` and the per-platform native implementation files.
- Keep error reporting synchronous and explicit. Native functions return status
  codes, detailed diagnostics go through the existing last-error/probe/info JSON
  paths, and MoonBit wrappers translate status codes into typed errors.
- The facade installs Proton's external event loop before async starts. Native
  callbacks enqueue records and wake that loop. The sole exception is the
  synchronous navigation decision: it enters MoonBit on the owner/UI thread,
  cannot suspend or raise, and never runs a nested event loop.
- macOS synchronous AppKit/CEF calls do not inherit the event-pump autorelease
  pool. Give native UI entry points a local pool, and ensure dispatched blocks
  have one on their execution thread. Document Objective-C ownership; CEF host
  views returned by `get_window_handle` are borrowed and must not receive an
  unmatched `release`. Validate close changes with the opt-in graphical
  `e2e/repro_fullscreen_close` runner, including child views and subprocess exit.
- Runtime, window, and view objects are private external pointers. Their explicit
  destroy operations validate owner-thread access and lifecycle state; GC
  finalizers never destroy CEF or UI objects.
- Web contents views follow the Electron `WebContentsView` model: child
  browsers hosted in a window's content area with top-left bounds, visibility,
  z-order, load-url/load-html/eval, browser commands, and lifecycle events,
  layered above the window's main browser. All three engines implement them
  behind the same `proton_view_*` ABI; availability is gated through the
  `web_contents_view` feature in `proton_runtime_info_json`. A view browser
  owns no top-level window, so each engine's `do_close` must cancel CEF's
  default top-level close and complete the teardown by destroying the browser
  host view (NSView/child HWND/X window) instead.
- Respect the thread model. Runtime, window, and view objects are owned by their
  creating thread; native notifications enqueue work for that owner thread.
  Only the synchronous navigation decision calls MoonBit directly on that thread.
- `proton_cefsetup/store` owns CEF runtime assembly and resolution. No project-local
  runtime-selection file is permitted.
- Keep `cef_process.exe` or the platform equivalent as a MoonBit executable
  installed from the same lockstep Proton release as the application.
- CEF internal logging is disabled by default. Use `PROTON_CEF_LOG` only as a
  temporary debugging switch; do not turn Chromium log noise back on by default.
- When adding a platform, implement the same ABI behind the same exported
  function names and keep platform ids stable, for example `win32-x64`,
  `darwin-arm64`, and `linux-x64`.
- Validate native changes with MoonBit tests for the internal package. Engine or
  bridge changes should also run the relevant examples and the MoonBit `e2e/`
  self-hosted scenarios (`moon -C e2e run test --target native -- --self-hosted`).
  `moon test` executes helper unit tests, not the self-hosted suite.

## Commit And PR Guidance
- Use Conventional Commit style such as `feat(native):`, `fix(examples):`, or
  `docs:`.
- Keep subjects imperative and scoped.
- In PRs, summarize behavior changes, note platform-specific impact, and list
  the validation commands you ran.

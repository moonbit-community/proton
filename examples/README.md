# Proton examples

## Run your first window

Install the [native build prerequisites for your platform](../website/content/en/introduction/installation.md).
From the repository root, prepare the CEF runtime and build the browser subprocess
from this checkout. This also works before the checkout's Proton version is published.

**macOS (Apple Silicon) or Linux (x64)**

```sh
export MOON_CC=cc
runtime_output="$(PROTON_CEF_SETUP_BOOTSTRAP=1 moon -C cefsetup run . --target native -- --runtime-only)"
export PROTON_RUNTIME_ROOT="$(printf '%s\n' "$runtime_output" | tail -n 1)"
moon install --path proton/internal/cef_process --bin "$PWD/_build/example-bin"
export PROTON_SUBPROCESS_PATH="$PWD/_build/example-bin/cef_process"
```

**Windows (x64), in Developer PowerShell**

```powershell
$env:PROTON_CEF_SETUP_BOOTSTRAP = "1"
$runtimeOutput = moon -C cefsetup run . --target native -- --runtime-only
Remove-Item Env:PROTON_CEF_SETUP_BOOTSTRAP
$env:PROTON_RUNTIME_ROOT = $runtimeOutput | Select-Object -Last 1
$env:PATH = (Join-Path $env:PROTON_RUNTIME_ROOT "bin") + ";" + $env:PATH
$bin = Join-Path $PWD "_build/example-bin"
moon install --path proton/internal/cef_process --bin $bin
$env:PROTON_SUBPROCESS_PATH = Join-Path $bin "cef_process.exe"
```

In the same terminal, run the following command. A window titled **01 run**
opens with an inline HTML page. Close it to return to the terminal.

```sh
moon -C examples run 01_run --target native
```

For another example, replace `01_run` with its directory name. The
[Warren frontend example](47_dev_extension_js/) has its own dev-server command.
To create a standalone application, follow the [project quick start](../README.md#quick-start).

## Find an example

### Load a page

- Start with [01 · inline HTML](01_run/), [02 · a local HTML file](02_local/), or [03 · a remote URL](03_remote/).
- Compare [12 · HTML embedded at build time](12_embed/) with [46 · an asset page with JS and CSS sidecars](46_asset_sidecar_resources/).
- [22 · App builder](22_app_builder/) sets the window size and debug mode for a file entry. [37 · native startup smoke](37_native_mvp/) opens inline HTML through the same public API as 01.

### Connect the frontend to MoonBit

- Call [38 · an async command](38_async_extension_add/) or [39 · sync and async extensions](39_sync_async_extensions/). [41 · app commands](41_app_commands/) calls the bridge through `core.invokeOp`.
- [40 · event broadcast](40_event_broadcast/) sends events from a command handler to the page. [42 · attribute-generated commands](42_attribute_codegen_commands/) uses generated bindings and an event helper.
- [47 · Warren dev server](47_dev_extension_js/) uses extension helpers from a separately built MoonBit frontend.

### Use desktop capabilities

- **Files and paths.** [18 · filesystem permissions](18_extension_fs/), [19 · filesystem and path commands](19_app_fs/), [23 · list a directory through the bridge](23_ops_runtime/), [26 · path operations](26_app_path/).
- **Desktop integration.** [20 · dialogs, clipboard and files](20_app_desktop/), [21 · shell actions](21_app_shell/), [55 · macOS desktop showcase](55_desktop_showcase/).
- **Notifications and shortcuts.** [27 · notifications](27_app_notification/), [28 · tray icons and menus](28_app_tray/), [29 · global hotkeys](29_app_global_hotkey/). [25 · system integration](25_app_system/) combines all three.
- **System services.** [33 · launch at login](33_app_auto_launch/), [34 · keep awake](34_app_keepawake/), [35 · microphone inventory](35_app_microphone/), [76 · spawn and manage child processes](76_process_extension/).
- **Locale and appearance.** [56 · application locale and localized menus](56_i18n/), [77 · native theme changes](77_native_theme/), [80 · system preferences and permissions](80_system_preferences/).

### Work with windows and menus

- **Multiple windows.** [45 · create windows at runtime](45_bridge_multi_window/) gives each new window scoped bridge permissions. The entry in [24 · file-backed window](24_app_multi_window/) opens only its main HTML page.
- **Menus and title bars.** [49 · application menu](49_app_menu/), [58 · context menus](58_context_menu/), [48 · title bar overlay](48_titlebar_overlay/), [79 · macOS traffic light positions](79_traffic_light_position/).
- **Size and position.** [61 · resizability](61_window_resizable/), [62 · size limits](62_window_size_limits/), [63 · centering](63_window_center/), [64 · movement](64_window_movable/), [67 · aspect ratio](67_window_aspect_ratio/).
- **Window controls.** [65 · opacity](65_window_opacity/), [68 · screen-capture protection](68_window_content_protection/), [69 · window buttons, fullscreen, focus and other controls](69_window_controls/).
- **Dock and taskbar.** [59 · progress](59_window_progress/), [60 · request attention](60_window_attention/), [66 · skip the taskbar](66_window_skip_taskbar/), [78 · Windows taskbar buttons and jump lists](78_taskbar_status/).

### Control browser pages and views

- Start with [53 · a declarative child view](53_view_minimal/) to place a browser beside a sidebar using `WindowConfig(…, views=[…])`. [52 · embedded browser](52_web_contents_view/) adds host controls, view events and independent popup policies.
- [50 · browser control](50_browser_control/) covers session decisions, cookies and cache. [54 · DevTools](54_devtools/) opens the inspector for either the main page or a child view.
- **Page actions.** [70 · find in page](70_find_in_page/), [71 · download a URL](71_download_url/), [72 · print and export PDF](72_print_pdf/), [73 · editing commands](73_editing_commands/), [86 · navigation history and CSS injection](86_page_control/).

### Manage application and process lifecycles

- **Startup and activation.** [44 · URL and document activation](44_app_activation/), [57 · reopen after the last window closes](57_background_residency/), [84 · single-instance lock and handoff](84_single_instance_lock/).
- **Application state.** [74 · metadata and standard paths](74_app_metadata_paths/), [75 · protocol registration, exit and relaunch](75_app_protocol_process/), [82 · app focus, visibility and readiness](82_app_control/).
- **Events and shutdown.** [81 · quit callbacks and cancellation](81_quit_event_chain/), [83 · creation and renderer-exit events](83_process_events/), [51 · close with a pending child process on macOS](51_child_process_close_repro/).
- **Diagnostics.** [85 · browser task metrics](85_task_metrics/) reports CPU and memory by hosting process.

For automated regression scenarios and shared test fixtures, see the [E2E guide](../e2e/README.md).

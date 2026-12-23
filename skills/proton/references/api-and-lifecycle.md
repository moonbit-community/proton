# Application API, Windows, and Lifecycle Reference

All public host APIs live on the root `moonbit-community/proton` facade (`@proton`).

## Entry sources and `App` configuration

| Constructor | Behavior |
| --- | --- |
| `@proton.html(title, html, width?, height?, debug?, resizable?)` | Inline HTML string (no filesystem resource root) |
| `@proton.url(title, url, width?, height?, debug?, resizable?)` | HTTP(S) or custom URL (bridge grants normalize origin) |
| `@proton.file(title, path, width?, height?, debug?, resizable?)` | Local HTML file served at `https://proton.localhost/<filename>` |
| `@proton.asset(title, path, width?, height?, debug?, resizable?)` | Managed asset HTML served at `https://proton.localhost/<filename>` (`dev_url` in `proton_cli dev`) |
| `@proton.App(WindowConfig)` | Explicit primary `WindowConfig` (window ID is always `"main"`) |

- `file` and `asset` use the entry file's directory as the resource root without rewriting HTML or injecting `<base>`.
- Configuration methods on `App` mutate in place and return `Unit` (chain with `..`). Queries (`app.name()`, `app.version()`, `app.data_dir()`, `app.path(kind)`) and `app.run()` / `app.run_or_abort()` use `.`.
- `..config(@proton.load_config())` is mutually exclusive with `..identifier("...")`.
- Standard paths via `app.path(AppPathKind)`: `Home`, `AppData`, `UserData`, `SessionData`, `Temp`, `Executable`, `Logs`, `Assets`, `Module`, `Desktop`, `Documents`, `Downloads`, `Music`, `Pictures`, `Videos`, `Recent`. `@proton.resource_dir()` is the project root during `proton_cli dev` and the read-only packaged resources directory in distributions.

## Scoped setup, tasks, and cleanup

- `..setup(async fn(context : @proton.ApplicationContext) { ... })`: awaited before initial windows open; raising fails startup.
- `..setup_window(async fn(context : @proton.WindowContext) { ... })`: awaited for each ready window instance (reopening an ID creates a fresh scope).
- Register teardown immediately after acquiring a resource with `context.add_cleanup(async fn() { ... })`. Cleanup runs in reverse order under cancellation protection after scoped tasks drain, including after partial setup failure.
- `context.task_group()` returns `@async.TaskGroup` (no type parameter in `moonbitlang/core/async`; returns `Unit`). Use `@async.all` to collect concurrent results and `@async.protect_from_cancel` when async cleanup runs inside `defer`.
- Shutdown requests:
  - `context.quit(exit_code=0)`: orderly, cancelable quit (`set_before_quit_handler` -> window `close_handler`s -> `set_will_quit_handler`).
  - `context.exit(exit_code=0)`: bypasses cancelable decisions, runs `on_quit` and runtime cleanup, then terminates the process.

## Observers vs. decision handlers

`on_*` methods append non-raising observers; `set_*_handler` methods and policy fields replace a single decision handler.

| Hook / field | Execution | Contract |
| --- | --- | --- |
| `App::on_session_created`, `on_window_created`, `on_web_contents_created`, `on_quit` | **Synchronous**, `noraise` | Observation only; creation does not mean browser or bridge readiness |
| `App::on_window_event`, `on_web_contents_event`, `on_render_process_gone`, `on_download_event`, `on_launch_input`, `on_system_appearance_change`, `on_thumbar_button_click`, `on_update_available` | Async, `noraise` | Non-blocking notifications; may overlap |
| `App::set_before_quit_handler`, `set_will_quit_handler` | Async, `noraise` | Return `ApplicationQuitDecision::Allow` or `Prevent` (default `Allow`) |
| `App::set_certificate_error_handler`, `set_media_permission_handler` | Async, `noraise` | Return `BrowserPermissionDecision::Allow` or `Deny` (default `Deny`) |
| `App::set_download_handler` | Async, `noraise` | Return `DownloadDecision::Deny`, `ShowSaveDialog`, or `SaveTo(path)` (default `Deny`) |
| `WindowConfig.close_handler` | Async, `noraise` | Return `WindowCloseDecision::Allow` or `Deny` (default `Allow`) |
| `WebContentsPolicy.navigation_handler` | **Synchronous**, `noraise` | `(WebContentsHandle, NavigationRequest) -> NavigationDecision::Allow \| Deny` (default `Allow`); runs on UI thread for main-frame loads only |
| `WebContentsPolicy.new_window_handler` | Async, `noraise` | `(WebContentsHandle, NewWindowRequest) -> NewWindowDecision` (`Deny`, `OpenInCurrent`, or `OpenInWindow(existing_id)`, default `Deny`) |

- **Navigation vs. new-window gotchas:** `navigation_handler` cannot suspend (`async` is not allowed); for async confirmation, return `Deny`, await confirmation, then call `contents.load_url(url)`. In `new_window_handler`, inspect `request.disposition` (`ForegroundTab`, `BackgroundTab`, `Window`, `Popup`, `Other`); `OpenInWindow(id)` requires an already-created window, so `await windows.create(id, config)` first when opening a new window.
- Children do not inherit `WebContentsPolicy`: supply it explicitly on each `WindowConfig` or `ViewConfig`.

## Windows, child `WebContentsView`s, menus, and titlebars

- **Multiple windows:** Use `..add_window(id, config)` for startup windows (`id != "main"`), or `context.windows().create(id, config)` at runtime from a reusable `WindowConfig`. Active IDs must be unique (`AlreadyOpen` otherwise); once closed, an ID may be reused, and old `WindowHandle`s become stale (`StaleWindow`).
- **Background / tray residency:** Default last-window policy is `LastWindowClosedPolicy::Quit`. Use `..last_window_closed_policy(@proton.LastWindowClosedPolicy::KeepRunning)` to stay alive with zero open windows, and always provide an explicit quit menu/command.
- **Renderer target grants:** Pass `targets=[...]` to `..commands(...)` and `..capability(...)` for non-`main` windows using `RendererTarget::entry(window="...")`, `bundled(window="...")`, `entry_prefix("...")`, or `bundled_prefix("...")`. Never combine overlapping exact and prefix targets for the same window/origin (`InvalidRendererCapability`).
- **Child browser views (`WebContentsView`):** Declare initial views on `WindowConfig(..., views=[(view_id, @proton.ViewConfig(width=..., height=..., x?, y?, initial_url?, ...))])` or add dynamically via `window.add_view(view_id, view_config) -> ViewHandle`. Views use top-left bounds and require manual `view.set_bounds(...)` updates on resize. Both `window.web_contents()` and `view.web_contents()` return `WebContentsHandle` (`load_url`, `eval`, `print_to_pdf`, `open_devtools`, `insert_css`, etc.), with `contents.view_id()` returning `None` for the main page. Child views do **not** receive the application command bridge.
- **Menus:** Build with `@proton.MenuBar(menus=[@proton.Menu("File", items=[@proton.MenuItem::command("file.new", "New", key="n"), @proton.MenuItem::separator(), @proton.MenuItem::role(Quit)]), @proton.Menu::role(Edit)])` and attach via `..menu(bar)` or `window.set_menu(Some(bar))`. Use `menu.popup(window, x, y)` for context menus. Menu command clicks deliver `window.__MoonBit__.events.on("menu.command", (e) => e.payload.command_id)` to the renderer. On Linux (X11 and Xwayland), native frame focus is forwarded to the active page/view while keeping menu bar shortcuts active.
- **Overlay titlebars:** Configure `WindowConfig(..., titlebar_style=Overlay)` (and optional macOS `traffic_light_position`). Query the usable titlebar rectangle in CSS pixels via `window.titlebar_area()` or `await window.__MoonBit__.getTitlebarArea()`, and mark interactive elements `-webkit-app-region: no-drag`. On Windows overlay windows, style native caption buttons at runtime with `window.set_titlebar_overlay(Some(@proton.TitlebarOverlay::{ height: 48, background_color: "#2b2b2b", symbol_color: "#f0f0f0" }))` (`height >= 16` DIPs, opaque `#RRGGBB`; `None` restores defaults).
- **macOS occluded capture:** `..macos_render_when_occluded()` keeps covered/other-Space windows updating for native window capture (keeps `document.visibilityState` visible and uses more power).

## Sessions, single-instance, and self-updates

- **Shared browser session:** `..session_partition("name")` selects a persistent profile under `SessionData` (Proton clears Chromium's saved tab/window session-restore records on startup while preserving cookies and site storage). `..proxy(server, bypass?)` sets Chromium's startup proxy. Access cookies/cache/storage via `context.session()` or `contents.session()`.
- **Single-instance handoff:** `..single_instance()` ensures one primary process per `identifier` and forwards subsequent launches (URL schemes, documents, reopen) to `..on_launch_input(async fn(context, input) { ... })`.
- **Signed self-updates:** Configure `..update_channel("https://...", [pem_public_key], check_on_launch?, freshness_days?)` using standard `PUBLIC KEY` / `RSA PUBLIC KEY` PEM text (RSA >= 2048 bits, schema 3). Observe automatic offers with `..on_update_available(...)` or check explicitly with `context.check_for_update()`:

```moonbit
match context.check_for_update() {
  Available(update) => {
    update.download()
    context.quit_and_install()
  }
  UpToDate | NotConfigured => ()
}
```

# Extensions and Native Capabilities Reference

`moonbit-community/proton_ext` provides host capability extensions backed by Proton's native system modules.

## Target boundary and invocation patterns

`moonbit-community/proton_ext` is **native-only** (`[native]`). Never add `proton_ext` (or `proton`) to a JavaScript-target `frontend/moon.mod` — `moon check --target js` will reject the build plan.

Choose one of three patterns to expose host work:

1. **Backend-owned app command (recommended when paths, credentials, or validation belong on the host):** Keep `proton_ext` or `proton_<sys>` in `backend/moon.mod`, call host APIs inside a `registrar.bind` handler for your own `shared/` `@proton_contract.Command`, and invoke that command from the frontend.
2. **JavaScript capability bridge:** Add `moonbit-community/proton_ext@<version>` to the native `moon.mod`, import `moonbit-community/proton_ext/<pkg>`, and install/authorize on `App` with `..capability(...)`. Invoke from JS via `await window.__MoonBit__.<jsNamespace>.<command>(request)` (or `window.__MoonBit__.core.invokeOp("ext:<jsNamespace>/<command>", request)`) and subscribe via `window.__MoonBit__.<jsNamespace>.on("<event>", ({ payload }) => ...)` or `window.__MoonBit__.events.on("ext:<jsNamespace>/<event>", ...)`.
3. **Typed MoonBit frontend call to a granted capability:** Grant `..capability(...)` on `App` in `backend/`, and declare matching descriptors in `shared/` (which depends only on `moonbit-community/proton_contract`) using `@proton_contract.extension(id=..., js_namespace=...).command(...)` / `.event(...)` with the exact IDs, namespaces, and route names below.

Adding `proton_ext` to `moon.mod` without `..capability(...)` installs no routes and grants no permissions.

## Built-in `proton_ext` inventory

All packages live under `moonbit-community/proton_ext/<package>` and expose `capability()` (except `fs`, which takes `Array[PermissionRoot]`).

| Package | Extension `id` | `js_namespace` | Commands | Events |
| --- | --- | --- | --- | --- |
| `auto_launch` | `moonbit-community/proton-auto-launch` | `autoLaunch` | `support`, `describe`, `isEnabled`, `enable`, `disable` | `activity` |
| `clipboard` | `moonbit-community/proton-clipboard` | `clipboard` | `readText`, `writeText`, `clear` | `activity` |
| `desktop_capturer` | `moonbit-community/proton-desktop-capturer` | `desktopCapturer` | `getSources` | — |
| `dialog` | `moonbit-community/proton-dialog` | `dialog` | `message`, `confirm`, `showErrorBox`, `openFile`, `saveFile` | `activity` |
| `fs` | `moonbit-community/proton-fs` | `fs` | `read_file`, `write_file`, `exists`, `kind`, `size`, `readdir`, `mkdir`, `remove`, `rmdir`, `rename`, `realpath` | `activity` |
| `global_hotkey` | `moonbit-community/proton-global-hotkey` | `globalHotkey` | `register`, `unregister`, `isRegistered`, `unregisterAll`, `list` | `activity`, `triggered` |
| `keepawake` | `moonbit-community/proton-keepawake` | `keepAwake` | `acquire`, `release`, `status` | `activity` |
| `microphone` | `moonbit-community/proton-microphone` | `microphone` | `listDevices`, `parseListing`, `config` | `activity` |
| `net` | `moonbit-community/proton-net` | `net` | `request` (plus host-only async `@net.download`) | — |
| `notification` | `moonbit-community/proton-notification` | `notification` | `show`, `setBadge` | `activity`, `click` |
| `path` | `moonbit-community/proton-path` | `path` | `basename`, `dirname`, `extname`, `is_absolute`, `join`, `join_all`, `normalize`, `relative`, `resolve`, `resolve_all` | — |
| `power_monitor` | `moonbit-community/proton-power-monitor` | `powerMonitor` | `getIdleTime`, `getSystemIdleState`, `getPowerSource` | `activity`, `suspend`, `resume`, `on-ac`, `on-battery`, `lock-screen`, `unlock-screen` |
| `process` | `moonbit-community/proton-process` | `process` | `spawn`, `wait`, `kill` | `activity` |
| `safe_storage` | `moonbit-community/proton-safe-storage` | `safeStorage` | `encryptString`, `decryptString`, `isAvailable` | — |
| `screen_monitor` | `moonbit-community/proton-screen-monitor` | `screen` | `getAllDisplays`, `getPrimaryDisplay`, `getDisplayNearestPoint`, `getDisplayMatching`, `getCursorScreenPoint` | `display-added`, `display-removed`, `display-metrics-changed`, `activity` |
| `shell` | `moonbit-community/proton-shell` | `shell` | `open`, `revealItem`, `trashItem`, `beep` | `activity` |
| `tray` | `moonbit-community/proton-tray` | `tray` | `support`, `show`, `hide`, `setIcon`, `setTooltip`, `setMenu`, `destroy` | `activity`, `click`, `rightClick`, `doubleClick`, `menuItemClick` |
| `updater` | `moonbit-community/proton-updater` | `updater` | `check`, `download` | `progress` |

## Scope, path, and platform contracts

- **Filesystem (`proton_ext/fs`):**
  ```moonbit
  ..capability(@fs.capability([@fs.PermissionRoot("./workspace", ["read_file"])]))
  ```
  Relative roots and request paths resolve against `@proton.resource_dir()`, not an arbitrary shell working directory. Packaged resources may be read-only; grant a path under `app.data_dir()` or a user-selected dialog path for writable persistence. Symlinks escaping an allowed root are rejected; `rmdir` rejects a final symlink even recursively (use `remove` on the link).
- **Host binary downloads (`proton_ext/net`):** `net.capability()` performs UTF-8 text HTTP requests without browser cookies or redirect following. For binary/authenticated file downloads on the host, call async `@net.download(url, destination, headers?, overwrite?, on_progress?)` inside backend MoonBit code: requires HTTP 200 (no redirects), decodes `gzip` and `identity` streams to a sibling temp file before atomic promotion, and requires `destination`'s parent directory to exist.
- **Child processes (`proton_ext/process`):** Spawned processes belong to the capability's application lifetime (`spawn` returning does not kill them). `kill` terminates a process and leaves its handle for `wait`; `wait` collects exit status and removes the handle. Reuse a single `@process.capability()` value when granting multiple renderer targets so they share one process registry.
- **Tray (`proton_ext/tray`):** Menus are flat (`normal`, `separator`, `checkbox`; no nested submenus). `menuItemClick` is the portable interaction event across macOS, Windows, and Linux; mouse click events target Windows primarily. Linux requires GTK 3 plus AppIndicator or Ayatana AppIndicator.
- **Notifications (`proton_ext/notification`):** Implemented on **macOS only** (requires a packaged `.app` bundle with a bundle identifier); Windows and Linux backends are unimplemented.
- **Linux desktop dependencies:** `dialog` requires a graphical GTK session; `clipboard` requires `wl-clipboard`, `xclip`, or `xsel`; `shell` requires `gio` (`open`, `trashItem`) and `dbus-send` + an `org.freedesktop.FileManager1` file manager (`revealItem`); `keepawake` requires `systemd-inhibit`/logind; `power_monitor` event watching requires GIO and the system D-Bus (5s startup deadline, no auto-reconnect).
- **Direct host system modules (`proton_*`):** When calling `proton_clipboard` (`read_text`, `write_text`), `proton_shell` (`open`, `reveal_item`, `trash_item`), `proton_keepawake` (`with_keepawake` / `acquire` + `release`), or `proton_power_monitor` (`with_watching`) directly from native MoonBit, all of those operations are `async`.
- **Custom typed extensions:** Define an `Extension` with `@proton_extension.typed(contract, fn(registrar) raise { registrar.bind(cmd, handler) })` (`moonbit-community/proton/extension`) and wrap it into a capability via `@proton_extension.capability(ext, scope?)`. Reuse the same `Extension` definition across `..capability(...)` calls; duplicate definitions with the same extension ID are rejected.

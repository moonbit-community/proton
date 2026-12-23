# `proton.project.json` and Packaging Reference

## `proton.project.json` schema

Only five top-level fields are recognized; unknown keys fail validation across all platforms (including inactive `platforms.<os>` blocks).

```json
{
  "identifier": "com.example.notes",
  "backend": {
    "path": ".",
    "package": "backend/app"
  },
  "frontend": {
    "path": "frontend",
    "dev_url": "http://127.0.0.1:4300",
    "before_dev": {
      "program": "warren",
      "args": ["dev", "--browser-entry", "main", "--direct", "--port", "4300"]
    },
    "before_build": "warren build --browser-entry main",
    "dist": "dist"
  },
  "package": {
    "product_name": "Notes",
    "copyright": "Copyright (c) 2026 Example Inc.",
    "version": "1.0.0",
    "icons": ["icons/app.icns", "icons/app.ico", "icons/app.png"],
    "prepare": "node scripts/prepare.mjs",
    "resources": ["resources"],
    "sign": { "binaries": [] },
    "url_schemes": ["notes"],
    "document_types": [
      { "name": "Note", "extensions": ["note"], "role": "Editor" }
    ],
    "output": "dist"
  },
  "platforms": {
    "macos": {
      "package": {
        "formats": ["app", "dmg"],
        "minimum_system_version": "13.0",
        "sign": { "binaries": ["resources/bin/**"] }
      }
    },
    "windows": {
      "package": {
        "formats": ["nsis"],
        "nsis_install_mode": "currentUser",
        "nsis_languages": ["English", "SimpChinese"],
        "nsis_include": "installer/hooks.nsh"
      }
    },
    "linux": {
      "package": {
        "formats": ["appimage"]
      }
    }
  }
}
```

### Path bases and command execution rules

- `identifier`: required; at least two dot-separated components (`[A-Za-z0-9][A-Za-z0-9-]*`). Cannot be overridden per platform.
- `backend.path`, `frontend.path`, `package.icons`, `package.resources`, `package.output`, `platforms.windows.package.nsis_include`: resolved relative to the `proton.project.json` directory.
- `frontend.dist`: resolved relative to `frontend.path` (or the configuration directory if `frontend.path` is omitted).
- `frontend.before_dev`: `{ "program", "args" }` object executed **directly** in `frontend.path` without a shell. Pass each flag/value as its own string in `args`. Use `{ "program": "sh", "args": ["-c", "npm run gen && npm run dev"] }` on macOS/Linux or `{ "program": "cmd.exe", "args": ["/d", "/c", "npm.cmd", "run", "dev"] }` on Windows when shell chaining or `.cmd` shims are needed. CLI override: `proton_cli dev --command <prog> --command-arg <arg>` (or `--no-frontend` for an externally running server).
- `frontend.before_build` (runs in `frontend.path`) and `package.prepare` (runs in configuration directory after build, before resource assembly; skipped by `build` and `package --dry-run`): executed via `sh -c` on Unix and `cmd /d /c` on Windows.
- `platforms.{macos,windows,linux}` overrides: objects merge field-by-field; **arrays replace** the shared array (`formats`, `icons`, `resources`, `sign.binaries`, `nsis_languages` do not append); `null` clears optional fields (`before_build`, `prepare`, `sign`). `package.version` is shared across platforms.
- Runtime access: `@proton.load_config()` returns the host-resolved `AppConfig` (`config.identifier`, `config.backend` with `app_package`, `config.frontend`, `config.package_config`). Development reads `proton.project.json` (plus `proton_cli dev` CLI overrides); packaged apps read `proton-package.json`.

## Host packaging formats and platform rules

`proton_cli package` targets the current host OS (no cross-compilation) and does not accept trailing `-- <moon-args>` (use `proton_cli build -- --release` for build-only Moon flags).

| Host | Formats (`--format`) | Default formats | Icon & tool prerequisites |
| --- | --- | --- | --- |
| macOS (`darwin-arm64`) | `app`, `zip`, `dmg` | `app`, `zip` | `.icns` icon; Xcode CLT (`dmg` uses `hdiutil`). `sign.binaries` accepts macOS-only `dir/**` trees (keep under `platforms.macos.package.sign` if also signing Windows). |
| Windows (`win32-x64`) | `app`, `zip`, `nsis` | `app`, `zip` | `.ico` icon linked via Windows SDK `rc.exe` (PNG is not auto-converted); GUI subsystem (no console window); `nsis` requires `makensis`. |
| Linux (`linux-x64`) | `appimage` | `appimage` | **Requires** a PNG in `package.icons` and `appimagetool` on `PATH` (default templates ship no icon). Extract with `--appimage-extract` if FUSE is unavailable. |

### Windows NSIS behavior and customization

- `nsis_install_mode` (`--nsis-install-mode`):
  - `currentUser` (default): installs to `%LOCALAPPDATA%\Programs\<ProductName>` (no UAC), reuses existing registered `InstallDir`, and writes `.proton-install` so installers refuse to overwrite or `RMDir /r` system roots or unrelated non-empty directories.
  - `perMachine`: installs under `Program Files` (UAC required).
  - `both`: NSIS MultiUser scope chooser (requests highest available privileges).
- Reinstalls and uninstalls target executables inside `$INSTDIR`, send graceful `WM_CLOSE` first (prompting interactively if still running or if another copy holds the same `identifier` lock), and offer a default-checked **Create a desktop shortcut** option on the interactive finish page.
- `package.copyright` sets the NSIS setup executable's file-property copyright.
- `nsis_languages` (`--nsis-language`, repeatable): ships localized MUI2 tables by default (`English`, `SimpChinese`, `TradChinese`, `Japanese`, `French`, `German`, `Spanish`, `PortugueseBR`, `Russian`); first listed language is the fallback.
- `nsis_include` (`--nsis-include <path>`): includes a custom `.nsh` header after `MUI_LANGUAGE` declarations; supports `PROTON_NSIS_HOOK_PREINSTALL`, `PROTON_NSIS_HOOK_POSTINSTALL`, `PROTON_NSIS_HOOK_PREUNINSTALL`, and `PROTON_NSIS_HOOK_POSTUNINSTALL`.

## Signing, notarization, and self-update metadata

`--release` selects the release binary only; pass `--sign` or `--notarize` (macOS; implies `--sign`) explicitly and supply credentials via environment variables:

- **macOS:** `PROTON_MACOS_SIGNING_IDENTITY` (required), `PROTON_MACOS_ENTITLEMENTS`, `PROTON_MACOS_NOTARY_PROFILE` (fallback `PROTON_NOTARY_PROFILE`), `PROTON_MACOS_BUILD_NUMBER`, `PROTON_MACOS_ALLOW_ADHOC=1` (local diagnostics only).
- **Windows:** `PROTON_WINDOWS_CERTIFICATE` (required), `PROTON_WINDOWS_CERTIFICATE_PASSWORD`, `PROTON_WINDOWS_TIMESTAMP_URL` (default `http://timestamp.digicert.com`; `none` disables).

### Update manifest generation (schema 3)

Pass both `--updater-base-url <https-url>` and `--updater-published-at <YYYY-MM-DDTHH:MM:SSZ>` to `proton_cli package`.

- Requires the host's self-update format to be built: `zip` (`.app.zip`) on macOS, `nsis` (`-setup.exe`) on Windows, or `appimage` (`.AppImage`) on Linux.
- `package.version` (or `--version`) must be strict `major.minor.patch` (`Int32` components, no leading zeros or pre-release suffixes) and strictly increase per release.
- Emits `<artifact>.sha256` and an unsigned schema-3 fragment `latest-<platform>.json` with percent-encoded HTTPS `platforms.<id>.url`. Every platform `url` in the final manifest must be a valid HTTPS URI with no raw spaces or non-ASCII bytes (any malformed entry fails parsing of the whole manifest).
- Publisher workflow: RSA/SHA-256 sign each platform artifact into `platforms.<id>.signature` (lowercase hex), merge platform entries into one manifest JSON, sign the final manifest bytes into `<endpoint>.sig` (lowercase hex), and serve artifacts, `<endpoint>`, and `<endpoint>.sig` over HTTPS.

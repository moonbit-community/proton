///|
/// Builds a reusable configuration record for white-box rendering and dispatch tests.
fn sample_config(
  name~ : String = "MoonBit App",
  app_path~ : String = "/usr/bin/moonbit",
  identifier~ : String = "moonbit-app",
  launch_in_background~ : Bool = false,
  background_arg~ : String = "--hidden",
  extra_arguments~ : Array[String] = [],
) -> AutoLaunchConfig {
  {
    name,
    app_path,
    identifier,
    launch_in_background,
    background_arg,
    extra_arguments,
  }
}

///|
/// Builds a reusable launcher value for white-box behavior tests.
fn sample_launcher(
  name~ : String = "MoonBit App",
  app_path~ : String = "/usr/bin/moonbit",
  identifier~ : String = "moonbit-app",
  launch_in_background~ : Bool = false,
  background_arg~ : String = "--hidden",
  extra_arguments~ : Array[String] = [],
) -> AutoLaunch {
  {
    config: sample_config(
      name~,
      app_path~,
      identifier~,
      launch_in_background~,
      background_arg~,
      extra_arguments~,
    ),
  }
}

///|
/// Returns the expected file-backed startup entry path for `platform`.
fn expected_entry_path(
  platform : Platform,
  home_directory : String,
  identifier : String,
) -> String {
  match platform {
    Macos => launch_agent_path(home_directory, identifier)
    Linux => linux_desktop_path(home_directory, identifier)
    _ => ""
  }
}

///|
/// Verifies platform codes map to the expected runtime backends.
test "platform mapping and backend selection" {
  assert_eq(platform_from_code(0), Unsupported)
  assert_eq(platform_from_code(1), Windows)
  assert_eq(platform_from_code(2), Macos)
  assert_eq(platform_from_code(3), Linux)
  assert_eq(backend_for_platform(Windows), WindowsRegistry)
  assert_eq(backend_for_platform(Macos), MacLaunchAgent)
  assert_eq(backend_for_platform(Linux), LinuxDesktopEntry)
  assert_eq(backend_for_platform(Unsupported), UnsupportedBackend)
}

///|
/// Verifies identifier sanitization remains stable for typical caller input.
test "identifier sanitization is stable" {
  assert_eq(sanitize_identifier("MoonBit Auto Launch"), "moonbit-auto-launch")
  assert_eq(sanitize_identifier("  Hello__World  "), "hello__world")
  assert_eq(sanitize_identifier("%%%"), "")
  assert_eq(default_identifier("MoonBit App", None), "moonbit-app")
  assert_eq(default_identifier("MoonBit App", Some("Custom ID")), "custom-id")
  assert_eq(default_identifier("%%%", None), "auto-launch")
}

///|
/// Verifies absolute-path detection covers the supported Windows and Unix forms.
test "absolute path detection covers windows and unix styles" {
  assert_true(is_absolute_path(Windows, "C:\\Windows\\notepad.exe"))
  assert_true(is_absolute_path(Windows, "C:/Windows/notepad.exe"))
  assert_true(is_absolute_path(Windows, "\\\\server\\share\\app.exe"))
  assert_false(is_absolute_path(Windows, "app.exe"))
  assert_true(is_absolute_path(Linux, "/usr/bin/app"))
  assert_true(is_absolute_path(Macos, "/Applications/App"))
  assert_false(is_absolute_path(Unsupported, "/unsupported"))
  assert_false(is_absolute_path(Linux, "./app"))
}

///|
/// Verifies background and extra arguments are assembled in the expected order.
test "program arguments include background switch when requested" {
  let visible = sample_config(
    name="Visible App",
    app_path="/usr/bin/app",
    identifier="visible-app",
    extra_arguments=["--flag"],
  )
  let hidden = sample_config(
    name="Hidden App",
    app_path="/usr/bin/app",
    identifier="hidden-app",
    launch_in_background=true,
    background_arg="--background",
    extra_arguments=["--flag", "value"],
  )

  assert_eq(build_program_arguments(visible), ["/usr/bin/app", "--flag"])
  assert_eq(build_program_arguments(hidden), [
    "/usr/bin/app", "--background", "--flag", "value",
  ])
}

///|
/// Verifies Windows command-line quoting handles common escaping edge cases.
test "windows quoting escapes spaces quotes and trailing backslashes" {
  assert_eq(
    windows_quote_argument("C:\\Program Files\\App\\app.exe"),
    "\"C:\\Program Files\\App\\app.exe\"",
  )
  assert_eq(windows_quote_argument("say \"hello\""), "\"say \\\"hello\\\"\"")
  assert_eq(windows_quote_argument("C:\\temp\\"), "\"C:\\temp\\\\\"")
}

///|
/// Verifies desktop-entry quoting and plist XML escaping stay deterministic.
test "desktop quoting and xml escaping are deterministic" {
  assert_eq(
    desktop_quote_argument("/opt/My App/app \"$HOME\""),
    "\"/opt/My App/app \\\"\\$HOME\\\"\"",
  )
  assert_eq(
    xml_escape("MoonBit & <Launch> \"App\""),
    "MoonBit &amp; &lt;Launch&gt; &quot;App&quot;",
  )
}

///|
/// Verifies Linux desktop-entry paths and file contents render correctly.
test "join paths and render linux desktop entries" {
  let config = sample_config(
    app_path="/usr/bin/moonbit",
    launch_in_background=true,
    extra_arguments=["--profile", "work"],
  )
  assert_eq(
    linux_desktop_path("/home/moonbit", "moonbit-app"),
    "/home/moonbit/.config/autostart/moonbit-app.desktop",
  )
  assert_eq(join_unix_path("/home/moonbit/", "child"), "/home/moonbit/child")
  let contents = linux_desktop_contents(config)
  assert_true(contents.contains("Name=MoonBit App"))
  assert_true(
    contents.contains(
      "Exec=/usr/bin/env -- \"/usr/bin/moonbit\" \"--hidden\" \"--profile\" \"work\"",
    ),
  )

  let simple_contents = linux_desktop_contents(
    sample_config(
      name="Simple App",
      app_path="/usr/bin/simple",
      identifier="simple-app",
    ),
  )
  assert_true(
    simple_contents.contains("Exec=/usr/bin/env -- \"/usr/bin/simple\""),
  )
}

///|
test "linux desktop entry preserves literal metadata and exec arguments" {
  let contents = linux_desktop_contents(
    sample_config(
      name="Moon\\App\nInjected=true\r\t月",
      app_path="/opt/100%/My App/app",
      launch_in_background=true,
      extra_arguments=[
        "", "two words", "%f", "a\"b\\c$d`e", "line\nbreak\t\rend", "你好",
      ],
    ),
  )
  assert_eq(
    contents,
    (
      #|[Desktop Entry]
      #|Type=Application
      #|Version=1.0
      #|Name=Moon\\App\nInjected=true\r\t月
      #|Comment=Launch Moon\\App\nInjected=true\r\t月 automatically at login
      #|Exec=/usr/bin/env -- "/opt/100%%/My App/app" "--hidden" "" "two words" "%%f" "a\\"b\\\\c\\$d\\`e" "line\nbreak\t\rend" "你好"
      #|Terminal=false
      #|StartupNotify=false
      #|
    ),
  )
}

///|
/// Verifies macOS LaunchAgent paths and plist contents render correctly.
test "render mac launch agents" {
  let config = sample_config(
    app_path="/Applications/MoonBit.app/Contents/MacOS/MoonBit",
    extra_arguments=["--agent"],
  )
  assert_eq(
    launch_agent_path("/Users/moonbit", "moonbit-app"),
    "/Users/moonbit/Library/LaunchAgents/moonbit-app.plist",
  )
  let contents = mac_launch_agent_contents(config)
  assert_true(contents.contains("<string>moonbit-app</string>"))
  assert_true(
    contents.contains(
      "<string>/Applications/MoonBit.app/Contents/MacOS/MoonBit</string>",
    ),
  )
  assert_true(contents.contains("<string>--agent</string>"))

  match file_entry_result(config, Macos, "/Users/moonbit") {
    Ok(entry) => {
      assert_eq(
        entry.file_path,
        "/Users/moonbit/Library/LaunchAgents/moonbit-app.plist",
      )
      assert_true(entry.contents.contains("<key>RunAtLoad</key>"))
    }
    _ => fail("expected macOS file entry")
  }
}

///|
/// Verifies supported and unsupported backends resolve the expected entry specs.
test "entry specs cover supported and unsupported branches" {
  let windows_config = sample_config(
    app_path="C:\\Program Files\\MoonBit\\moonbit.exe",
    launch_in_background=true,
    extra_arguments=["--trace"],
  )

  let command = windows_command(windows_config)
  assert_true(command.contains("\"C:\\Program Files\\MoonBit\\moonbit.exe\""))
  assert_true(command.contains("\"--hidden\""))
  assert_true(command.contains("\"--trace\""))

  match file_entry_result(windows_config, Unsupported, "/tmp") {
    Err(UnsupportedPlatform(Unsupported)) => ()
    _ => fail("expected UnsupportedPlatform")
  }
}

///|
/// Verifies platform dispatch routes enable, disable, and lookup calls correctly.
test "enable disable and is_enabled cover platform dispatch" {
  let launcher = sample_launcher()

  let mut observed_path = ""
  let mut observed_windows_name = ""
  let mut observed_windows_command = ""

  let enable_linux = enable_with(
    launcher,
    Linux,
    fn() { Ok("/home/moonbit") },
    fn(name, _command) {
      observed_windows_name = name
      Ok(())
    },
    fn(path, _contents) {
      observed_path = path
      Ok(())
    },
  )
  assert_eq(enable_linux, Ok(()))
  assert_eq(
    observed_path,
    expected_entry_path(Linux, "/home/moonbit", "moonbit-app"),
  )
  assert_eq(observed_windows_name, "")

  let disable_linux = disable_with(
    launcher,
    Linux,
    fn() { Ok("/home/moonbit") },
    fn(name) {
      observed_windows_name = name
      Ok(())
    },
    fn(path) {
      observed_path = path
      Ok(())
    },
  )
  assert_eq(disable_linux, Ok(()))
  assert_eq(
    observed_path,
    expected_entry_path(Linux, "/home/moonbit", "moonbit-app"),
  )

  let enabled_windows = is_enabled_with(
    launcher,
    Windows,
    fn() { Ok("/ignored") },
    fn(name) {
      observed_windows_name = name
      Ok(true)
    },
    fn(_path) { Ok(false) },
  )
  assert_eq(enabled_windows, Ok(true))
  assert_eq(observed_windows_name, "moonbit-app")

  let enable_windows = enable_with(
    launcher,
    Windows,
    fn() { Ok("/ignored") },
    fn(name, command) {
      observed_windows_name = name
      observed_windows_command = command
      Ok(())
    },
    fn(_path, _contents) { Ok(()) },
  )
  assert_eq(enable_windows, Ok(()))
  assert_eq(observed_windows_name, "moonbit-app")
  assert_true(observed_windows_command.contains("/usr/bin/moonbit"))

  let disable_windows = disable_with(
    launcher,
    Windows,
    fn() { Ok("/ignored") },
    fn(name) {
      observed_windows_name = name
      Ok(())
    },
    fn(_path) { Ok(()) },
  )
  assert_eq(disable_windows, Ok(()))
  assert_eq(observed_windows_name, "moonbit-app")

  let disable_macos = disable_with(
    launcher,
    Macos,
    fn() { Ok("/Users/moonbit") },
    fn(_name) { Ok(()) },
    fn(path) {
      observed_path = path
      Ok(())
    },
  )
  assert_eq(disable_macos, Ok(()))
  assert_eq(
    observed_path,
    expected_entry_path(Macos, "/Users/moonbit", "moonbit-app"),
  )

  let enable_macos = enable_with(
    launcher,
    Macos,
    fn() { Ok("/Users/moonbit") },
    fn(_name, _command) { Ok(()) },
    fn(path, _contents) {
      observed_path = path
      Ok(())
    },
  )
  assert_eq(enable_macos, Ok(()))
  assert_eq(
    observed_path,
    expected_entry_path(Macos, "/Users/moonbit", "moonbit-app"),
  )

  match
    enable_with(
      launcher,
      Linux,
      fn() { Err(HomeDirectoryUnavailable) },
      fn(_name, _command) { Ok(()) },
      fn(_path, _contents) { Ok(()) },
    ) {
    Err(HomeDirectoryUnavailable) => ()
    _ => fail("expected home directory failure")
  }

  match
    enable_with(
      launcher,
      Unsupported,
      fn() { Ok("/ignored") },
      fn(_name, _command) { Ok(()) },
      fn(_path, _contents) { Ok(()) },
    ) {
    Err(UnsupportedPlatform(Unsupported)) => ()
    _ => fail("expected unsupported enable result")
  }

  match
    disable_with(
      launcher,
      Macos,
      fn() { Err(HomeDirectoryUnavailable) },
      fn(_name) { Ok(()) },
      fn(_path) { Ok(()) },
    ) {
    Err(HomeDirectoryUnavailable) => ()
    _ => fail("expected home directory failure")
  }

  match
    is_enabled_with(
      launcher,
      Linux,
      fn() { Err(HomeDirectoryUnavailable) },
      fn(_name) { Ok(false) },
      fn(_path) { Ok(false) },
    ) {
    Err(HomeDirectoryUnavailable) => ()
    _ => fail("expected home directory failure")
  }

  let enabled_linux = is_enabled_with(
    launcher,
    Linux,
    fn() { Ok("/home/moonbit") },
    fn(_name) { Ok(false) },
    fn(path) {
      observed_path = path
      Ok(true)
    },
  )
  assert_eq(enabled_linux, Ok(true))
  assert_eq(
    observed_path,
    expected_entry_path(Linux, "/home/moonbit", "moonbit-app"),
  )

  let enabled_macos = is_enabled_with(
    launcher,
    Macos,
    fn() { Ok("/Users/moonbit") },
    fn(_name) { Ok(false) },
    fn(path) {
      observed_path = path
      Ok(true)
    },
  )
  assert_eq(enabled_macos, Ok(true))
  assert_eq(
    observed_path,
    expected_entry_path(Macos, "/Users/moonbit", "moonbit-app"),
  )

  match
    disable_with(
      launcher,
      Unsupported,
      fn() { Ok("/ignored") },
      fn(_name) { Ok(()) },
      fn(_path) { Ok(()) },
    ) {
    Err(UnsupportedPlatform(Unsupported)) => ()
    _ => fail("expected unsupported disable result")
  }

  match
    is_enabled_with(
      launcher,
      Unsupported,
      fn() { Ok("/ignored") },
      fn(_name) { Ok(false) },
      fn(_path) { Ok(false) },
    ) {
    Err(UnsupportedPlatform(Unsupported)) => ()
    _ => fail("expected unsupported is_enabled result")
  }
}

///|
/// Verifies injected constructor dependencies surface unsupported and probe failures.
test "new_with covers unsupported and executable path failures" {
  match
    new_with(Unsupported, "MoonBit", None, false, "--hidden", [], None, get_current_executable_path=fn() {
      Ok("/bin/true")
    }) {
    Err(UnsupportedPlatform(Unsupported)) => ()
    _ => fail("expected UnsupportedPlatform")
  }

  match
    new_with(Linux, "MoonBit", None, false, "--hidden", [], None, get_current_executable_path=fn() {
      Err(ExecutablePathUnavailable)
    }) {
    Err(ExecutablePathUnavailable) => ()
    _ => fail("expected ExecutablePathUnavailable")
  }
}

///|
test "Linux rejects equals in executable paths but permits it in arguments" {
  for platform in [Platform::Linux, Macos] {
    let result = new_with(
      platform,
      "App",
      Some("/opt/app=name"),
      false,
      "--hidden",
      [],
      None,
      get_current_executable_path=fn() { Ok("/unused") },
    )
    match (platform, result) {
      (Linux, Err(UnsupportedExecutablePath("/opt/app=name"))) => ()
      (Macos, Ok(_)) => ()
      _ => fail("unexpected executable path validation result")
    }
  }
  let result = new_with(
    Linux,
    "App",
    Some("/opt/100% App"),
    false,
    "--hidden",
    ["key=value"],
    None,
    get_current_executable_path=fn() { Ok("/unused") },
  )
  assert_true(result is Ok(_))
}

///|
/// Verifies pure helper functions map native status codes into typed results.
test "pure ffi result helpers cover success and error mappings" {
  assert_eq(
    optional_path_result(Some("/bin/true"), ExecutablePathUnavailable),
    Ok("/bin/true"),
  )
  match optional_path_result(None, HomeDirectoryUnavailable) {
    Err(HomeDirectoryUnavailable) => ()
    _ => fail("expected HomeDirectoryUnavailable")
  }

  assert_eq(unit_result_from_status(0, "action", "fallback"), Ok(()))
  match unit_result_from_status(1, "action", "fallback") {
    Err(NativeFailure(action="action", ..)) => ()
    _ => fail("expected NativeFailure")
  }

  assert_eq(bool_result_from_status(0, "action", "fallback"), Ok(false))
  assert_eq(bool_result_from_status(1, "action", "fallback"), Ok(true))
  match bool_result_from_status(2, "action", "fallback") {
    Err(NativeFailure(action="action", ..)) => ()
    _ => fail("expected NativeFailure")
  }
}

///|
/// Verifies file-entry resolution forwards home-directory failures unchanged.
test "resolve_file_entry forwards home lookup failures" {
  let launcher = sample_launcher()

  match
    resolve_file_entry(launcher, Linux, fn() { Err(HomeDirectoryUnavailable) }) {
    Err(HomeDirectoryUnavailable) => ()
    _ => fail("expected HomeDirectoryUnavailable")
  }

  match resolve_file_entry(launcher, Macos, fn() { Ok("/Users/moonbit") }) {
    Ok(entry) =>
      assert_eq(
        entry.file_path,
        expected_entry_path(Macos, "/Users/moonbit", "moonbit-app"),
      )
    _ => fail("expected macOS file entry")
  }

  match resolve_file_entry(launcher, Unsupported, fn() { Ok("/tmp") }) {
    Err(UnsupportedPlatform(Unsupported)) => ()
    _ => fail("expected UnsupportedPlatform")
  }

  match resolve_file_entry(launcher, Linux, fn() { Ok("/home/moonbit") }) {
    Ok(entry) =>
      assert_eq(
        entry.file_path,
        expected_entry_path(Linux, "/home/moonbit", "moonbit-app"),
      )
    _ => fail("expected Linux file entry")
  }
}

///|
async test "native file helpers preserve UTF-8 non-ASCII paths" {
  let root = @async_fs.tmpdir(prefix="proton-auto-launch-")
  defer (@async_fs.remove(root, recursive=true) catch { _ => () })
  let sep = if current_platform() == Windows { "\\" } else { "/" }
  let target = root + sep + "测试目录" + sep + "启动项.plist"
  assert_eq(file_exists_result(target), Ok(false))
  assert_eq(write_text_file_result(target, "<plist>测试</plist>\n"), Ok(()))
  assert_eq(file_exists_result(target), Ok(true))
  assert_eq(remove_file_result(target), Ok(()))
  assert_eq(file_exists_result(target), Ok(false))
}

///|
test "configuration decoding uses typed defaults" {
  let config = decode_package_config("{\"schema_version\":1}", "test.json")
  assert_eq(config.formats, None)
  assert_eq(config.sign, None)
  assert_eq(config.nsis_install_mode, None)
}

///|
async test "standalone NSIS configuration and command-line modes are accepted" {
  let required_args = [
    "--executable", "probe.exe", "--product-name", "Probe", "--identifier", "dev.proton.probe",
    "--version", "1.0.0",
  ]
  let default_spec = package_spec(command().parse(argv=required_args, env={}))
  assert_eq(default_spec.nsis_install_mode, CurrentUser)
  let args = required_args.copy()
  args.append(["--nsis-install-mode", "perMachine"])
  let spec = package_spec(command().parse(argv=args, env={}))
  assert_eq(spec.nsis_install_mode, PerMachine)
  let config = decode_package_config(
    "{\"schema_version\":1,\"nsis_install_mode\":\"both\",\"nsis_languages\":[\"English\",\"SimpChinese\"],\"nsis_include\":\"hooks.nsh\"}",
    "test.json",
  )
  assert_eq(config.nsis_install_mode, Some("both"))
  assert_eq(config.nsis_languages, Some(["English", "SimpChinese"]))
  assert_eq(config.nsis_include, Some("hooks.nsh"))
  let cli_override = required_args.copy()
  cli_override.append([
    "--nsis-language", "SimpChinese", "--nsis-language", "English", "--nsis-include",
    "custom/hooks.nsh",
  ])
  let override_spec = package_spec(command().parse(argv=cli_override, env={}))
  assert_eq(override_spec.nsis_languages, ["SimpChinese", "English"])
  assert_true(
    override_spec.nsis_include
    .unwrap()
    .replace_all(old="\\", new="/")
    .has_suffix("custom/hooks.nsh"),
  )
}

///|
test "invalid configuration is a regular error" {
  try
    ignore(
      decode_package_config(
        "{\"schema_version\":1,\"payloads\":false}", "test.json",
      ),
    )
  catch {
    InvalidConfig(path~, ..) => inspect(path, content="test.json")
    _ => fail("expected an invalid configuration error")
  } noraise {
    _ => fail("expected configuration decoding to fail")
  }
}

///|
test "missing merged options are regular errors" {
  try ignore(required(None, "executable")) catch {
    MissingOption(name~) => inspect(name, content="executable")
    _ => fail("expected a missing option error")
  } noraise {
    _ => fail("expected required option validation to fail")
  }
}

///|
async test "standalone macOS minimum accepts CLI and JSON configuration" {
  let args = [
    "--executable", "probe", "--product-name", "Probe", "--identifier", "com.example.probe",
    "--version", "1.0.0", "--macos-minimum-system-version", "15.0",
  ]
  let spec = package_spec(command().parse(argv=args, env={}))
  assert_eq(spec.macos_minimum_system_version, Some("15.0"))
  let config = decode_package_config(
    "{\"schema_version\":1,\"macos_minimum_system_version\":\"15.0\"}", "test.json",
  )
  assert_eq(config.macos_minimum_system_version, Some("15.0"))
}

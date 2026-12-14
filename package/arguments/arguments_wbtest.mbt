///|
fn parse_arguments(args : Array[String]) -> PackageArguments raise {
  let command = @argparse.Command("package", flags=flags(), options=options())
  from_matches(command.parse(argv=args, env=Map([])))
}

///|
test "shared package arguments parse metadata and repeated values" {
  let arguments = parse_arguments([
    "--product-name", "Demo", "--identifier", "com.example.demo", "--version", "1.2.3",
    "--format", "app", "--format", "zip", "--output", "dist", "--icon", "app.icns",
    "--url-scheme", "demo", "--notarize",
  ])
  assert_eq(arguments.product_name, Some("Demo"))
  assert_eq(arguments.identifier, Some("com.example.demo"))
  assert_eq(arguments.version, Some("1.2.3"))
  assert_eq(arguments.formats, [App, Zip])
  assert_eq(arguments.output, Some("dist"))
  assert_eq(arguments.icons, ["app.icns"])
  assert_eq(arguments.url_schemes, ["demo"])
  assert_true(arguments.sign)
  assert_true(arguments.notarize)
}

///|
test "NSIS install mode arguments are optional and validated" {
  assert_eq(parse_arguments([]).nsis_install_mode, None)
  for
    entry in [
      ("currentUser", @package.NsisInstallMode::CurrentUser),
      ("perMachine", PerMachine),
      ("both", Both),
    ] {
    let (name, mode) = entry
    assert_eq(
      parse_arguments(["--nsis-install-mode", name]).nsis_install_mode,
      Some(mode),
    )
  }
  try parse_arguments(["--nsis-install-mode", "admin"]) catch {
    @package.PackagePlanError::UnsupportedNsisInstallMode(value~) =>
      assert_eq(value, "admin")
    _ => fail("expected an invalid NSIS mode")
  } noraise {
    _ => fail("expected argument parsing to fail")
  }
  let nsis_args = parse_arguments([
    "--nsis-language", "English", "--nsis-language", "SimpChinese", "--nsis-include",
    "windows/hooks.nsh",
  ])
  assert_eq(nsis_args.nsis_languages, ["English", "SimpChinese"])
  assert_eq(nsis_args.nsis_include, Some("windows/hooks.nsh"))
  try parse_arguments(["--nsis-language", "zh-CN"]) catch {
    @package.PackagePlanError::UnsupportedNsisLanguage(value~) =>
      assert_eq(value, "zh-CN")
    _ => fail("expected an unsupported NSIS language error")
  } noraise {
    _ => fail("expected invalid NSIS language to fail")
  }
}

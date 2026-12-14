///|
test "NSIS modes use Tauri-compatible names and default to current user" {
  assert_eq(package_test_spec([Nsis]).nsis_install_mode, CurrentUser)
  for
    entry in [
      ("currentUser", CurrentUser),
      ("perMachine", PerMachine),
      ("both", Both),
    ] {
    let (name, mode) = entry
    assert_eq(NsisInstallMode::parse(name), mode)
    assert_eq(mode.to_string(), name)
  }
  try NsisInstallMode::parse("admin") catch {
    error => assert_eq(error, UnsupportedNsisInstallMode(value="admin"))
  } noraise {
    _ => fail("expected an invalid NSIS mode")
  }
}

///|
test "NSIS installation scopes wire permissions contexts directory guards and pages" {
  let base_spec = PackageSpec(
    "/tmp/demo",
    "Demo App",
    "dev.proton.demo",
    "1.2.3",
    [Nsis],
    "/tmp/dist",
    url_schemes=["devtoys"],
    nsis_languages=["English"],
  )
  let (current_header, current_body) = windows_installer_script(
      base_spec,
      "C:\\stage\\Demo App",
      output_file="demo-app-setup.exe",
    )
    .split_once("Function .onInit\n")
    .unwrap()
  inspect(
    current_header.to_owned(),
    content=(
      #|Unicode true
      #|ManifestDPIAware true
      #|SetCompressor /SOLID lzma
      #|
      #|!include "FileFunc.nsh"
      #|!include "LogicLib.nsh"
      #|!include "MUI2.nsh"
      #|!include "Win\COM.nsh"
      #|
      #|Var ProtonUpdate
      #|Var ProtonUpdatePid
      #|Var ProtonUpdateCreated
      #|Var ProtonUpdateLock
      #|Var ProtonUpdateReady
      #|Var ProtonInstanceLock
      #|Var ProtonDirStatus
      #|Var ProtonTargetOwned
      #|Var ProtonPreviousAction
      #|Var ProtonPreservedPrevious
      #|Var ProtonRunningCount
      #|Var ProtonSentClose
      #|Name "Demo App"
      #|OutFile "demo-app-setup.exe"
      #|RequestExecutionLevel user
      #|InstallDir "$LOCALAPPDATA\Programs\Demo App"
      #|InstallDirRegKey HKCU "Software\dev.proton.demo" "InstallDir"
      #|
      #|!define MUI_ABORTWARNING
      #|!define MUI_PAGE_CUSTOMFUNCTION_LEAVE ProtonDirectoryPageLeave
      #|!insertmacro MUI_PAGE_DIRECTORY
      #|!insertmacro MUI_PAGE_INSTFILES
      #|!define MUI_FINISHPAGE_SHOWREADME
      #|!define MUI_FINISHPAGE_SHOWREADME_TEXT "$(ProtonCreateDesktopShortcut)"
      #|!define MUI_FINISHPAGE_SHOWREADME_FUNCTION CreateDesktopShortcut
      #|!insertmacro MUI_PAGE_FINISH
      #|!insertmacro MUI_UNPAGE_CONFIRM
      #|!insertmacro MUI_UNPAGE_INSTFILES
      #|!insertmacro MUI_LANGUAGE "English"
      #|
      #|VIProductVersion "1.2.3.0"
      #|VIAddVersionKey /LANG=${LANG_ENGLISH} "ProductName" "Demo App"
      #|VIAddVersionKey /LANG=${LANG_ENGLISH} "FileVersion" "1.2.3"
      #|VIAddVersionKey /LANG=${LANG_ENGLISH} "ProductVersion" "1.2.3"
      #|VIAddVersionKey /LANG=${LANG_ENGLISH} "FileDescription" "Demo App Setup"
      #|
      #|LangString ProtonCreateDesktopShortcut ${LANG_ENGLISH} "Create a desktop shortcut"
      #|LangString ProtonUnsafeInstallDir ${LANG_ENGLISH} "Choose a dedicated folder for $(^Name) instead of a drive or system directory."
      #|LangString ProtonForeignInstallDir ${LANG_ENGLISH} "The selected folder already contains unrelated files. Choose an empty folder or an existing $(^Name) installation."
      #|LangString ProtonForeignUninstallDir ${LANG_ENGLISH} "The installation directory is not owned by $(^Name) and cannot be removed automatically."
      #|LangString ProtonAppRunningPrompt ${LANG_ENGLISH} "$(^Name) is still running. Close it and click Yes to retry, click No to force it to close, or click Cancel to abort."
      #|LangString ProtonExternalInstancePrompt ${LANG_ENGLISH} "Another copy of $(^Name) is running. Close it and click Retry to continue."
      #|
      #|
    ),
  )
  let (machine_header, machine_body) = windows_installer_script(
      { ..base_spec, nsis_install_mode: PerMachine, },
      "C:\\stage\\Demo App",
      output_file="demo-app-setup.exe",
    )
    .split_once("Function .onInit\n")
    .unwrap()
  assert_true(machine_header.contains("RequestExecutionLevel admin"))
  assert_true(
    machine_header.contains("InstallDir \"$PROGRAMFILES64\\Demo App\""),
  )
  assert_true(
    machine_header.contains(
      "InstallDirRegKey HKLM \"Software\\dev.proton.demo\" \"InstallDir\"",
    ),
  )
  assert_true(machine_body.to_owned().has_prefix("  SetShellVarContext all\n"))
  assert_true(
    current_body.to_owned().has_prefix("  SetShellVarContext current\n"),
  )
  let (both_header, both_body) = windows_installer_script(
      { ..base_spec, nsis_install_mode: Both, },
      "C:\\stage\\Demo App",
      output_file="demo-app-setup.exe",
    )
    .split_once("Function .onInit\n")
    .unwrap()
  assert_true(both_header.contains("!define MULTIUSER_MUI"))
  assert_true(both_header.contains("!insertmacro MULTIUSER_PAGE_INSTALLMODE"))
  assert_true(both_body.contains("!insertmacro MULTIUSER_INIT"))
  assert_true(both_body.contains("!insertmacro MULTIUSER_UNINIT"))
  assert_true(
    both_body.contains("Uninstall.exe$\\\" /$MultiUser.InstallMode\""),
  )
  let (_, registration) = current_body
    .to_owned()
    .split_once("install_complete:\n")
    .unwrap()
  let (registration_head, _) = registration
    .to_owned()
    .split_once("Section \"Uninstall\"\n")
    .unwrap()
  inspect(
    registration_head.to_owned(),
    content=(
      #|  SetOutPath "$INSTDIR"
      #|
      #|  WriteRegStr SHCTX "Software\dev.proton.demo" "InstallDir" "$INSTDIR"
      #|  WriteRegStr SHCTX "Software\dev.proton.demo" "Version" "1.2.3"
      #|  WriteRegStr SHCTX "Software\Microsoft\Windows\CurrentVersion\Uninstall\dev.proton.demo" "DisplayName" "Demo App"
      #|  WriteRegStr SHCTX "Software\Microsoft\Windows\CurrentVersion\Uninstall\dev.proton.demo" "DisplayVersion" "1.2.3"
      #|  WriteRegStr SHCTX "Software\Microsoft\Windows\CurrentVersion\Uninstall\dev.proton.demo" "UninstallString" "$\"$INSTDIR\Uninstall.exe$\""
      #|  WriteRegStr SHCTX "Software\Microsoft\Windows\CurrentVersion\Uninstall\dev.proton.demo" "InstallLocation" "$INSTDIR"
      #|  WriteRegStr SHCTX "Software\Microsoft\Windows\CurrentVersion\Uninstall\dev.proton.demo" "DisplayIcon" "$INSTDIR\demo-app.exe"
      #|  WriteRegDWORD SHCTX "Software\Microsoft\Windows\CurrentVersion\Uninstall\dev.proton.demo" "NoModify" 1
      #|  WriteRegDWORD SHCTX "Software\Microsoft\Windows\CurrentVersion\Uninstall\dev.proton.demo" "NoRepair" 1
      #|
      #|  WriteRegStr SHCTX "Software\Classes\devtoys" "" "URL:devtoys"
      #|  WriteRegStr SHCTX "Software\Classes\devtoys" "URL Protocol" ""
      #|  WriteRegStr SHCTX "Software\Classes\devtoys\shell\open\command" "" "$\"$INSTDIR\demo-app.exe$\" $\"%1$\""
      #|  CreateShortCut "$SMPROGRAMS\Demo App.lnk" "$INSTDIR\demo-app.exe"
      #|!ifmacrodef PROTON_NSIS_HOOK_POSTINSTALL
      #|  !insertmacro PROTON_NSIS_HOOK_POSTINSTALL
      #|!endif
      #|  ${If} $ProtonUpdate == "1"
      #|    ${If} $ProtonInstanceLock != ""
      #|      System::Call 'kernel32::CloseHandle(p $ProtonInstanceLock)'
      #|    ${EndIf}
      #|    Exec '"$INSTDIR\demo-app.exe"'
      #|    Delete /REBOOTOK "$EXEPATH"
      #|  ${EndIf}
      #|SectionEnd
      #|Function CreateDesktopShortcut
      #|  IfFileExists "$DESKTOP\Demo App.lnk" done
      #|  CreateShortCut "$DESKTOP\Demo App.lnk" "$INSTDIR\demo-app.exe"
      #|done:
      #|FunctionEnd
      #|
      #|
    ),
  )
}

///|
test "NSIS localization custom hooks graceful close and instance mutex hash are wired" {
  // Exact 64-bit hash parity with `proton_app_instance_hash` in C:
  // offset = 1469598103934665603 (0x14650fb0739d0383), prime = 1099511628211.
  assert_eq(windows_app_instance_hash_hex(""), "14650fb0739d0383")
  let default_script = windows_installer_script(
    package_test_spec([Nsis]),
    "C:\\stage\\Demo App",
  )
  assert_true(default_script.contains("!insertmacro MUI_LANGUAGE \"English\""))
  assert_true(
    default_script.contains("!insertmacro MUI_LANGUAGE \"SimpChinese\""),
  )
  assert_true(
    default_script.contains(
      "LangString ProtonCreateDesktopShortcut ${LANG_SIMPCHINESE} \"创建桌面快捷方式\"",
    ),
  )
  assert_true(default_script.contains("ProtonNativeWindow"))
  assert_true(
    default_script.contains(
      "System::Call 'user32::PostMessageW(p r4, i 0x0010, p 0, p 0) i .r7'",
    ),
  )
  let expected_hash = windows_app_instance_hash_hex("dev.proton.demo")
  assert_eq(expected_hash.length(), 16)
  assert_true(
    default_script.contains("Local\\Proton.AppInstance.$1." + expected_hash),
  )
  assert_true(default_script.contains("Call un.ProtonValidateUninstallDir"))
  let hooked_spec = PackageSpec(
    "/tmp/demo",
    "Demo App",
    "dev.proton.demo",
    "1.2.3",
    [Nsis],
    "/tmp/dist",
    nsis_languages=["SimpChinese", "English"],
    nsis_include="C:\\project\\windows\\hooks-$1.nsh",
  )
  let hooked_script = windows_installer_script(
    hooked_spec, "C:\\stage\\Demo App",
  )
  let (_, after_pages) = hooked_script
    .split_once("!insertmacro MUI_UNPAGE_INSTFILES\n")
    .unwrap()
  assert_true(
    after_pages
    .to_owned()
    .has_prefix(
      "!insertmacro MUI_LANGUAGE \"SimpChinese\"\n!insertmacro MUI_LANGUAGE \"English\"\n",
    ),
  )
  assert_false(hooked_script.contains("!insertmacro MUI_LANGUAGE \"German\""))
  assert_true(
    hooked_script.contains(
      "!include /CHARSET=UTF8 \"C:\\project\\windows\\hooks-${U+0024}1.nsh\"\n\nFunction .onInit",
    ),
  )
  assert_true(
    hooked_script.contains("!insertmacro PROTON_NSIS_HOOK_PREINSTALL"),
  )
  assert_true(
    hooked_script.contains("!insertmacro PROTON_NSIS_HOOK_POSTINSTALL"),
  )
  assert_true(
    hooked_script.contains("!insertmacro PROTON_NSIS_HOOK_PREUNINSTALL"),
  )
  assert_true(
    hooked_script.contains("!insertmacro PROTON_NSIS_HOOK_POSTUNINSTALL"),
  )
}

///|
test "non-ASCII product names keep the app.exe fallback, omit global taskkill, and reject Uninstall.exe collisions" {
  let spec = PackageSpec(
    "build/app.exe",
    "开放探索",
    "com.example.open-seek",
    "1.0.0",
    [Nsis],
    "C:\\Users\\张三\\dist",
    copyright="© 2026 开放探索",
  )
  assert_true(windows_installer_path(spec).has_suffix("app-setup.exe"))
  let script = windows_installer_script(spec, "C:\\Users\\张三\\stage")
  assert_true(script.contains("Name \"开放探索\""))
  assert_true(
    script.contains(
      "VIAddVersionKey /LANG=${LANG_ENGLISH} \"ProductName\" \"开放探索\"",
    ),
  )
  assert_true(
    script.contains(
      "VIAddVersionKey /LANG=${LANG_SIMPCHINESE} \"LegalCopyright\" \"© 2026 开放探索\"",
    ),
  )
  assert_true(
    script.contains(
      "CreateShortCut \"$SMPROGRAMS\\开放探索.lnk\" \"$INSTDIR\\app.exe\"",
    ),
  )
  assert_true(
    script.contains(
      "CreateShortCut \"$DESKTOP\\开放探索.lnk\" \"$INSTDIR\\app.exe\"",
    ),
  )
  assert_true(script.contains("${OrIf} $0 != \"$R4cef_process.exe\""))
  assert_false(script.contains("taskkill"))
  let colliding = PackageSpec(
    "build/uninstall.exe",
    "Uninstall",
    "com.example.uninstall",
    "1.0.0",
    [Nsis],
    "C:\\Users\\张三\\dist",
  )
  try validate_windows_installer_executable(colliding) catch {
    InvalidConfiguration(detail~) =>
      assert_true(detail.contains("Uninstall.exe"))
    _ => fail("expected an InvalidConfiguration error for Uninstall.exe")
  } noraise {
    _ => fail("expected Uninstall.exe collision to be rejected")
  }
  assert_true(script.contains("${If} $1 S== \"com.example.open-seek\""))
  let dollar_spec = PackageSpec(
    "build/cost-5.exe",
    "Cost $5",
    "com.example.cost-five",
    "1.0.0",
    [Nsis],
    "C:\\Users\\张三\\dist",
  )
  let dollar_script = windows_installer_script(
    dollar_spec, "C:\\Users\\张三\\stage",
  )
  assert_true(dollar_script.contains("${If} $9 == \"Cost $$5\""))
  assert_true(dollar_script.contains("${OrIf} $9 == \"Cost $$$$5\""))
  validate_windows_installer_executable({
    ..spec,
    payloads: [Payload("marker.txt", ".proton-install", location=Resources)],
  })
  try
    validate_windows_installer_executable({
      ..spec,
      payloads: [Payload("marker.txt", ".proton-install", location=Executables)],
    })
  catch {
    InvalidConfiguration(detail~) =>
      assert_true(detail.contains(".proton-install"))
    _ => fail("expected an InvalidConfiguration error for .proton-install")
  } noraise {
    _ => fail("expected root .proton-install payload to be rejected")
  }
}

///|
#cfg(target="native")
async test "makensis compiles generated UTF-8 scripts with non-ASCII metadata and hooks without warnings" {
  let probe = @process.run(
    "makensis",
    ["-VERSION"],
    stdout=Discard,
    stderr=Discard,
  ) catch {
    _ => return
  }
  guard probe.exit_code == 0 else { return }
  let root = @async_fs.tmpdir(prefix="proton-nsis-utf8-")
  defer discard_tree(root)
  let stage = path_join(root, "测试-stage")
  let out = path_join(root, "输出-dist")
  let hook_dir = path_join(root, "hooks-dir")
  let hook = path_join(hook_dir, "hooks-$1.nsh")
  ensure_dir(stage)
  ensure_dir(out)
  ensure_dir(hook_dir)
  write_text(path_join(stage, "app.exe"), "stub")
  write_text(
    hook,
    (
      #|!macro PROTON_NSIS_HOOK_PREINSTALL
      #|  DetailPrint "custom preinstall"
      #|!macroend
      #|!macro PROTON_NSIS_HOOK_POSTINSTALL
      #|  DetailPrint "custom postinstall"
      #|!macroend
      #|!macro PROTON_NSIS_HOOK_PREUNINSTALL
      #|  DetailPrint "custom preuninstall"
      #|!macroend
      #|!macro PROTON_NSIS_HOOK_POSTUNINSTALL
      #|  DetailPrint "custom postuninstall"
      #|!macroend
      #|
    ),
  )
  let spec = PackageSpec(
    path_join(stage, "app.exe"),
    "开放探索",
    "com.example.open-seek",
    "1.0.0",
    [Nsis],
    out,
    copyright="© 2026 开放探索",
    nsis_include=hook,
  )
  if @path.sep == '\\' {
    let strict_out = path_join(out, "strict-setup.exe")
    let strict_script = path_join(out, "strict.nsi")
    write_text(
      strict_script,
      windows_installer_script(spec, stage, output_file=strict_out),
    )
    for mode in [CurrentUser, PerMachine, Both] {
      let mode_script = path_join(out, "strict-\{mode.to_string()}.nsi")
      let mode_out = path_join(out, "strict-\{mode.to_string()}.exe")
      write_text(
        mode_script,
        windows_installer_script(
          { ..spec, nsis_install_mode: mode, },
          stage,
          output_file=mode_out,
        ),
      )
      let check = @process.run(
        "makensis",
        [
          "/WX", "/V2", "/INPUTCHARSET", "UTF8", "/OUTPUTCHARSET", "UTF8", mode_script,
        ],
        stdout=Collect,
        stderr=DuplicateStdout,
      )
      if check.exit_code != 0 {
        fail(
          "makensis /WX (\{mode.to_string()}) failed: " +
          decode_windows_tool_output(check),
        )
      }
    }
    create_windows_installer(spec, stage, false)
    assert_true(path_is_file(windows_installer_path(spec)))
    let cwd = @env.current_dir().unwrap()
    let rel_hook = @path.Path(hook).relative(base=@path.Path(cwd)).to_string()
    let rel_out = path_join(root, "输出-rel-dist")
    let rel_spec = PackageSpec(
      path_join(stage, "app.exe"),
      "开放探索",
      "com.example.open-seek",
      "1.0.0",
      [Nsis],
      rel_out,
      copyright="© 2026 开放探索 $1",
      nsis_include=if rel_hook != "" { rel_hook } else { hook },
    )
    let built_artifacts = build(rel_spec)
    assert_eq(built_artifacts.length(), 1)
    assert_true(path_is_file(built_artifacts[0]))
    return
  }
  let built = path_join(out, "built-setup.exe")
  let raw_script = windows_installer_script(spec, stage, output_file=built).replace(
    old="File /r \"\{windows_installer_quote(stage)}\\*.*\"",
    new="File /r \"\{windows_installer_quote(stage)}/*\"",
  )
  let script_path = path_join(out, "test.nsi")
  write_text(script_path, raw_script)
  let result = @process.run(
    "makensis",
    ["-WX", "-V2", "-INPUTCHARSET", "UTF8", script_path],
    stdout=Collect,
    stderr=DuplicateStdout,
  )
  if result.exit_code != 0 {
    fail("makensis failed: " + decode_windows_tool_output(result))
  }
  let binary = @async_fs.read_binary(built)
  // UTF-16LE encoding of "开放探索": U+5F00 U+653E U+63A2 U+7D22
  assert_true(binary.find(b"\x00\x5f\x3e\x65\xa2\x63\x22\x7d") is Some(_))
}

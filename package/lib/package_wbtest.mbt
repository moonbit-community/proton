///|
test "package formats use stable command names" {
  assert_eq(PackageFormat::parse("app"), App)
  assert_eq(PackageFormat::parse("APPIMAGE"), AppImage)
  assert_eq(PackageFormat::Dmg.to_string(), "dmg")
}

///|
test "package formats use one host capability table" {
  assert_eq(resolve_package_formats_for_host([], Macos), [App, Zip])
  assert_eq(resolve_package_formats_for_host([], Windows), [App, Zip])
  assert_eq(resolve_package_formats_for_host([], Linux), [AppImage])
  try ignore(resolve_package_formats_for_host([App, App], Macos)) catch {
    DuplicateFormat(format~) => assert_eq(format, "app")
    _ => abort("expected a duplicate format error")
  } noraise {
    _ => abort("expected duplicate formats to be rejected")
  }
}

///|
test "package identifiers require reverse-DNS form" {
  assert_eq(validate_identifier("com.example.app"), "com.example.app")
  let mut rejected = false
  try validate_identifier("app") catch {
    InvalidIdentifier(..) => rejected = true
    _ => ()
  } noraise {
    _ => ()
  }
  assert_true(rejected)
}

///|
test "package metadata rejects path-unsafe values" {
  for product_name in ["Demo/App", "Demo\\App", "Demo:App", "Demo\nApp"] {
    try validate_product_name(product_name) catch {
      InvalidProductName(..) => ()
      _ => abort("expected an invalid product name")
    } noraise {
      _ => abort("expected an invalid product name")
    }
  }
  try validate_identifier("com.example.bad_value") catch {
    InvalidIdentifier(identifier="com.example.bad_value", ..) => ()
    _ => abort("expected an invalid identifier")
  } noraise {
    _ => abort("expected an invalid identifier")
  }
}

///|
test "package URL schemes are normalized before entering native metadata" {
  assert_eq(validate_url_schemes([" Demo+App "]), ["demo+app"])
  for schemes in [["1bad"], ["bad/scheme"], ["demo", "DEMO"]] {
    try ignore(validate_url_schemes(schemes)) catch {
      InvalidUrlScheme(..) => ()
      _ => abort("expected an invalid URL scheme")
    } noraise {
      _ => abort("expected an invalid URL scheme")
    }
  }
}

///|
test "package versions cannot escape package paths" {
  for version in ["1.2", "v1", "2026.08", "1.2.3-beta.1+build.5"] {
    assert_eq(validate_package_version(version), version)
  }
  for
    version in [
      "", "1.2.3/../../outside", "1.2.3\\outside", "1.2.3\nExec=outside",
    ] {
    let mut rejected = false
    try validate_package_version(version) catch {
      InvalidVersion(..) => rejected = true
      _ => ()
    } noraise {
      _ => ()
    }
    assert_true(rejected)
  }
}

///|
test "payload destinations cannot escape their package area" {
  validate_relative_destination("assets/icon.png")
  let mut rejected = false
  try validate_relative_destination("../secret") catch {
    InvalidPayload(..) => rejected = true
    _ => ()
  } noraise {
    _ => ()
  }
  assert_true(rejected)
}

///|
test "executable names are stable and filesystem safe" {
  assert_eq(executable_name("My Proton App!"), "my-proton-app")
  assert_eq(executable_name("  ---  "), "app")
  assert_eq(executable_name("开放探索"), "app")
  assert_eq(executable_name("开放_探索"), "_")
}

///|
test "macOS plist customization is escaped" {
  let spec = PackageSpec(
    "/tmp/demo",
    "Demo & {{EXECUTABLE}} {{CUSTOM_PROPERTIES}}",
    "dev.proton.demo",
    "1.2.3",
    [App],
    "/tmp/dist",
    url_schemes=["devtoys"],
    document_types=[DocumentType("Text", ["txt"], role="Editor")],
  )
  let plist = macos_info_plist(
    spec,
    PackageCustomization(macos_plist_strings=[
      MacosPlistString("Build&Revision", "42<"),
    ]),
    "demo-app",
    "1.2.3",
    "42",
  )
  assert_true(
    plist.contains(
      "<string>Demo &amp; {{EXECUTABLE}} {{CUSTOM_PROPERTIES}}</string>",
    ),
  )
  assert_true(
    plist.contains("<key>Build&amp;Revision</key><string>42&lt;</string>"),
  )
  assert_true(plist.contains("CFBundleURLTypes"))
  assert_true(plist.contains("CFBundleDocumentTypes"))
}

///|
#cfg(target="wasm")
test "Windows icon embedding reports the native-only operation" {
  let spec = PackageSpec(
    "demo.exe",
    "Demo",
    "dev.proton.demo",
    "1.0.0",
    [App],
    "dist",
    icons=["demo.ico"],
  )
  try stage_windows_icon(spec, "staging/demo.exe") catch {
    ToolFailure(stage~, detail~) => {
      assert_eq(stage, "embed Windows application icon")
      assert_true(detail.contains("native proton_package backend"))
    }
    _ => abort("expected a Windows icon backend error")
  } noraise {
    _ => abort("expected Windows icon embedding to fail on wasm")
  }
}

///|
fn package_test_spec(
  formats : Array[PackageFormat],
  url_schemes~ : Array[String] = ["devtoys"],
  nsis_install_mode~ : NsisInstallMode = CurrentUser,
) -> PackageSpec {
  PackageSpec(
    "/tmp/demo",
    "Demo App",
    "dev.proton.demo",
    "1.2.3",
    formats,
    "/tmp/dist",
    url_schemes~,
    nsis_install_mode~,
  )
}

///|
test "macOS signing uses hardened runtime and stable identifiers" {
  let args = macos_codesign_args(
    "Developer ID Application: Example",
    "cef_process",
    runtime_options=true,
    entitlements=Some("proton.entitlements"),
    identifier=Some("cef_process"),
  )
  assert_true(args.contains("--timestamp"))
  assert_true(args.contains("--options"))
  assert_true(args.contains("runtime"))
  assert_true(args.contains("--entitlements"))
  assert_true(args.contains("-i"))
  assert_eq(args[args.length() - 1], "cef_process")
  @debug.assert_eq(macos_codesign_verify_args("Demo.app", deep=true), [
    "--verify", "--deep", "--strict", "--verbose=2", "Demo.app",
  ])
}

///|
test "default macOS entitlements distinguish ad-hoc signing" {
  let release = default_macos_entitlements(allow_untrusted_libraries=false)
  assert_true(release.contains("com.apple.security.cs.allow-jit"))
  assert_false(release.contains("disable-library-validation"))
  let adhoc = default_macos_entitlements(allow_untrusted_libraries=true)
  assert_true(adhoc.contains("disable-library-validation"))
}

///|
test "NSIS versions and quoting follow installer syntax" {
  assert_eq(windows_installer_version_quad("1.0.0"), "1.0.0.0")
  assert_eq(windows_installer_version_quad("1.2.3-beta.4"), "1.2.3.0")
  assert_eq(
    windows_installer_quote("C:\\Program Files\\Demo"),
    "C:\\Program Files\\Demo",
  )
  assert_eq(windows_installer_quote("Cost $5"), "Cost $$5")
  assert_eq(windows_installer_quote("say \"hi\""), "say $\\\"hi$\\\"")
  assert_eq(
    windows_installer_compile_quote("C:\\hooks\\hooks-$1-${FOO}.nsh"),
    "C:\\hooks\\hooks-${U+0024}1-${U+0024}{FOO}.nsh",
  )
}

///|
test "NSIS language validation matches project configuration rules and resolves relative include paths" {
  assert_eq(validate_nsis_languages(["English", "SimpChinese"]), [
    "English", "SimpChinese",
  ])
  for invalid_lang in ["", " English ", "English\n", "english", "zh-CN"] {
    try ignore(validate_nsis_languages([invalid_lang])) catch {
      UnsupportedNsisLanguage(value~) => assert_eq(value, invalid_lang)
      _ => abort("expected UnsupportedNsisLanguage")
    } noraise {
      _ => abort("expected invalid NSIS language to be rejected")
    }
  }
  try ignore(validate_nsis_languages(["English", "English"])) catch {
    DuplicateNsisLanguage(value="English") => ()
    _ => abort("expected DuplicateNsisLanguage")
  } noraise {
    _ => abort("expected duplicate NSIS language to be rejected")
  }
  let validated = validate_spec({
    ..package_test_spec([Nsis]),
    nsis_include: Some("windows/hooks-$1.nsh"),
  })
  let resolved_include = validated.nsis_include.unwrap()
  if @env.current_dir() is Some(_) {
    assert_true(host_path(resolved_include).is_absolute())
  }
  assert_true(resolved_include.has_suffix("hooks-$1.nsh"))
}

///|
test "NSIS script carries package identity and update behavior" {
  let spec = package_test_spec([App, Nsis], url_schemes=["devtoys", "demo-app"])
  let script = windows_installer_script(spec, "C:\\stage\\Demo App")
  assert_true(script.contains("Name \"Demo App\""))
  assert_true(script.contains("VIProductVersion \"1.2.3.0\""))
  assert_true(script.contains("/PROTON-UPDATE="))
  assert_true(script.contains("WaitForSingleObject"))
  assert_true(script.contains("GetProcessTimes"))
  assert_false(script.contains("taskkill /F /T /PID"))
  assert_true(
    script.contains("Rename \"$INSTDIR\" \"$INSTDIR.proton-previous\""),
  )
  assert_true(script.contains("Rename \"$INSTDIR.proton-next\" \"$INSTDIR\""))
  assert_true(script.contains("File /r \"C:\\stage\\Demo App\\*.*\""))
  assert_true(script.contains("Exec '\"$INSTDIR\\demo-app.exe\"'"))
  let empty_script = windows_installer_script(
    package_test_spec([App, Nsis], url_schemes=[]),
    "C:\\stage\\Demo App",
  )
  assert_true(
    empty_script.contains(
      "DeleteRegKey SHCTX \"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\dev.proton.demo\"\n!ifmacrodef PROTON_NSIS_HOOK_POSTUNINSTALL\n  !insertmacro PROTON_NSIS_HOOK_POSTUNINSTALL\n!endif\nSectionEnd",
    ),
  )
  assert_true(
    script.contains(
      "Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\dev.proton.demo",
    ),
  )
  assert_true(windows_installer_path(spec).has_suffix("demo-app-setup.exe"))
}

///|
test "NSIS staging transaction leaves the working directory before moving or removing it" {
  let script = windows_installer_script(
    package_test_spec([App, Nsis]),
    "C:\\stage\\Demo App",
  )
  let (_, install) = script.split_once("Section \"Install\"\n").unwrap()
  let (transaction, _) = install
    .to_owned()
    .split_once("  WriteRegStr SHCTX")
    .unwrap()
  inspect(
    transaction.to_owned(),
    content=(
      #|!ifmacrodef PROTON_NSIS_HOOK_PREINSTALL
      #|  !insertmacro PROTON_NSIS_HOOK_PREINSTALL
      #|!endif
      #|  Call ProtonValidateInstallDir
      #|  ${If} $ProtonDirStatus == 1
      #|    MessageBox MB_OK|MB_ICONSTOP "$(ProtonUnsafeInstallDir)" /SD IDOK
      #|    SetErrorLevel 2
      #|    Abort "$(ProtonUnsafeInstallDir)"
      #|  ${ElseIf} $ProtonDirStatus != 0
      #|    MessageBox MB_OK|MB_ICONSTOP "$(ProtonForeignInstallDir)" /SD IDOK
      #|    SetErrorLevel 2
      #|    Abort "$(ProtonForeignInstallDir)"
      #|  ${EndIf}
      #|  ${If} $ProtonUpdate != "1"
      #|    Call ProtonStopInstalledProcesses
      #|  ${EndIf}
      #|  ; Expand the complete release beside the installed tree before moving
      #|  ; either one. A failed extraction therefore leaves the old app intact.
      #|  StrCpy $ProtonPreservedPrevious ""
      #|  RMDir /r "$INSTDIR.proton-next"
      #|  SetOutPath "$INSTDIR.proton-next"
      #|  ClearErrors
      #|  FileOpen $0 "$INSTDIR.proton-next\.proton-install.tmp" w
      #|  IfErrors install_failed
      #|  FileWrite $0 "dev.proton.demo"
      #|  FileClose $0
      #|  IfErrors install_failed
      #|  StrCpy $R0 "$INSTDIR.proton-next\.proton-install.tmp"
      #|  StrCpy $R1 "$INSTDIR.proton-next\.proton-install"
      #|  System::Call 'kernel32::MoveFileExW(w R0, w R1, i 9) i .r0'
      #|  ${If} $0 == 0
      #|    Goto install_failed
      #|  ${EndIf}
      #|  ClearErrors
      #|  File /r "C:\stage\Demo App\*.*"
      #|  IfErrors install_failed
      #|  ClearErrors
      #|  WriteUninstaller "$INSTDIR.proton-next\Uninstall.exe"
      #|  IfErrors install_failed
      #|  ; SetOutPath also changes the working directory, which Windows locks.
      #|  SetOutPath "$TEMP"
      #|
      #|  ${If} $ProtonTargetOwned == 1
      #|    ; Automatic updates wait for orderly shutdown. The creation time avoids
      #|    ; waiting on a reused PID. Older Proton releases supplied only the PID.
      #|    ${If} $ProtonUpdate == "1"
      #|      System::Call 'kernel32::OpenProcess(i 0x101000, i 0, i $ProtonUpdatePid) p .r0 ?e'
      #|      Pop $1
      #|      ${If} $0 == 0
      #|        ${If} $1 != 87
      #|          Abort "Could not wait for the application to exit (error $1)."
      #|        ${EndIf}
      #|      ${Else}
      #|        ${If} $ProtonUpdateCreated != ""
      #|          System::Call 'kernel32::GetProcessTimes(p r0, *l .r2, *l .r3, *l .r4, *l .r5) i .r1'
      #|          ${If} $1 == 0
      #|            System::Call 'kernel32::CloseHandle(p r0)'
      #|            Abort "Could not identify the application process."
      #|          ${EndIf}
      #|        ${Else}
      #|          StrCpy $2 $ProtonUpdateCreated
      #|        ${EndIf}
      #|        ${If} $2 == $ProtonUpdateCreated
      #|          System::Call 'kernel32::WaitForSingleObject(p r0, i -1) i .r1'
      #|        ${Else}
      #|          ; The original process has exited and its PID was reused.
      #|          StrCpy $1 0
      #|        ${EndIf}
      #|        System::Call 'kernel32::CloseHandle(p r0)'
      #|        ${If} $1 != 0
      #|          Abort "Could not wait for the application to exit."
      #|        ${EndIf}
      #|      ${EndIf}
      #|    ${Else}
      #|      Call ProtonStopInstalledProcesses
      #|    ${EndIf}
      #|    ; Write and close the marker in a sibling temporary file on the same
      #|    ; volume, then atomically rename it into the verified legacy tree so an
      #|    ; interrupted write never leaves a partial marker in `$INSTDIR`.
      #|    !insertmacro ProtonInspectMarker "$INSTDIR" $6
      #|    ${If} $6 == 0
      #|      Delete "$INSTDIR.proton-next.marker"
      #|      ClearErrors
      #|      FileOpen $0 "$INSTDIR.proton-next.marker" w
      #|      IfErrors install_failed
      #|      FileWrite $0 "dev.proton.demo"
      #|      FileClose $0
      #|      IfErrors install_failed
      #|      StrCpy $R0 "$INSTDIR.proton-next.marker"
      #|      StrCpy $R1 "$INSTDIR\.proton-install"
      #|      System::Call 'kernel32::MoveFileExW(w R0, w R1, i 9) i .r0'
      #|      ${If} $0 == 0
      #|        Goto install_failed
      #|      ${EndIf}
      #|    ${ElseIf} $6 != 1
      #|      Goto install_failed
      #|    ${EndIf}
      #|  ${EndIf}
      #|
      #|  ; Reaching a later update proves the current tree started successfully,
      #|  ; so a verified predecessor is no longer needed as the recovery copy.
      #|  ; An unrecognized `.proton-previous` beside a verified installation is
      #|  ; moved aside instead of deleted so pre-marker renames survive intact.
      #|  ${If} $ProtonPreviousAction == 1
      #|    RMDir /r "$INSTDIR.proton-previous"
      #|  ${ElseIf} $ProtonPreviousAction == 2
      #|    StrCpy $R0 "$INSTDIR.proton-previous.preserved"
      #|    System::Call 'kernel32::GetFileAttributesW(w R0) i .r0 ?e'
      #|    Pop $1
      #|    ${If} $0 != -1
      #|    ${OrIf} $1 != 2
      #|      StrCpy $2 1
      #|      ${While} $2 <= 1000
      #|        StrCpy $R0 "$INSTDIR.proton-previous.preserved-$2"
      #|        System::Call 'kernel32::GetFileAttributesW(w R0) i .r0 ?e'
      #|        Pop $1
      #|        ${If} $0 == -1
      #|        ${AndIf} $1 == 2
      #|          ${Break}
      #|        ${EndIf}
      #|        IntOp $2 $2 + 1
      #|      ${EndWhile}
      #|      ${If} $2 > 1000
      #|        Goto install_failed
      #|      ${EndIf}
      #|    ${EndIf}
      #|    ClearErrors
      #|    Rename "$INSTDIR.proton-previous" $R0
      #|    IfErrors install_failed
      #|    StrCpy $ProtonPreservedPrevious $R0
      #|  ${EndIf}
      #|
      #|  ${If} $ProtonTargetOwned == 1
      #|    ClearErrors
      #|    Rename "$INSTDIR" "$INSTDIR.proton-previous"
      #|    IfErrors restore_preserved_previous
      #|  ${Else}
      #|    RMDir "$INSTDIR"
      #|    ClearErrors
      #|  ${EndIf}
      #|  ClearErrors
      #|  Rename "$INSTDIR.proton-next" "$INSTDIR"
      #|  IfErrors 0 install_complete
      #|  ${If} $ProtonTargetOwned == 1
      #|    Rename "$INSTDIR.proton-previous" "$INSTDIR"
      #|  ${EndIf}
      #|  ${If} $ProtonPreservedPrevious != ""
      #|    Rename $ProtonPreservedPrevious "$INSTDIR.proton-previous"
      #|  ${EndIf}
      #|  SetOutPath "$TEMP"
      #|  Delete "$INSTDIR.proton-next.marker"
      #|  RMDir /r "$INSTDIR.proton-next"
      #|  Abort "The new installation could not be moved into place."
      #|restore_preserved_previous:
      #|  ${If} $ProtonPreservedPrevious != ""
      #|    Rename $ProtonPreservedPrevious "$INSTDIR.proton-previous"
      #|  ${EndIf}
      #|install_failed:
      #|  SetOutPath "$TEMP"
      #|  Delete "$INSTDIR.proton-next.marker"
      #|  RMDir /r "$INSTDIR.proton-next"
      #|  Abort "The update could not be installed."
      #|install_complete:
      #|  SetOutPath "$INSTDIR"
      #|
      #|
    ),
  )
}

///|
test "NSIS URL scheme scripts share an owned command" {
  let spec = package_test_spec([App, Nsis], url_schemes=["devtoys"])
  inspect(
    windows_protocol_install_script(spec, "demo-app.exe"),
    content=(
      #|  WriteRegStr SHCTX "Software\Classes\devtoys" "" "URL:devtoys"
      #|  WriteRegStr SHCTX "Software\Classes\devtoys" "URL Protocol" ""
      #|  WriteRegStr SHCTX "Software\Classes\devtoys\shell\open\command" "" "$\"$INSTDIR\demo-app.exe$\" $\"%1$\""
      #|
    ),
  )
  inspect(
    windows_protocol_uninstall_script(spec, "demo-app.exe"),
    content=(
      #|  ReadRegStr $0 SHCTX "Software\Classes\devtoys\shell\open\command" ""
      #|  ${If} $0 == "$\"$INSTDIR\demo-app.exe$\" $\"%1$\""
      #|    DeleteRegKey SHCTX "Software\Classes\devtoys"
      #|  ${EndIf}
      #|
    ),
  )
}

///|
test "AppImage metadata points at the staged executable" {
  let spec = package_test_spec([AppImage])
  let entry = linux_desktop_entry(spec, "demo-app")
  inspect(
    entry,
    content=(
      $|[Desktop Entry]
      $|Type=Application
      $|Terminal=false
      $|Categories=Utility;
      $|Name=Demo App
      $|Exec=demo-app %U
      $|Icon=demo-app
      $|X-AppImage-Version=1.2.3
      $|MimeType=x-scheme-handler/devtoys;
      $|
    ),
  )
  assert_eq(linux_desktop_name(spec), "dev.proton.demo.desktop")
  let apprun = linux_apprun("demo-app", linux_desktop_name(spec))
  assert_true(apprun.contains("HERE=\"$APPDIR\""))
  assert_true(apprun.contains("CHROME_DESKTOP=\"dev.proton.demo.desktop\""))
  inspect(
    apprun,
    content=(
      $|#!/bin/sh
      $|HERE="$APPDIR"
      $|export CHROME_DESKTOP="dev.proton.demo.desktop"
      $|exec "$HERE/usr/bin/demo-app" "$@"
      $|
    ),
  )
}

///|
async test "already embedded Windows icons do not require an icon writer" {
  let spec = PackageSpec(
    "demo.exe",
    "Demo",
    "dev.proton.demo",
    "1.0.0",
    [App],
    "dist",
    icons=["/missing/app.ico"],
  )
  assert_false(PackageCustomization().windows_icon_embedded)
  stage_windows_icon(spec, "/missing/demo.exe", embedded=true)
  assert_eq(spec.icons, ["/missing/app.ico"])
}

///|
// A valid 1x1 transparent PNG for packaging prerequisites.
let package_test_png : Bytes = b"\x89\x50\x4e\x47\x0d\x0a\x1a\x0a\x00\x00\x00\x0d\x49\x48\x44\x52\x00\x00\x00\x01\x00\x00\x00\x01\x08\x06\x00\x00\x00\x1f\x15\xc4\x89\x00\x00\x00\x0b\x49\x44\x41\x54\x78\x9c\x63\x60\x00\x02\x00\x00\x05\x00\x01\x7a\x5e\xab\x3f\x00\x00\x00\x00\x49\x45\x4e\x44\xae\x42\x60\x82"

///|
async test "competing package builds serialize preparation and release the lock after failure" {
  let root = @async_fs.tmpdir(prefix="proton-package-lock-")
  defer discard_tree(root)
  let executable = path_join(root, "fixture")
  @async_fs.write_text(executable, "fixture", create_mode=CreateOrTruncate)
  let icon = path_join(root, "icon.png")
  @async_fs.write_binary(icon, package_test_png)
  let formats = match current_package_host() {
    Linux => [AppImage]
    _ => [App]
  }
  let spec = PackageSpec(
    executable,
    "Lock Test",
    "com.example.lock",
    "1.0.0",
    formats,
    path_join(root, "out"),
    icons=[icon],
  )
  @async.with_task_group(group => {
    let entered = Ref(false)
    let release = Ref(false)
    let second_entered = Ref(false)
    let first = group.spawn(() => {
      try
        build_with(spec, PackageCustomization(), layout => {
          entered.val = true
          while !release.val {
            @async.sleep(5)
          }
          assert_true(path_is_file(layout.executable))
          raise PackagePreparationTestError
        })
      catch {
        PackagePreparationTestError => ()
        error => raise error
      } noraise {
        _ => fail("expected preparation failure")
      }
    })
    while !entered.val {
      @async.sleep(5)
    }
    let second = group.spawn(() => {
      try
        build_with(spec, PackageCustomization(), layout => {
          second_entered.val = true
          assert_true(path_is_file(layout.executable))
          raise PackagePreparationTestError
        })
      catch {
        PackagePreparationTestError => ()
        error => raise error
      } noraise {
        _ => fail("expected preparation failure")
      }
    })
    @async.sleep(50)
    assert_false(second_entered.val)
    release.val = true
    first.wait()
    second.wait()
    assert_true(second_entered.val)
  })
}

///|
async test "macOS packaging preserves declared minimum and leaves resources opaque" {
  guard current_package_host() is Macos else { return }
  let root = @async_fs.tmpdir(prefix="proton-package-minimum-")
  defer discard_tree(root)
  let source = path_join(root, "main.c")
  @async_fs.write_text(source, "int main(void) { return 0; }")
  let executable = path_join(root, "main")
  assert_eq(@process.run("cc", [source, "-o", executable]).exit_code, 0)
  // A Java class header shares the fat Mach-O magic. Resources are copied,
  // regardless of their filename or contents, without binary inspection.
  let resource = path_join(root, "resource.bin")
  let contents : Bytes = b"\xca\xfe\xba\xbe\x00\x00\x00\x45\x00\x01"
  @async_fs.write_binary(resource, contents)
  let spec = PackageSpec(
    executable,
    "Minimum Test",
    "com.example.minimum",
    "1.0.0",
    [App],
    path_join(root, "out"),
    payloads=[
      Payload(resource, "Example.class"),
      Payload(resource, "opaque.bin"),
    ],
  )
  for requested in [None, Some("12.0"), Some("15.1.2")] {
    let artifacts = build({ ..spec, macos_minimum_system_version: requested, })
    let plist = @async_fs.read_text(
      path_join(artifacts[0], "Contents/Info.plist"),
    )
    match requested {
      None => assert_false(plist.contains("LSMinimumSystemVersion"))
      Some(value) =>
        assert_true(
          plist.contains(
            "<key>LSMinimumSystemVersion</key><string>" + value + "</string>",
          ),
        )
    }
    for name in ["Example.class", "opaque.bin"] {
      assert_eq(
        @async_fs.read_binary(
          path_join(artifacts[0], "Contents/Resources/" + name),
        ),
        contents,
      )
    }
  }
}

///|
async test "AppImage staging keeps a single-file executable payload executable" {
  guard current_package_host() is Linux else { return }
  let root = @async_fs.tmpdir(prefix="proton-package-mode-")
  defer discard_tree(root)
  let executable = path_join(root, "fixture")
  @async_fs.write_text(executable, "fixture", create_mode=CreateOrTruncate)
  // Stands in for the CEF subprocess executable, which Proton stages as its own payload.
  let helper = path_join(root, "helper")
  @async_fs.write_text(helper, "#!/bin/sh\n", create_mode=CreateOrTruncate)
  @async_fs.chmod(helper, 0o755)
  let icon = path_join(root, "icon.png")
  @async_fs.write_binary(icon, package_test_png)
  let spec = PackageSpec(
    executable,
    "Mode Test",
    "com.example.mode",
    "1.0.0",
    [AppImage],
    path_join(root, "out"),
    icons=[icon],
    payloads=[Payload(helper, "helper", location=Executables)],
  )
  let prepared = Ref(false)
  ignore(
    build_with(spec, PackageCustomization(), layout => {
      prepared.val = true
      let staged = path_join(layout.executables, "helper")
      assert_eq(@process.run("test", ["-x", staged]).exit_code, 0)
      raise PackagePreparationTestError
    }),
  ) catch {
    PackagePreparationTestError => ()
    error => raise error
  }
  assert_true(prepared.val)
}

///|
priv suberror PackagePreparationTestError

///|
async test "cancelled package builds release the output lock" {
  @async.with_timeout(5000, () => {
    let root = @async_fs.tmpdir(prefix="proton-package-cancel-")
    defer discard_tree(root)
    let executable = path_join(root, "fixture")
    @async_fs.write_text(executable, "fixture", create_mode=CreateOrTruncate)
    let icon = path_join(root, "icon.png")
    @async_fs.write_binary(icon, package_test_png)
    let formats = match current_package_host() {
      Linux => [AppImage]
      _ => [App]
    }
    let spec = PackageSpec(
      executable,
      "Cancel Test",
      "com.example.cancel",
      "1.0.0",
      formats,
      path_join(root, "out"),
      icons=[icon],
    )
    @async.with_task_group(group => {
      let entered = Ref(false)
      let owner = group.spawn(allow_failure=true, () => {
        build_with(spec, PackageCustomization(), _ => {
          entered.val = true
          @async.sleep(10000)
        })
      })
      while !entered.val {
        if owner.try_wait() is Some(_) {
          fail("packaging completed before preparation")
        }
        @async.sleep(5)
      }
      owner.cancel()
      ignore(owner.wait()) catch {
        @async.WaitedTaskAlreadyCancelled => ()
        error => raise error
      }
      let prepared = Ref(false)
      ignore(
        build_with(spec, PackageCustomization(), _ => {
          prepared.val = true
          raise PackagePreparationTestError
        }),
      ) catch {
        PackagePreparationTestError => ()
        error => raise error
      }
      assert_true(prepared.val)
    })
  })
}

///|
test "macOS minimum rejects malformed versions" {
  for value in ["", "14", "14..0", "14.0.0.1", "-1.0", "+14.0", "14.x", "0.0"] {
    try
      ignore(
        validate_spec({
          ..package_test_spec([App]),
          macos_minimum_system_version: Some(value),
        }),
      )
    catch {
      InvalidPayload(..) => ()
      error => raise error
    } noraise {
      _ => fail("expected invalid version: " + value)
    }
  }
}

///|
async test "file copies accept leading-dash source and destination paths" {
  guard current_package_host() != Windows else { return }
  let seed = @async_fs.tmpdir(prefix="proton-package-copy-file-")
  defer discard_tree(seed)
  let root = "-" + @path.Path(seed).basename().to_owned()
  @async_fs.mkdir(root)
  defer discard_tree(root)
  let source = path_join(root, "-v")
  @async_fs.write_text(source, "executable payload")
  @async_fs.chmod(source, 0o755)
  let roots = [
    root,
    "./" + root,
    resolve_path(@env.current_dir().unwrap(), root),
  ]
  for source_index, source_root in roots {
    for destination_index, destination_root in roots {
      let destination = path_join(
        destination_root,
        "file-" + source_index.to_string() + "-" + destination_index.to_string(),
      )
      copy_file(path_join(source_root, "-v"), destination)
      assert_eq(@async_fs.read_text(destination), "executable payload")
      assert_eq(@process.run("test", ["-x", destination]).exit_code, 0)
    }
  }
}

///|
async test "directory copies accept leading-dash source and destination paths" {
  guard current_package_host() != Windows else { return }
  let seed = @async_fs.tmpdir(prefix="proton-package-copy-tree-")
  defer discard_tree(seed)
  let root = "-" + @path.Path(seed).basename().to_owned()
  @async_fs.mkdir(root)
  defer discard_tree(root)
  let source = path_join(root, "-directory")
  ensure_dir(path_join(source, "nested"))
  @async_fs.write_text(path_join(source, "nested/payload"), "directory payload")
  let roots = [
    root,
    "./" + root,
    resolve_path(@env.current_dir().unwrap(), root),
  ]
  for source_index, source_root in roots {
    for destination_index, destination_root in roots {
      let destination = path_join(
        destination_root,
        "tree-" + source_index.to_string() + "-" + destination_index.to_string(),
      )
      copy_tree(path_join(source_root, "-directory"), destination)
      assert_eq(
        @async_fs.read_text(path_join(destination, "nested/payload")),
        "directory payload",
      )
    }
  }
}

///|
async test "Windows packaging stages in short temp dir and leaves deep output directory clean" {
  guard current_package_host() is Windows else { return }
  let root = @async_fs.tmpdir(prefix="proton-win-deep-")
  defer discard_tree(root)
  let executable = path_join(root, "fixture.exe")
  @async_fs.write_text(executable, "fixture", create_mode=CreateOrTruncate)
  let payload_dir = path_join(root, "payload")
  ensure_dir(path_join(payload_dir, "deeply/nested/assets"))
  ensure_dir(path_join(payload_dir, "empty-visible"))
  ensure_dir(path_join(payload_dir, "hidden-dir"))
  @async_fs.write_text(
    path_join(payload_dir, "deeply/nested/assets/bundle.txt"),
    "hello",
    create_mode=CreateOrTruncate,
  )
  @async_fs.write_text(
    path_join(payload_dir, "hidden-file.txt"),
    "secret",
    create_mode=CreateOrTruncate,
  )
  @async_fs.write_text(
    path_join(payload_dir, "hidden-dir/inside.txt"),
    "secret-dir",
    create_mode=CreateOrTruncate,
  )
  let hide_out = @process.run(
    "powershell",
    [
      "-NoProfile", "-NonInteractive", "-Command", "(Get-Item -LiteralPath $env:HIDE_FILE).Attributes += [System.IO.FileAttributes]::Hidden; (Get-Item -LiteralPath $env:HIDE_DIR).Attributes += [System.IO.FileAttributes]::Hidden",
    ],
    extra_env={
      "HIDE_FILE": path_join(payload_dir, "hidden-file.txt"),
      "HIDE_DIR": path_join(payload_dir, "hidden-dir"),
    },
    no_console_window=true,
    stdout=Discard,
    stderr=Discard,
  )
  assert_eq(hide_out.exit_code, 0)
  let deep_output = path_join(
    root, "workspace-checkout-segment-one/workspace-checkout-segment-two/desktop/package/distribution-artifacts",
  )
  let spec = PackageSpec(
    executable,
    "Deep Path App",
    "dev.proton.deep-path",
    "1.2.3",
    [App, Zip],
    deep_output,
    payloads=[Payload(payload_dir, "bundled", location=Resources)],
  )
  let artifacts = build(spec)
  assert_eq(artifacts.length(), 2)
  assert_true(path_is_dir(path_join(deep_output, "deep-path-app")))
  assert_true(
    path_is_file(
      path_join(
        deep_output, "deep-path-app/Resources/bundled/deeply/nested/assets/bundle.txt",
      ),
    ),
  )
  assert_true(path_is_file(path_join(deep_output, "deep-path-app.zip")))
  assert_false(path_exists(path_join(deep_output, ".deep-path-app.staging")))
  assert_false(
    path_exists(path_join(deep_output, "deep-path-app.zip.staging.zip")),
  )
  let zip_check = @process.run(
    "powershell",
    [
      "-NoProfile", "-NonInteractive", "-Command", "Add-Type -AssemblyName System.IO.Compression.FileSystem; $z = [System.IO.Compression.ZipFile]::OpenRead($env:TEST_ZIP); try { $z.Entries | ForEach-Object { $_.FullName } } finally { $z.Dispose() }",
    ],
    extra_env={ "TEST_ZIP": path_join(deep_output, "deep-path-app.zip") },
    no_console_window=true,
    stdout=Collect,
    stderr=DuplicateStdout,
  )
  assert_eq(zip_check.exit_code, 0)
  let zip_entries = decode_windows_tool_output(zip_check)
  assert_true(zip_entries.contains("deep-path-app/deep-path-app.exe"))
  assert_true(
    zip_entries.contains(
      "deep-path-app/Resources/bundled/deeply/nested/assets/bundle.txt",
    ),
  )
  assert_true(
    zip_entries.contains("deep-path-app/Resources/bundled/empty-visible/"),
  )
  assert_false(zip_entries.contains("hidden-file.txt"))
  assert_false(zip_entries.contains("hidden-dir"))
  assert_false(zip_entries.contains("inside.txt"))
  assert_false(zip_entries.contains("a/deep-path-app.exe"))
  assert_false(zip_entries.contains("a\\deep-path-app.exe"))
  // Reserving `.proton-install` at the staged root rejects both payloads and prepare hooks.
  let marker_payload_file = path_join(root, "custom-marker.txt")
  @async_fs.write_text(
    marker_payload_file,
    "spoof",
    create_mode=CreateOrTruncate,
  )
  let reserved_payload_spec = PackageSpec(
    executable,
    "Deep Path App",
    "dev.proton.deep-path",
    "1.2.3",
    [Nsis],
    deep_output,
    payloads=[
      Payload(marker_payload_file, ".PROTON-INSTALL", location=Libraries),
    ],
  )
  try ignore(build(reserved_payload_spec)) catch {
    WindowsPackagingError::InvalidConfiguration(detail~) =>
      assert_true(detail.contains(".proton-install"))
    error => raise error
  } noraise {
    _ => fail("expected root .proton-install payload to be rejected")
  }
  let nsis_only_spec = PackageSpec(
    executable,
    "Deep Path App",
    "dev.proton.deep-path",
    "1.2.3",
    [Nsis],
    deep_output,
  )
  try
    ignore(
      build_with(nsis_only_spec, PackageCustomization(), layout => {
        @async_fs.write_text(
          path_join(layout.root, ".proton-install"),
          "spoof",
          create_mode=CreateOrTruncate,
        )
      }),
    )
  catch {
    WindowsPackagingError::InvalidConfiguration(detail~) =>
      assert_true(detail.contains(".proton-install"))
    error => raise error
  } noraise {
    _ => fail("expected prepare-written .proton-install to be rejected")
  }
  // Verify multi-chunk (>192 KiB) streaming file copy preserves contents.
  let large_source = path_join(root, "large.bin")
  let large_dest = path_join(root, "large-copy.bin")
  let total_bytes = 200000
  let large_buf = FixedArray::make(total_bytes, b'\x00')
  for i = 0; i < total_bytes; i = i + 1 {
    large_buf[i] = ((i * 31 + 17) & 0xff).to_byte()
  }
  let expected_bytes = Bytes::from_array(large_buf[:])
  @async_fs.write_binary(
    large_source,
    expected_bytes,
    create_mode=CreateOrTruncate,
  )
  copy_file(large_source, large_dest)
  assert_eq(@async_fs.read_binary(large_dest), expected_bytes)
  let missing_hook_spec = PackageSpec(
    executable,
    "Deep Path App",
    "dev.proton.deep-path",
    "1.2.3",
    [Nsis],
    deep_output,
    nsis_include=path_join(root, "missing-hooks.nsh"),
  )
  try ignore(build(missing_hook_spec)) catch {
    PackagePlanError::MissingInput(path~) =>
      assert_true(path.has_suffix("missing-hooks.nsh"))
    error => raise error
  } noraise {
    _ => fail("expected missing NSIS include file to fail")
  }
}

///|
test "Windows signing config supports certificate or custom command and rejects ambiguity" {
  match
    windows_signing_config_from(
      Some("  azure-sign-wrapper --endpoint https://example.test  "),
      None,
      None,
      None,
    ) {
    Command(cmd) =>
      assert_eq(cmd, "azure-sign-wrapper --endpoint https://example.test")
    Certificate(..) => abort("expected command signing mode")
  }
  match
    windows_signing_config_from(
      None,
      Some("C:\\certs\\app.pfx"),
      Some("secret"),
      Some("none"),
    ) {
    Certificate(certificate~, password~, timestamp~) => {
      assert_eq(certificate, "C:\\certs\\app.pfx")
      assert_eq(password, "secret")
      assert_eq(timestamp, None)
    }
    Command(_) => abort("expected certificate signing mode")
  }
  try
    ignore(
      windows_signing_config_from(
        Some("sign-cmd"),
        Some("C:\\certs\\app.pfx"),
        None,
        None,
      ),
    )
  catch {
    InvalidConfiguration(detail~) => assert_true(detail.contains("not both"))
    _ => abort("expected ambiguous Windows signing error")
  } noraise {
    _ => abort("expected ambiguous Windows signing configuration to fail")
  }
  let signed_spec = PackageSpec(
    "demo.exe",
    "Demo App",
    "dev.proton.demo",
    "1.0.0",
    [Nsis],
    "dist",
    sign=true,
  )
  let nsis_script = windows_installer_script(
    signed_spec,
    "C:\\stage\\Demo App",
    uninstaller_sign_script="C:\\Temp\\p-$test\\u-sign.ps1",
  )
  let expected_cmd = windows_installer_compile_quote(
    "\"powershell.exe\" -NoProfile -NonInteractive -ExecutionPolicy Bypass -File \"C:\\Temp\\p-$test\\u-sign.ps1\" \"%1\"",
  )
  assert_true(nsis_script.contains("!uninstfinalize \"\{expected_cmd}\" = 0"))
}

///|
async test "Windows tree signing target discovery finds nested PE binaries in deterministic order" {
  let root = @async_fs.tmpdir(prefix="proton-win-sign-tree-")
  defer discard_tree(root)
  let main_exe = path_join(root, "demo.exe")
  @async_fs.write_text(main_exe, "mz", create_mode=CreateOrTruncate)
  ensure_dir(path_join(root, "Resources/seekmoon/bin"))
  ensure_dir(path_join(root, "Resources/seekmoon/share"))
  @async_fs.write_text(
    path_join(root, "Resources/seekmoon/bin/worker.EXE"),
    "mz",
    create_mode=CreateOrTruncate,
  )
  @async_fs.write_text(
    path_join(root, "Resources/seekmoon/bin/helper.dll"),
    "mz",
    create_mode=CreateOrTruncate,
  )
  @async_fs.write_text(
    path_join(root, "Resources/seekmoon/share/readme.md"),
    "doc",
    create_mode=CreateOrTruncate,
  )
  let resolved = resolve_windows_sign_targets(root, main_exe, [
    "cef_process.exe", "Resources/seekmoon/**",
  ])
  assert_eq(resolved, [
    main_exe,
    path_join(root, "cef_process.exe"),
    path_join(root, "Resources/seekmoon/bin/helper.dll"),
    path_join(root, "Resources/seekmoon/bin/worker.EXE"),
  ])
}

///|
async test "Windows custom sign command executes quoted tools and spaced paths with {file} or trailing target" {
  assert_eq(
    format_windows_sign_invocation(
      "\"C:\\Program Files\\Sign\\tool.exe\" --flag", "C:\\Temp\\Demo App\\app.exe",
    ),
    "\"C:\\Program Files\\Sign\\tool.exe\" --flag \"C:\\Temp\\Demo App\\app.exe\"",
  )
  assert_eq(
    format_windows_sign_invocation(
      "smctl sign --input {file} --verbose", "C:\\Temp\\Demo App\\app.exe",
    ),
    "smctl sign --input \"C:\\Temp\\Demo App\\app.exe\" --verbose",
  )
  if @path.sep == '\\' {
    let root = @async_fs.tmpdir(prefix="proton-win-sign-cmd-")
    defer discard_tree(root)
    let tool_dir = path_join(root, "Sign Tool Dir")
    let target_dir = path_join(root, "O'Connor $app")
    ensure_dir(tool_dir)
    ensure_dir(target_dir)
    let log_file = path_join(root, "signed.txt")
    let script = path_join(tool_dir, "fake-sign.cmd")
    let target = path_join(target_dir, "Demo App.exe")
    @async_fs.write_text(target, "mz", create_mode=CreateOrTruncate)
    @async_fs.write_text(
      script,
      "@echo off\r\nif \"%~1\"==\"--fail\" exit /b 9\r\n>\"\{log_file}\" echo ARG1=%~1^|ARG2=%~2^|ENV=%PROTON_WINDOWS_SIGN_TARGET%\r\nexit /b 0\r\n",
      create_mode=CreateOrTruncate,
    )
    run_windows_sign_command("\"\{script}\" --ok", target)
    let recorded = @async_fs.read_text(log_file).trim().to_owned()
    assert_eq(recorded, "ARG1=--ok|ARG2=\{target}|ENV=\{target}")

    run_windows_sign_command("\"\{script}\" {file} --after", target)
    let recorded_placeholder = @async_fs.read_text(log_file).trim().to_owned()
    assert_eq(recorded_placeholder, "ARG1=\{target}|ARG2=--after|ENV=\{target}")

    try run_windows_sign_command("\"\{script}\" --fail", target) catch {
      WindowsPackagingError::ToolFailure(
        stage="sign Windows executable",
        detail~,
      ) => assert_true(detail.contains("exit code 9"))
      _ => abort("expected ToolFailure with exit code 9")
    } noraise {
      _ => abort("expected failing sign command to raise ToolFailure")
    }
  }
}

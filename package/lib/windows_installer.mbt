// The Windows installer target. The generated NSIS script is intentionally
// repeatable so it can replace an existing installation.

///|
/// NSIS derives the silent-install switch (`/S`) itself.
let windows_installer_tool : String = "makensis"

///|
let windows_install_marker_file : String = ".proton-install"

///|
fn validate_windows_installer_executable(
  plan : PackageSpec,
) -> Unit raise WindowsPackagingError {
  if executable_name(plan.product_name) == "uninstall" {
    raise InvalidConfiguration(
      detail="Windows NSIS installer reserves Uninstall.exe; choose a product_name that does not produce uninstall.exe",
    )
  }
  let reserved_marker = windows_install_marker_file.to_lower()
  for payload in plan.payloads {
    if payload.location is (Libraries | Executables) {
      let normalized = payload.destination
        .replace_all(old="\\", new="/")
        .trim_start(chars="/")
        .trim_end(chars="/")
        .to_owned()
      let trimmed = if normalized.has_prefix("./") {
        normalized.unsafe_substring(start=2, end=normalized.length())
      } else {
        normalized
      }
      let first_segment = match trimmed.split_once("/") {
        Some((head, _)) => head.to_owned()
        None => trimmed
      }
      if first_segment.to_lower() == reserved_marker {
        raise InvalidConfiguration(
          detail="Windows NSIS installer reserves .proton-install in the package root",
        )
      }
    }
  }
}

///|
async fn validate_windows_installer_staged_root(source : String) -> Unit {
  let reserved_marker = windows_install_marker_file.to_lower()
  if path_exists(path_join(source, windows_install_marker_file)) {
    raise WindowsPackagingError::InvalidConfiguration(
      detail="Windows NSIS installer reserves .proton-install in the staged application root",
    )
  }
  if path_is_dir(source) {
    let entries = @async_fs.readdir(source) catch { _ => [] }
    for entry in entries {
      if entry.to_lower() == reserved_marker {
        raise WindowsPackagingError::InvalidConfiguration(
          detail="Windows NSIS installer reserves .proton-install in the staged application root",
        )
      }
    }
  }
}

///|
fn windows_installer_path(plan : PackageSpec) -> String {
  resolve_path(plan.output, "\{executable_name(plan.product_name)}-setup.exe")
}

///|
fn windows_installer_staging_path(plan : PackageSpec) -> String {
  resolve_path(
    plan.output,
    ".\{executable_name(plan.product_name)}.staging-setup.exe",
  )
}

///|
/// Matches `proton_app_instance_hash` in `proton_app_instance.c` so NSIS can
/// probe `Local\Proton.AppInstance.<session>.<hash>` across install locations.
fn windows_app_instance_hash_hex(identifier : String) -> String {
  let mut hash : UInt64 = 1469598103934665603UL
  for byte in @utf8.encode(identifier) {
    hash = (hash ^ byte.to_uint64()) * 1099511628211UL
  }
  let hex_digits : FixedArray[Char] = [
    '0', '1', '2', '3', '4', '5', '6', '7', '8', '9', 'a', 'b', 'c', 'd', 'e', 'f',
  ]
  let builder = StringBuilder()
  for shift = 60; shift >= 0; shift = shift - 4 {
    let nibble = ((hash >> shift) & 0xfUL).to_int()
    builder.write_char(hex_digits[nibble])
  }
  builder.to_string()
}

///|
/// The registry key holding the install location. The updater does not read
/// it — it re-runs the installer, which resolves the location itself — but
/// Add/Remove Programs and a manual reinstall both do.
fn windows_installer_registry_key(plan : PackageSpec) -> String {
  "Software\\\{plan.identifier}"
}

///|
fn windows_uninstall_registry_key(plan : PackageSpec) -> String {
  "Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\\{plan.identifier}"
}

///|
fn windows_protocol_command(executable : String) -> String {
  "$\\\"$INSTDIR\\\{executable}$\\\" $\\\"%1$\\\""
}

///|
fn windows_protocol_install_script(
  plan : PackageSpec,
  executable : String,
) -> String {
  let builder = StringBuilder()
  let command = windows_protocol_command(executable)
  for scheme in plan.url_schemes {
    let scheme = windows_installer_quote(scheme)
    builder <+
      $|  WriteRegStr SHCTX "Software\{'\\'}Classes\{'\\'}\{scheme}" "" "URL:\{scheme}"
    builder.write_char('\n')
    builder <+
      $|  WriteRegStr SHCTX "Software\{'\\'}Classes\{'\\'}\{scheme}" "URL Protocol" ""
    builder.write_char('\n')
    builder <+
      $|  WriteRegStr SHCTX "Software\{'\\'}Classes\{'\\'}\{scheme}\{'\\'}shell\{'\\'}open\{'\\'}command" "" "\{command}"
    builder.write_char('\n')
  }
  builder.to_string()
}

///|
fn windows_protocol_uninstall_script(
  plan : PackageSpec,
  executable : String,
) -> String {
  let builder = StringBuilder()
  let command = windows_protocol_command(executable)
  for scheme in plan.url_schemes {
    let scheme = windows_installer_quote(scheme)
    builder <+
      $|  ReadRegStr $0 SHCTX "Software\{'\\'}Classes\{'\\'}\{scheme}\{'\\'}shell\{'\\'}open\{'\\'}command" ""
    builder.write_char('\n')
    builder <+
      $|  ${If} $0 == "\{command}"
    builder.write_char('\n')
    builder <+
      $|    DeleteRegKey SHCTX "Software\{'\\'}Classes\{'\\'}\{scheme}"
    builder.write_char('\n')
    builder <+
      #|  ${EndIf}
    builder.write_char('\n')
  }
  builder.to_string()
}

///|
/// `VIProductVersion` rejects anything that is not exactly four numeric
/// fields, so a semantic version has to be padded and any pre-release suffix
/// dropped. The human-readable version still ships in `FileVersion`.
fn windows_installer_version_quad(version : String) -> String {
  let digits = []
  let current = StringBuilder()
  for char in version {
    if char.is_ascii_digit() {
      current.write_char(char)
    } else {
      if current.to_string() != "" {
        digits.push(current.to_string())
        current.reset()
      }
      if char != '.' {
        break
      }
    }
  }
  if current.to_string() != "" {
    digits.push(current.to_string())
  }
  while digits.length() < 4 {
    digits.push("0")
  }
  let quad = digits[:4]
  quad.to_owned().join(".")
}

///|
/// Escapes a value for an NSIS runtime double-quoted string.
///
/// `$` opens a variable reference such as `$INSTDIR` and is doubled to stay
/// literal; a quote is written `$\"`. The `$` pass has to run first, or it
/// would go back over the `$` that the quote escape just introduced.
/// Backslashes are ordinary characters here and must be left alone, otherwise
/// every Windows path in the script breaks.
fn windows_installer_quote(value : String) -> String {
  value.replace_all(old="$", new="$$").replace_all(old="\"", new="$\\\"")
}

///|
/// Escapes a value for an NSIS compile-time double-quoted string (`!include`,
/// `OutFile`, `File`, `VIAddVersionKey`), where runtime `$$` unescaping does
/// not run. `${U+0024}` expands in the preprocessor to a literal `$` without
/// opening a `${...}` define lookup.
fn windows_installer_compile_quote(value : String) -> String {
  value
  .replace_all(old="$", new="${U+0024}")
  .replace_all(old="\"", new="$\\\"")
  .replace_all(old="\r", new="$\\r")
  .replace_all(old="\n", new="$\\n")
}

///|
fn windows_directory_safety_script(plan : PackageSpec) -> String {
  let product = windows_installer_quote(plan.product_name)
  let legacy_product = windows_installer_quote(
    plan.product_name.replace_all(old="$", new="$$"),
  )
  let identifier = windows_installer_quote(plan.identifier)
  let reg_key = windows_installer_quote(windows_installer_registry_key(plan))
  let uninstall_reg_key = windows_installer_quote(
    windows_uninstall_registry_key(plan),
  )
  let marker = windows_install_marker_file
  (
    #|!macro ProtonNormalizePath InputVar OutputVar OkVar
    #|  StrCpy ${OkVar} 0
    #|  StrCpy ${OutputVar} ""
    #|  StrCpy $R0 ${InputVar}
    #|  ${If} $R0 != ""
    #|    StrCpy $0 $R0 4
    #|    ${If} $0 != "\\.\"
    #|    ${AndIf} $0 != "\\?\"
    #|      System::Call 'kernel32::GetFullPathNameW(w R0, i ${NSIS_MAX_STRLEN}, w .r1, *p .r2) i .r0'
    #|      ${If} $0 > 0
    #|      ${AndIf} $0 < ${NSIS_MAX_STRLEN}
    #|        System::Call 'shlwapi::PathIsRootW(w r1) i .r0'
    #|        ${If} $0 == 0
    #|          ${Do}
    #|            StrCpy $0 $1 "" -1
    #|            ${If} $0 == "\"
    #|            ${OrIf} $0 == "/"
    #|              StrCpy $1 $1 -1
    #|            ${Else}
    #|              ${ExitDo}
    #|            ${EndIf}
    #|          ${Loop}
    #|          ${If} $1 != ""
    #|            System::Call 'shlwapi::PathIsRootW(w r1) i .r0'
    #|            ${If} $0 == 0
    #|              StrCpy ${OutputVar} $1
    #|              StrCpy ${OkVar} 1
    #|            ${EndIf}
    #|          ${EndIf}
    #|        ${EndIf}
    #|      ${EndIf}
    #|    ${EndIf}
    #|  ${EndIf}
    #|!macroend
    #|
    #|; Enumerates directory entries with Win32 FindFirstFileW/FindNextFileW so
    #|; ACL or I/O enumeration failures set EnumOkVar=0 instead of looking empty.
    #|!macro ProtonInspectDirectoryEntries DirPath NonEmptyVar EnumOkVar
    #|  StrCpy ${NonEmptyVar} 0
    #|  StrCpy ${EnumOkVar} 0
    #|  StrCpy $R7 "${DirPath}\*"
    #|  System::Alloc 600
    #|  Pop $R6
    #|  ${If} $R6 P<> 0
    #|    System::Call 'kernel32::FindFirstFileW(w R7, p R6) p .R8 ?e'
    #|    Pop $R9
    #|    ${If} $R8 P= -1
    #|      ${If} $R9 == 2
    #|        StrCpy ${EnumOkVar} 1
    #|      ${EndIf}
    #|    ${Else}
    #|      StrCpy ${EnumOkVar} 1
    #|      ${Do}
    #|        System::Int64Op $R6 + 44
    #|        Pop $8
    #|        System::Call '*$8(&w260 .r9)'
    #|        ${If} $9 != "."
    #|        ${AndIf} $9 != ".."
    #|          StrCpy ${NonEmptyVar} 1
    #|          ${ExitDo}
    #|        ${EndIf}
    #|        System::Call 'kernel32::FindNextFileW(p R8, p R6) i .r8 ?e'
    #|        Pop $R9
    #|        ${If} $8 == 0
    #|          ${If} $R9 != 18
    #|            StrCpy ${EnumOkVar} 0
    #|          ${EndIf}
    #|          ${ExitDo}
    #|        ${EndIf}
    #|      ${Loop}
    #|      System::Call 'kernel32::FindClose(p R8)'
    #|    ${EndIf}
    #|    System::Free $R6
    #|  ${EndIf}
    #|!macroend
    #|
    #|; Sets StateVar to 0 when the marker file is absent (ERROR_FILE_NOT_FOUND),
    #|; 1 when it is a regular file matching this package identifier, or 2 otherwise.
    #|!macro ProtonInspectMarker DirPath StateVar
    #|  StrCpy ${StateVar} 2
    $|  StrCpy $R3 "${DirPath}\{'\\'}\{marker}"
    #|  System::Call 'kernel32::GetFileAttributesW(w R3) i .r0 ?e'
    #|  Pop $1
    #|  ${If} $0 == -1
    #|    ${If} $1 == 2
    #|      StrCpy ${StateVar} 0
    #|    ${EndIf}
    #|  ${Else}
    #|    IntOp $1 $0 & 0x410
    #|    ${If} $1 == 0
    #|      ClearErrors
    #|      FileOpen $0 "$R3" r
    #|      ${IfNot} ${Errors}
    #|        FileRead $0 $1
    #|        FileRead $0 $3
    #|        FileClose $0
    #|        ${If} $3 == ""
    #|          ${Do}
    #|            StrCpy $2 $1 "" -1
    #|            ${If} $2 == "$\r"
    #|            ${OrIf} $2 == "$\n"
    #|              StrCpy $1 $1 -1
    #|            ${Else}
    #|              ${ExitDo}
    #|            ${EndIf}
    #|          ${Loop}
    $|          ${If} $1 S== "\{identifier}"
    #|            StrCpy ${StateVar} 1
    #|          ${EndIf}
    #|        ${EndIf}
    #|      ${EndIf}
    #|      ClearErrors
    #|    ${EndIf}
    #|  ${EndIf}
    #|!macroend
    #|
    #|; Verifies that a pre-marker Uninstall.exe is a regular PE binary carrying
    #|; this application's ProductName version metadata.
    #|!macro ProtonVerifyLegacyUninstaller UninstallerPath FallbackNameVar ValidVar
    #|  StrCpy ${ValidVar} 0
    #|  StrCpy $R3 "${UninstallerPath}"
    #|  System::Call 'kernel32::GetFileAttributesW(w R3) i .r0'
    #|  IntOp $1 $0 & 0x410
    #|  ${If} $0 != -1
    #|  ${AndIf} $1 == 0
    #|    System::Call 'version::GetFileVersionInfoSizeW(w R3, *i .r1) i .r2'
    #|    ${If} $2 > 0
    #|      System::Alloc $2
    #|      Pop $R6
    #|      ${If} $R6 P<> 0
    #|        System::Call 'version::GetFileVersionInfoW(w R3, i 0, i r2, p R6) i .r0'
    #|        ${If} $0 != 0
    #|          System::Call 'version::VerQueryValueW(p R6, w "\VarFileInfo\Translation", *p .R8, *i .R9) i .r0'
    #|          ${If} $0 != 0
    #|          ${AndIf} $R8 P<> 0
    #|          ${AndIf} $R9 >= 4
    #|            System::Call '*$R8(&i2 .r3, &i2 .r4)'
    #|            IntFmt $3 "%04x" $3
    #|            IntFmt $4 "%04x" $4
    #|            StrCpy $R7 "\StringFileInfo\$3$4\ProductName"
    #|            System::Call 'version::VerQueryValueW(p R6, w R7, *p .R8, *i .R9) i .r0'
    #|            ${If} $0 != 0
    #|            ${AndIf} $R8 P<> 0
    #|            ${AndIf} $R9 > 0
    #|              System::Call '*$R8(&w${NSIS_MAX_STRLEN} .r9)'
    $|              ${If} $9 == "\{product}"
    $|              ${OrIf} $9 == "\{legacy_product}"
    #|                StrCpy ${ValidVar} 1
    #|              ${ElseIf} ${FallbackNameVar} != ""
    #|                ${If} $9 == ${FallbackNameVar}
    #|                  StrCpy ${ValidVar} 1
    #|                ${Else}
    #|                  ; Earlier Proton releases doubled `$` in compile-time
    #|                  ; VIAddVersionKey while storing single `$` in DisplayName.
    #|                  StrCpy $8 ""
    #|                  StrLen $3 ${FallbackNameVar}
    #|                  StrCpy $4 0
    #|                  ${While} $4 < $3
    #|                    StrCpy $0 ${FallbackNameVar} 1 $4
    #|                    ${If} $0 == "$$"
    #|                      StrCpy $8 "$8$$$$"
    #|                    ${Else}
    #|                      StrCpy $8 "$8$0"
    #|                    ${EndIf}
    #|                    IntOp $4 $4 + 1
    #|                  ${EndWhile}
    #|                  ${If} $9 == $8
    #|                    StrCpy ${ValidVar} 1
    #|                  ${EndIf}
    #|                ${EndIf}
    #|              ${EndIf}
    #|            ${EndIf}
    #|          ${EndIf}
    #|        ${EndIf}
    #|        System::Free $R6
    #|      ${EndIf}
    #|    ${EndIf}
    #|  ${EndIf}
    #|!macroend
    #|
    #|!macro ProtonCheckSiblingTree SiblingPath AllowLegacyBackup
    #|  ${If} $ProtonDirStatus == 0
    #|    StrCpy $R0 "${SiblingPath}"
    #|    System::Call 'kernel32::GetFileAttributesW(w R0) i .r0 ?e'
    #|    Pop $1
    #|    ${If} $0 == -1
    #|      ${If} $1 != 2
    #|      ${AndIf} $1 != 3
    #|        StrCpy $ProtonDirStatus 2
    #|      ${EndIf}
    #|    ${Else}
    #|      IntOp $1 $0 & 0x400
    #|      IntOp $2 $0 & 0x10
    #|      ${If} $1 != 0
    #|      ${OrIf} $2 == 0
    #|        StrCpy $ProtonDirStatus 2
    #|      ${Else}
    #|        !insertmacro ProtonInspectDirectoryEntries "${SiblingPath}" $4 $5
    #|        ${If} $5 == 0
    #|          StrCpy $ProtonDirStatus 2
    #|        ${ElseIf} $4 == 0
    #|          !if "${AllowLegacyBackup}" == "1"
    #|            StrCpy $ProtonPreviousAction 1
    #|          !endif
    #|        ${Else}
    #|          !insertmacro ProtonInspectMarker "${SiblingPath}" $6
    #|          ${If} $6 == 1
    #|            !if "${AllowLegacyBackup}" == "1"
    #|              StrCpy $ProtonPreviousAction 1
    #|            !endif
    #|          ${Else}
    #|            !if "${AllowLegacyBackup}" == "1"
    #|              ${If} $ProtonTargetOwned == 1
    #|                StrCpy $ProtonPreviousAction 2
    #|                ${If} $6 == 0
    $|                  ReadRegStr $3 SHCTX "\{reg_key}" "InstallDir"
    #|                  !insertmacro ProtonNormalizePath $3 $R4 $R5
    #|                  ${If} $R5 != 0
    #|                  ${AndIf} $R4 == $INSTDIR
    $|                    ReadRegStr $3 SHCTX "\{uninstall_reg_key}" "InstallLocation"
    #|                    !insertmacro ProtonNormalizePath $3 $R4 $R5
    #|                    ${If} $R5 != 0
    #|                    ${AndIf} $R4 == $INSTDIR
    $|                      ReadRegStr $5 SHCTX "\{uninstall_reg_key}" "DisplayName"
    #|                      !insertmacro ProtonVerifyLegacyUninstaller "${SiblingPath}\Uninstall.exe" $5 $7
    #|                      ${If} $7 == 1
    #|                        StrCpy $ProtonPreviousAction 1
    #|                      ${EndIf}
    #|                    ${EndIf}
    #|                  ${EndIf}
    #|                ${EndIf}
    #|              ${Else}
    #|                StrCpy $ProtonDirStatus 2
    #|              ${EndIf}
    #|            !else
    #|              StrCpy $ProtonDirStatus 2
    #|            !endif
    #|          ${EndIf}
    #|        ${EndIf}
    #|      ${EndIf}
    #|    ${EndIf}
    #|  ${EndIf}
    #|!macroend
    #|
    #|!macro ProtonValidateTargetDir IsUninstall
    #|  StrCpy $ProtonDirStatus 0
    #|  StrCpy $ProtonTargetOwned 0
    #|  StrCpy $ProtonPreviousAction 0
    #|  !insertmacro ProtonNormalizePath $INSTDIR $R1 $R2
    #|  ${If} $R2 == 0
    #|    StrCpy $ProtonDirStatus 1
    #|  ${Else}
    #|    StrCpy $INSTDIR $R1
    #|    ${If} $INSTDIR == "$WINDIR"
    #|    ${OrIf} $INSTDIR == "$SYSDIR"
    #|    ${OrIf} $INSTDIR == "$TEMP"
    #|    ${OrIf} $INSTDIR == "$PROGRAMFILES"
    #|    ${OrIf} $INSTDIR == "$PROGRAMFILES32"
    #|    ${OrIf} $INSTDIR == "$PROGRAMFILES64"
    #|    ${OrIf} $INSTDIR == "$COMMONFILES"
    #|    ${OrIf} $INSTDIR == "$COMMONFILES32"
    #|    ${OrIf} $INSTDIR == "$COMMONFILES64"
    #|    ${OrIf} $INSTDIR == "$LOCALAPPDATA"
    #|    ${OrIf} $INSTDIR == "$LOCALAPPDATA\Programs"
    #|    ${OrIf} $INSTDIR == "$APPDATA"
    #|    ${OrIf} $INSTDIR == "$PROFILE"
    #|    ${OrIf} $INSTDIR == "$DESKTOP"
    #|    ${OrIf} $INSTDIR == "$DOCUMENTS"
    #|    ${OrIf} $INSTDIR == "$STARTMENU"
    #|    ${OrIf} $INSTDIR == "$SMPROGRAMS"
    #|      StrCpy $ProtonDirStatus 1
    #|    ${EndIf}
    #|  ${EndIf}
    #|  ${If} $ProtonDirStatus == 0
    #|    StrCpy $R0 $INSTDIR
    #|    System::Call 'kernel32::GetFileAttributesW(w R0) i .r0 ?e'
    #|    Pop $1
    #|    ${If} $0 == -1
    #|      !if "${IsUninstall}" == "1"
    #|        StrCpy $ProtonDirStatus 2
    #|      !else
    #|        ${If} $1 != 2
    #|        ${AndIf} $1 != 3
    #|          StrCpy $ProtonDirStatus 2
    #|        ${EndIf}
    #|      !endif
    #|    ${Else}
    #|      IntOp $1 $0 & 0x400
    #|      IntOp $2 $0 & 0x10
    #|      ${If} $1 != 0
    #|      ${OrIf} $2 == 0
    #|        StrCpy $ProtonDirStatus 2
    #|      ${Else}
    #|        !insertmacro ProtonInspectDirectoryEntries "$INSTDIR" $4 $5
    #|        ${If} $5 == 0
    #|          StrCpy $ProtonDirStatus 2
    #|        ${ElseIf} $4 == 0
    #|          !if "${IsUninstall}" == "1"
    #|            StrCpy $ProtonDirStatus 2
    #|          !endif
    #|        ${Else}
    #|          !insertmacro ProtonInspectMarker "$INSTDIR" $6
    #|          ${If} $6 == 1
    #|            StrCpy $ProtonTargetOwned 1
    #|          ${ElseIf} $6 == 0
    $|            ReadRegStr $3 SHCTX "\{reg_key}" "InstallDir"
    #|            !insertmacro ProtonNormalizePath $3 $R4 $R5
    #|            ${If} $R5 == 0
    #|            ${OrIf} $R4 != $INSTDIR
    #|              StrCpy $ProtonDirStatus 2
    #|            ${Else}
    $|              ReadRegStr $5 SHCTX "\{uninstall_reg_key}" "DisplayName"
    #|              !insertmacro ProtonVerifyLegacyUninstaller "$INSTDIR\Uninstall.exe" $5 $7
    #|              ${If} $7 == 1
    #|                StrCpy $ProtonTargetOwned 1
    #|              ${Else}
    #|                StrCpy $ProtonDirStatus 2
    #|              ${EndIf}
    #|            ${EndIf}
    #|          ${Else}
    #|            StrCpy $ProtonDirStatus 2
    #|          ${EndIf}
    #|        ${EndIf}
    #|      ${EndIf}
    #|    ${EndIf}
    #|  ${EndIf}
    #|  !insertmacro ProtonCheckSiblingTree "$INSTDIR.proton-next" 0
    #|  !insertmacro ProtonCheckSiblingTree "$INSTDIR.proton-previous" 1
    #|  ${If} $ProtonDirStatus == 0
    #|    StrCpy $R0 "$INSTDIR.proton-next.marker"
    #|    System::Call 'kernel32::GetFileAttributesW(w R0) i .r0 ?e'
    #|    Pop $1
    #|    ${If} $0 == -1
    #|      ${If} $1 != 2
    #|      ${AndIf} $1 != 3
    #|        StrCpy $ProtonDirStatus 2
    #|      ${EndIf}
    #|    ${Else}
    #|      IntOp $1 $0 & 0x410
    #|      ${If} $1 != 0
    #|        StrCpy $ProtonDirStatus 2
    #|      ${EndIf}
    #|    ${EndIf}
    #|  ${EndIf}
    #|!macroend
    #|
    #|Function ProtonValidateInstallDir
    #|  !insertmacro ProtonValidateTargetDir 0
    #|FunctionEnd
    #|
    #|Function ProtonDirectoryPageLeave
    #|  Call ProtonValidateInstallDir
    #|  ${If} $ProtonDirStatus == 1
    #|    MessageBox MB_OK|MB_ICONEXCLAMATION "$(ProtonUnsafeInstallDir)"
    #|    Abort
    #|  ${ElseIf} $ProtonDirStatus != 0
    #|    MessageBox MB_OK|MB_ICONEXCLAMATION "$(ProtonForeignInstallDir)"
    #|    Abort
    #|  ${EndIf}
    #|FunctionEnd
    #|
    #|Function un.ProtonValidateUninstallDir
    #|  !insertmacro ProtonValidateTargetDir 1
    #|  ${If} $ProtonDirStatus != 0
    #|    MessageBox MB_OK|MB_ICONSTOP "$(ProtonForeignUninstallDir)" /SD IDOK
    #|    SetErrorLevel 2
    #|    Abort "$(ProtonForeignUninstallDir)"
    #|  ${EndIf}
    #|FunctionEnd
    #|
  )
}

///|
fn windows_process_stop_script(plan : PackageSpec) -> String {
  let instance_hash = windows_app_instance_hash_hex(plan.identifier)
  (
    #|; Request graceful WM_CLOSE shutdown for host executables inside $INSTDIR
    #|; before falling back to TerminateProcess, and ensure no external instance
    #|; holds the application's single-instance mutex in this login session.
    #|!macro ProtonStopInstalledProcesses un
    #|  ${If} $INSTDIR != ""
    #|    StrCpy $R0 $INSTDIR
    #|    System::Call 'kernel32::GetLongPathNameW(w R0, w .R4, i ${NSIS_MAX_STRLEN}) i .r0'
    #|    ${If} $0 == 0
    #|    ${OrIf} $0 >= ${NSIS_MAX_STRLEN}
    #|      StrCpy $R4 $R0
    #|    ${EndIf}
    #|    StrCpy $0 $R4 "" -1
    #|    ${If} $0 != "\"
    #|      StrCpy $R4 "$R4\"
    #|    ${EndIf}
    #|    StrLen $R5 $R4
    #|    System::Alloc 65536
    #|    Pop $R1
    #|    ${If} $R1 P<> 0
    #|      System::Call 'kernel32::GetCurrentProcessId() i .R2'
    #|    ${un}proton_graceful_retry:
    #|      StrCpy $ProtonRunningCount 0
    #|      StrCpy $ProtonSentClose 0
    #|      System::Call 'kernel32::K32EnumProcesses(p R1, i 65536, *i .R3) i .r0'
    #|      ${If} $0 != 0
    #|        IntOp $R3 $R3 / 4
    #|        StrCpy $R6 0
    #|        ${While} $R6 < $R3
    #|          System::Int64Op $R6 * 4
    #|          Pop $R7
    #|          System::Int64Op $R1 + $R7
    #|          Pop $R7
    #|          System::Call '*$R7(i .R8)'
    #|          ${If} $R8 != 0
    #|          ${AndIf} $R8 != $R2
    #|            System::Call 'kernel32::OpenProcess(i 0x101000, i 0, i R8) p .R9'
    #|            ${If} $R9 P<> 0
    #|              System::Call 'kernel32::WaitForSingleObject(p R9, i 0) i .r1'
    #|              ${If} $1 == 258
    #|                System::Call 'kernel32::QueryFullProcessImageNameW(p R9, i 0, w .r0, *i ${NSIS_MAX_STRLEN}) i .r1'
    #|                ${If} $1 != 0
    #|                  StrCpy $2 $0 $R5
    #|                  ${If} $2 == $R4
    #|                  ${AndIf} $0 != "$R4cef_process.exe"
    #|                    IntOp $ProtonRunningCount $ProtonRunningCount + 1
    #|                    System::Call 'user32::FindWindowExW(p 0, p 0, p 0, p 0) p .r4'
    #|                    ${While} $4 P<> 0
    #|                      System::Call 'user32::FindWindowExW(p 0, p r4, p 0, p 0) p .r9'
    #|                      System::Call 'user32::GetWindowThreadProcessId(p r4, *i .r5) i .r6'
    #|                      ${If} $5 == $R8
    #|                        System::Call 'user32::GetClassNameW(p r4, w .r6, i 64) i .r7'
    #|                        StrCpy $8 0
    #|                        ${If} $7 > 0
    #|                        ${AndIf} $6 == "ProtonNativeWindow"
    #|                          StrCpy $8 1
    #|                        ${Else}
    #|                          System::Call 'user32::IsWindowVisible(p r4) i .r7'
    #|                          ${If} $7 != 0
    #|                            StrCpy $8 1
    #|                          ${EndIf}
    #|                        ${EndIf}
    #|                        ${If} $8 == 1
    #|                          System::Call 'user32::PostMessageW(p r4, i 0x0010, p 0, p 0) i .r7'
    #|                          ${If} $7 != 0
    #|                            StrCpy $ProtonSentClose 1
    #|                          ${EndIf}
    #|                        ${EndIf}
    #|                      ${EndIf}
    #|                      StrCpy $4 $9
    #|                    ${EndWhile}
    #|                  ${EndIf}
    #|                ${EndIf}
    #|              ${EndIf}
    #|              System::Call 'kernel32::CloseHandle(p R9)'
    #|            ${EndIf}
    #|          ${EndIf}
    #|          IntOp $R6 $R6 + 1
    #|        ${EndWhile}
    #|      ${EndIf}
    #|      ${If} $ProtonRunningCount > 0
    #|      ${AndIf} $ProtonSentClose != 0
    #|        StrCpy $9 0
    #|        ${While} $9 < 50
    #|          Sleep 100
    #|          StrCpy $ProtonRunningCount 0
    #|          System::Call 'kernel32::K32EnumProcesses(p R1, i 65536, *i .R3) i .r0'
    #|          ${If} $0 != 0
    #|            IntOp $R3 $R3 / 4
    #|            StrCpy $R6 0
    #|            ${While} $R6 < $R3
    #|              System::Int64Op $R6 * 4
    #|              Pop $R7
    #|              System::Int64Op $R1 + $R7
    #|              Pop $R7
    #|              System::Call '*$R7(i .R8)'
    #|              ${If} $R8 != 0
    #|              ${AndIf} $R8 != $R2
    #|                System::Call 'kernel32::OpenProcess(i 0x101000, i 0, i R8) p .R9'
    #|                ${If} $R9 P<> 0
    #|                  System::Call 'kernel32::WaitForSingleObject(p R9, i 0) i .r1'
    #|                  ${If} $1 == 258
    #|                    System::Call 'kernel32::QueryFullProcessImageNameW(p R9, i 0, w .r0, *i ${NSIS_MAX_STRLEN}) i .r1'
    #|                    ${If} $1 != 0
    #|                      StrCpy $2 $0 $R5
    #|                      ${If} $2 == $R4
    #|                      ${AndIf} $0 != "$R4cef_process.exe"
    #|                        IntOp $ProtonRunningCount $ProtonRunningCount + 1
    #|                      ${EndIf}
    #|                    ${EndIf}
    #|                  ${EndIf}
    #|                  System::Call 'kernel32::CloseHandle(p R9)'
    #|                ${EndIf}
    #|              ${EndIf}
    #|              IntOp $R6 $R6 + 1
    #|            ${EndWhile}
    #|          ${EndIf}
    #|          ${If} $ProtonRunningCount == 0
    #|            ${Break}
    #|          ${EndIf}
    #|          IntOp $9 $9 + 1
    #|        ${EndWhile}
    #|      ${EndIf}
    #|      ${If} $ProtonRunningCount > 0
    #|        MessageBox MB_YESNOCANCEL|MB_ICONEXCLAMATION "$(ProtonAppRunningPrompt)" /SD IDNO IDYES ${un}proton_graceful_retry IDNO ${un}proton_force_stop
    #|        System::Free $R1
    #|        SetErrorLevel 1
    #|        Abort
    #|      ${EndIf}
    #|    ${un}proton_force_stop:
    #|      StrCpy $3 0
    #|      ${While} $3 < 2
    #|        System::Call 'kernel32::K32EnumProcesses(p R1, i 65536, *i .R3) i .r0'
    #|        ${If} $0 != 0
    #|          IntOp $R3 $R3 / 4
    #|          StrCpy $R6 0
    #|          ${While} $R6 < $R3
    #|            System::Int64Op $R6 * 4
    #|            Pop $R7
    #|            System::Int64Op $R1 + $R7
    #|            Pop $R7
    #|            System::Call '*$R7(i .R8)'
    #|            ${If} $R8 != 0
    #|            ${AndIf} $R8 != $R2
    #|              System::Call 'kernel32::OpenProcess(i 0x101001, i 0, i R8) p .R9'
    #|              ${If} $R9 P<> 0
    #|                System::Call 'kernel32::QueryFullProcessImageNameW(p R9, i 0, w .r0, *i ${NSIS_MAX_STRLEN}) i .r1'
    #|                ${If} $1 != 0
    #|                  StrCpy $2 $0 $R5
    #|                  ${If} $2 == $R4
    #|                    ${If} $3 != 0
    #|                    ${OrIf} $0 != "$R4cef_process.exe"
    #|                      System::Call 'kernel32::TerminateProcess(p R9, i 0) i .r1'
    #|                      System::Call 'kernel32::WaitForSingleObject(p R9, i 5000) i .r1'
    #|                    ${EndIf}
    #|                  ${EndIf}
    #|                ${EndIf}
    #|                System::Call 'kernel32::CloseHandle(p R9)'
    #|              ${EndIf}
    #|            ${EndIf}
    #|            IntOp $R6 $R6 + 1
    #|          ${EndWhile}
    #|        ${EndIf}
    #|        IntOp $3 $3 + 1
    #|      ${EndWhile}
    #|      System::Free $R1
    #|    ${EndIf}
    #|  ${EndIf}
    #|  System::Call 'kernel32::GetCurrentProcessId() i .r0'
    #|  System::Call 'kernel32::ProcessIdToSessionId(i r0, *i .r1) i .r2'
    #|  ${If} $2 != 0
    #|    IntFmt $1 "%08x" $1
    $|    StrCpy $R0 "Local\{'\\'}Proton.AppInstance.$1.\{instance_hash}"
    #|  ${un}proton_external_retry:
    #|    StrCpy $3 0
    #|    StrCpy $9 0
    #|    ${While} $9 < 20
    #|      System::Call 'kernel32::OpenMutexW(i 0x00100000, i 0, w R0) p .r0 ?e'
    #|      Pop $2
    #|      ${If} $0 P<> 0
    #|        System::Call 'kernel32::CloseHandle(p r0)'
    #|        StrCpy $3 1
    #|      ${ElseIf} $2 == 5
    #|        StrCpy $3 1
    #|      ${Else}
    #|        StrCpy $3 0
    #|        ${Break}
    #|      ${EndIf}
    #|      Sleep 100
    #|      IntOp $9 $9 + 1
    #|    ${EndWhile}
    #|    ${If} $3 != 0
    #|      MessageBox MB_RETRYCANCEL|MB_ICONEXCLAMATION "$(ProtonExternalInstancePrompt)" /SD IDCANCEL IDRETRY ${un}proton_external_retry
    #|      SetErrorLevel 1
    #|      Abort
    #|    ${EndIf}
    #|  ${EndIf}
    #|!macroend
    #|
    #|Function ProtonStopInstalledProcesses
    #|  !insertmacro ProtonStopInstalledProcesses ""
    #|FunctionEnd
    #|
    #|Function un.ProtonStopInstalledProcesses
    #|  !insertmacro ProtonStopInstalledProcesses "un."
    #|FunctionEnd
    #|
    #|
  )
}

///|
/// Renders the installer script.
///
/// Kept pure so the generated text is testable on any host; running
/// `makensis` needs Windows tooling that only the packaging step has.
fn windows_installer_script(
  plan : PackageSpec,
  source : String,
  output_file~ : String = windows_installer_staging_path(plan),
  uninstaller_sign_script? : String,
) -> String {
  let product = windows_installer_quote(plan.product_name)
  let identifier = windows_installer_quote(plan.identifier)
  let executable = "\{executable_name(plan.product_name)}.exe"
  let builder = StringBuilder()
  builder <+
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
    #|
  builder <+
    $|Name "\{product}"
    $|OutFile "\{windows_installer_compile_quote(output_file)}"
    $|
  if uninstaller_sign_script is Some(sign_script) {
    let command = "\"powershell.exe\" -NoProfile -NonInteractive -ExecutionPolicy Bypass -File \"\{sign_script}\" \"%1\""
    builder <+
      $|!uninstfinalize "\{windows_installer_compile_quote(command)}" = 0
      $|
  }
  builder.write_string(windows_install_mode_header(plan))
  builder <+
    #|
    #|!define MUI_ABORTWARNING
    #|
  if plan.nsis_install_mode == Both {
    builder.write_string("!insertmacro MULTIUSER_PAGE_INSTALLMODE\n")
  }
  builder <+
    #|!define MUI_PAGE_CUSTOMFUNCTION_LEAVE ProtonDirectoryPageLeave
    #|!insertmacro MUI_PAGE_DIRECTORY
    #|!insertmacro MUI_PAGE_INSTFILES
    #|!define MUI_FINISHPAGE_SHOWREADME
    #|!define MUI_FINISHPAGE_SHOWREADME_TEXT "$(ProtonCreateDesktopShortcut)"
    #|!define MUI_FINISHPAGE_SHOWREADME_FUNCTION CreateDesktopShortcut
    #|!insertmacro MUI_PAGE_FINISH
    #|!insertmacro MUI_UNPAGE_CONFIRM
    #|!insertmacro MUI_UNPAGE_INSTFILES
    #|
  builder.write_string(windows_nsis_languages_and_version_script(plan))
  if plan.nsis_include is Some(include_path) {
    builder <+
      $|
      $|!include /CHARSET=UTF8 "\{windows_installer_compile_quote(include_path)}"
      $|
  }
  builder <+
    #|
    #|Function .onInit
    #|
  builder.write_string(windows_install_mode_init(plan, false))
  builder <+
    #|  ${GetParameters} $R0
    #|  ${GetOptions} $R0 "/PROTON-UPDATE=" $ProtonUpdate
    #|  ${GetOptions} $R0 "/PROTON-PID=" $ProtonUpdatePid
    #|  ${GetOptions} $R0 "/PROTON-CREATED=" $ProtonUpdateCreated
    #|  ${GetOptions} $R0 "/PROTON-LOCK=" $ProtonUpdateLock
    #|  ${GetOptions} $R0 "/PROTON-READY=" $ProtonUpdateReady
    #|  ${If} $ProtonUpdate == "1"
    #|  ${AndIf} $ProtonUpdatePid == ""
    #|    Abort "The update process id is missing."
    #|  ${EndIf}
    #|
  builder.write_string(windows_install_mode_update_init(plan))
  builder <+
    #|  ; Duplicate the old instance's reservation before acknowledging handoff.
    #|  ; Closing the old process must never expose an unreserved installation.
    #|  ${If} $ProtonUpdate == "1"
    #|  ${AndIf} $ProtonUpdateLock != ""
    #|  ${AndIf} $ProtonUpdateLock != "0"
    #|    System::Call 'kernel32::OpenProcess(i 0x1040, i 0, i $ProtonUpdatePid) p .r0'
    #|    ${If} $0 == 0
    #|      Abort "Could not open the application for instance handoff."
    #|    ${EndIf}
    #|    System::Call 'kernel32::GetProcessTimes(p r0, *l .r2, *l .r3, *l .r4, *l .r5) i .r1'
    #|    ${If} $1 == 0
    #|    ${OrIf} $2 != $ProtonUpdateCreated
    #|      System::Call 'kernel32::CloseHandle(p r0)'
    #|      Abort "The updating process identity has changed."
    #|    ${EndIf}
    #|    System::Call 'kernel32::GetCurrentProcess() p .r6'
    #|    System::Call 'kernel32::DuplicateHandle(p r0, p $ProtonUpdateLock, p r6, *p .r7, i 0, i 0, i 2) i .r1'
    #|    ${If} $1 == 0
    #|      System::Call 'kernel32::CloseHandle(p r0)'
    #|      Abort "Could not retain application instance ownership."
    #|    ${EndIf}
    #|    StrCpy $ProtonInstanceLock $7
    #|    System::Call 'kernel32::DuplicateHandle(p r0, p $ProtonUpdateReady, p r6, *p .r7, i 0, i 0, i 2) i .r1'
    #|    System::Call 'kernel32::CloseHandle(p r0)'
    #|    ${If} $1 == 0
    #|      Abort "Could not acknowledge instance handoff."
    #|    ${EndIf}
    #|    System::Call 'kernel32::SetEvent(p r7) i .r1'
    #|    System::Call 'kernel32::CloseHandle(p r7)'
    #|    ${If} $1 == 0
    #|      Abort "Could not acknowledge instance handoff."
    #|    ${EndIf}
    #|  ${EndIf}
    #|FunctionEnd
    #|
    #|Function un.onInit
    #|
  builder.write_string(windows_install_mode_init(plan, true))
  builder <+
    #|FunctionEnd
    #|
    #|
  builder.write_string(windows_directory_safety_script(plan))
  builder.write_string(windows_process_stop_script(plan))
  builder <+
    #|Section "Install"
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
    #|
  builder <+
    #|  ; Expand the complete release beside the installed tree before moving
    #|  ; either one. A failed extraction therefore leaves the old app intact.
    #|  StrCpy $ProtonPreservedPrevious ""
    #|  RMDir /r "$INSTDIR.proton-next"
    #|  SetOutPath "$INSTDIR.proton-next"
    #|  ClearErrors
    $|  FileOpen $0 "$INSTDIR.proton-next\{'\\'}\{windows_install_marker_file}.tmp" w
    #|  IfErrors install_failed
    $|  FileWrite $0 "\{identifier}"
    #|  FileClose $0
    #|  IfErrors install_failed
    $|  StrCpy $R0 "$INSTDIR.proton-next\{'\\'}\{windows_install_marker_file}.tmp"
    $|  StrCpy $R1 "$INSTDIR.proton-next\{'\\'}\{windows_install_marker_file}"
    #|  System::Call 'kernel32::MoveFileExW(w R0, w R1, i 9) i .r0'
    #|  ${If} $0 == 0
    #|    Goto install_failed
    #|  ${EndIf}
    #|  ClearErrors
    $|  File /r "\{windows_installer_compile_quote(source)}\{'\\'}*.*"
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
    $|      FileWrite $0 "\{identifier}"
    #|      FileClose $0
    #|      IfErrors install_failed
    #|      StrCpy $R0 "$INSTDIR.proton-next.marker"
    $|      StrCpy $R1 "$INSTDIR\{'\\'}\{windows_install_marker_file}"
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
    $|
    $|  WriteRegStr SHCTX "\{windows_installer_quote(windows_installer_registry_key(plan))}" "InstallDir" "$INSTDIR"
    $|  WriteRegStr SHCTX "\{windows_installer_quote(windows_installer_registry_key(plan))}" "Version" "\{windows_installer_quote(plan.version)}"
    $|  WriteRegStr SHCTX "\{windows_installer_quote(windows_uninstall_registry_key(plan))}" "DisplayName" "\{product}"
    $|  WriteRegStr SHCTX "\{windows_installer_quote(windows_uninstall_registry_key(plan))}" "DisplayVersion" "\{windows_installer_quote(plan.version)}"
    $|  WriteRegStr SHCTX "\{windows_installer_quote(windows_uninstall_registry_key(plan))}" "UninstallString" "$\{'\\'}"$INSTDIR\{'\\'}Uninstall.exe$\{'\\'}"\{if plan.nsis_install_mode == Both { " /$MultiUser.InstallMode" } else { "" }}"
    $|  WriteRegStr SHCTX "\{windows_installer_quote(windows_uninstall_registry_key(plan))}" "InstallLocation" "$INSTDIR"
    $|  WriteRegStr SHCTX "\{windows_installer_quote(windows_uninstall_registry_key(plan))}" "DisplayIcon" "$INSTDIR\{'\\'}\{executable}"
    $|  WriteRegDWORD SHCTX "\{windows_installer_quote(windows_uninstall_registry_key(plan))}" "NoModify" 1
    $|  WriteRegDWORD SHCTX "\{windows_installer_quote(windows_uninstall_registry_key(plan))}" "NoRepair" 1
    $|
  builder.write_char('\n')
  builder.write_string(windows_protocol_install_script(plan, executable))
  builder <+
    $|  CreateShortCut "$SMPROGRAMS\{'\\'}\{product}.lnk" "$INSTDIR\{'\\'}\{executable}"
    $|!ifmacrodef PROTON_NSIS_HOOK_POSTINSTALL
    $|  !insertmacro PROTON_NSIS_HOOK_POSTINSTALL
    $|!endif
    $|  ${If} $ProtonUpdate == "1"
    $|    ${If} $ProtonInstanceLock != ""
    $|      System::Call 'kernel32::CloseHandle(p $ProtonInstanceLock)'
    $|    ${EndIf}
    $|    Exec '"$INSTDIR\{'\\'}\{executable}"'
    $|    Delete /REBOOTOK "$EXEPATH"
    $|  ${EndIf}
    $|SectionEnd
    $|
  builder <+
    $|Function CreateDesktopShortcut
    $|  IfFileExists "$DESKTOP\{'\\'}\{product}.lnk" done
    $|  CreateShortCut "$DESKTOP\{'\\'}\{product}.lnk" "$INSTDIR\{'\\'}\{executable}"
    $|done:
    $|FunctionEnd
    $|
    $|Section "Uninstall"
    $|  Call un.ProtonValidateUninstallDir
    $|!ifmacrodef PROTON_NSIS_HOOK_PREUNINSTALL
    $|  !insertmacro PROTON_NSIS_HOOK_PREUNINSTALL
    $|!endif
    $|  Call un.ProtonStopInstalledProcesses
    $|  Delete "$SMPROGRAMS\{'\\'}\{product}.lnk"
    $|  ; A same-named desktop shortcut may belong to another installation.
    $|  StrCpy $4 "$DESKTOP\{'\\'}\{product}.lnk"
    $|  IfFileExists "$4" 0 desktop_done
    $|  !insertmacro ComHlpr_CreateInProcInstance ${CLSID_ShellLink} ${IID_IShellLink} r0 ""
    $|  ${If} $0 P<> 0
    $|    ${IUnknown::QueryInterface} $0 '("${IID_IPersistFile}",.r1)'
    $|    ${If} $1 P<> 0
    $|      ${IPersistFile::Load} $1 '(r4,${STGM_READ}).r2'
    $|      ${If} $2 = 0
    $|        ${IShellLink::GetPath} $0 '(.r3,${NSIS_MAX_STRLEN},0,0).r2'
    $|      ${EndIf}
    $|      ${IUnknown::Release} $1 ""
    $|      ${If} $2 = 0
    $|      ${AndIf} $3 == "$INSTDIR\{'\\'}\{executable}"
    $|        Delete "$4"
    $|      ${EndIf}
    $|    ${EndIf}
    $|    ${IUnknown::Release} $0 ""
    $|  ${EndIf}
    $|desktop_done:
    $|  RMDir /r "$INSTDIR"
    $|  ${If} $ProtonPreviousAction == 1
    $|    RMDir /r "$INSTDIR.proton-previous"
    $|  ${EndIf}
    $|  Delete "$INSTDIR.proton-next.marker"
    $|  RMDir /r "$INSTDIR.proton-next"
    $|  DeleteRegKey SHCTX "\{windows_installer_quote(windows_installer_registry_key(plan))}"
    $|  DeleteRegKey SHCTX "\{windows_installer_quote(windows_uninstall_registry_key(plan))}"
  builder.write_char('\n')
  builder.write_string(windows_protocol_uninstall_script(plan, executable))
  builder <+
    $|!ifmacrodef PROTON_NSIS_HOOK_POSTUNINSTALL
    $|  !insertmacro PROTON_NSIS_HOOK_POSTUNINSTALL
    $|!endif
    $|SectionEnd
    $|
  builder.to_string()
}

///|
fn windows_uninstaller_sign_powershell_script() -> String {
  (
    #|param([Parameter(Mandatory = $true)][string]$Target)
    #|$ErrorActionPreference = "Stop"
    #|$cmd = if ($null -ne $env:PROTON_WINDOWS_SIGN_COMMAND) { $env:PROTON_WINDOWS_SIGN_COMMAND.Trim() } else { "" }
    #|$cert = if ($null -ne $env:PROTON_WINDOWS_CERTIFICATE) { $env:PROTON_WINDOWS_CERTIFICATE.Trim() } else { "" }
    #|if ($cmd -ne "" -and $cert -ne "") {
    #|  throw "set either PROTON_WINDOWS_SIGN_COMMAND or PROTON_WINDOWS_CERTIFICATE, not both"
    #|}
    #|if ($cmd -ne "") {
    #|  $quotedTarget = '"' + $Target + '"'
    #|  $invocation = if ($cmd.Contains("{file}")) {
    #|    $cmd.Replace("{file}", $quotedTarget)
    #|  } else {
    #|    "$cmd $quotedTarget"
    #|  }
    #|  $env:PROTON_WINDOWS_SIGN_TARGET = $Target
    #|  $env:PROTON_WINDOWS_SIGN_INVOCATION = $invocation
    #|  & cmd.exe /d /c "%PROTON_WINDOWS_SIGN_INVOCATION%"
    #|  if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    #|} elseif ($cert -ne "") {
    #|  $argsList = @("sign", "/fd", "SHA256", "/f", $cert)
    #|  if ($null -ne $env:PROTON_WINDOWS_CERTIFICATE_PASSWORD -and $env:PROTON_WINDOWS_CERTIFICATE_PASSWORD -ne "") {
    #|    $argsList += @("/p", $env:PROTON_WINDOWS_CERTIFICATE_PASSWORD)
    #|  }
    #|  $ts = if ($null -ne $env:PROTON_WINDOWS_TIMESTAMP_URL -and $env:PROTON_WINDOWS_TIMESTAMP_URL.Trim() -ne "") {
    #|    $env:PROTON_WINDOWS_TIMESTAMP_URL.Trim()
    #|  } else {
    #|    "http://timestamp.digicert.com"
    #|  }
    #|  if ($ts.ToLowerInvariant() -ne "none") {
    #|    $argsList += @("/tr", $ts, "/td", "SHA256")
    #|  }
    #|  $argsList += $Target
    #|  & signtool @argsList
    #|  if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    #|} else {
    #|  throw "signing requires PROTON_WINDOWS_CERTIFICATE or PROTON_WINDOWS_SIGN_COMMAND"
    #|}
    #|& signtool verify /pa /all /v $Target
    #|exit $LASTEXITCODE
    #|
  )
}

///|
/// Builds the installer from an already-staged portable directory, keeping
/// `makensis` inputs and temporary outputs inside a short temporary directory
/// so long workspace checkout paths do not exceed `MAX_PATH`.
async fn create_windows_installer(
  plan : PackageSpec,
  source : String,
  announce : Bool,
  work_dir? : String,
) -> Unit {
  validate_windows_installer_executable(plan)
  validate_windows_installer_staged_root(source)
  if plan.sign {
    ignore(windows_signing_config())
  }
  let plan = match plan.nsis_include {
    Some(include_path) => {
      let resolved = resolve_caller_path(validate_nsis_include(include_path))
      guard path_is_file(resolved) else {
        raise PackagePlanError::MissingInput(path=resolved)
      }
      PackageSpec::{ ..plan, nsis_include: Some(resolved), }
    }
    None => plan
  }
  let (dir, owns_dir) = match work_dir {
    Some(dir) => (dir, false)
    None => (@async_fs.tmpdir(prefix="p-"), true)
  }
  defer (if owns_dir { discard_tree(dir) })
  let installer = windows_installer_path(plan)
  let built = path_join(dir, "s.exe")
  let script = path_join(dir, "i.nsi")
  let uninstaller_sign_script = if plan.sign {
    let sign_script = path_join(dir, "u-sign.ps1")
    @async_fs.write_text(
      sign_script,
      windows_uninstaller_sign_powershell_script(),
      create_mode=CreateOrTruncate,
    ) catch {
      error =>
        raise WindowsPackagingError::ToolFailure(
          stage="write Windows uninstaller signing script",
          detail="\{sign_script}: \{@debug.render(Repr(error))}",
        )
    }
    Some(sign_script)
  } else {
    None
  }
  remove_tree(built)
  @async_fs.write_text(
    script,
    windows_installer_script(
      plan,
      source,
      output_file=built,
      uninstaller_sign_script?,
    ),
    create_mode=CreateOrTruncate,
  ) catch {
    error =>
      raise WindowsPackagingError::ToolFailure(
        stage="write Windows installer script",
        detail="\{script}: \{@debug.render(Repr(error))}",
      )
  }
  let output = @process.run(
    windows_installer_tool,
    ["/V2", "/INPUTCHARSET", "UTF8", "/OUTPUTCHARSET", "UTF8", script],
    stdout=Collect,
    stderr=DuplicateStdout,
  ) catch {
    _ =>
      raise WindowsPackagingError::ToolFailure(
        stage="create Windows installer",
        detail="\{windows_installer_tool} is not available; install NSIS to build the installer target",
      )
  }
  let code = output.exit_code
  guard code == 0 else {
    raise WindowsPackagingError::ToolFailure(
      stage="create Windows installer",
      detail="exit code " +
        code.to_string() +
        ": " +
        decode_windows_tool_output(output),
    )
  }
  guard path_exists(built) else {
    raise WindowsPackagingError::Verification(
      detail="installer was not produced: \{built}",
    )
  }
  if plan.sign {
    sign_windows_executable(built)
  }
  promote_windows_work_artifact(
    built,
    windows_installer_staging_path(plan),
    installer,
    is_dir=false,
  )
  if announce {
    println("Created installer: \{installer}")
  }
  ()
}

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
test "NSIS installation scopes wire permissions contexts and pages" {
  let output_path = windows_installer_quote(
    windows_installer_staging_path(package_test_spec([Nsis])),
  )
  let (current_header, current_body) = windows_installer_script(
      package_test_spec([Nsis]),
      "C:\\stage\\Demo App",
    )
    .replace_all(old=output_path, new="demo-app-setup.exe")
    .split_once("Section \"Install\"\n")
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
      #|Name "Demo App"
      #|OutFile "demo-app-setup.exe"
      #|RequestExecutionLevel user
      #|InstallDir "$LOCALAPPDATA\Demo App"
      #|InstallDirRegKey HKCU "Software\dev.proton.demo" "InstallDir"
      #|
      #|VIProductVersion "1.2.3.0"
      #|VIAddVersionKey "ProductName" "Demo App"
      #|VIAddVersionKey "FileVersion" "1.2.3"
      #|VIAddVersionKey "ProductVersion" "1.2.3"
      #|VIAddVersionKey "FileDescription" "Demo App Setup"
      #|Function .onInit
      #|  SetShellVarContext current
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
      #|  SetShellVarContext current
      #|FunctionEnd
      #|
      #|!define MUI_ABORTWARNING
      #|!insertmacro MUI_PAGE_DIRECTORY
      #|!insertmacro MUI_PAGE_INSTFILES
      #|!define MUI_FINISHPAGE_SHOWREADME
      #|!define MUI_FINISHPAGE_SHOWREADME_TEXT "Create a desktop shortcut"
      #|!define MUI_FINISHPAGE_SHOWREADME_FUNCTION CreateDesktopShortcut
      #|!insertmacro MUI_PAGE_FINISH
      #|!insertmacro MUI_UNPAGE_CONFIRM
      #|!insertmacro MUI_UNPAGE_INSTFILES
      #|!insertmacro MUI_LANGUAGE "English"
      #|
      #|
    ),
  )
  let (machine_header, machine_body) = windows_installer_script(
      package_test_spec([Nsis], nsis_install_mode=PerMachine),
      "C:\\stage\\Demo App",
    )
    .replace_all(old=output_path, new="demo-app-setup.exe")
    .split_once("Section \"Install\"\n")
    .unwrap()
  inspect(
    machine_header.to_owned(),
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
      #|Name "Demo App"
      #|OutFile "demo-app-setup.exe"
      #|RequestExecutionLevel admin
      #|InstallDir "$PROGRAMFILES64\Demo App"
      #|InstallDirRegKey HKLM "Software\dev.proton.demo" "InstallDir"
      #|
      #|VIProductVersion "1.2.3.0"
      #|VIAddVersionKey "ProductName" "Demo App"
      #|VIAddVersionKey "FileVersion" "1.2.3"
      #|VIAddVersionKey "ProductVersion" "1.2.3"
      #|VIAddVersionKey "FileDescription" "Demo App Setup"
      #|Function .onInit
      #|  SetShellVarContext all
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
      #|  SetShellVarContext all
      #|FunctionEnd
      #|
      #|!define MUI_ABORTWARNING
      #|!insertmacro MUI_PAGE_DIRECTORY
      #|!insertmacro MUI_PAGE_INSTFILES
      #|!define MUI_FINISHPAGE_SHOWREADME
      #|!define MUI_FINISHPAGE_SHOWREADME_TEXT "Create a desktop shortcut"
      #|!define MUI_FINISHPAGE_SHOWREADME_FUNCTION CreateDesktopShortcut
      #|!insertmacro MUI_PAGE_FINISH
      #|!insertmacro MUI_UNPAGE_CONFIRM
      #|!insertmacro MUI_UNPAGE_INSTFILES
      #|!insertmacro MUI_LANGUAGE "English"
      #|
      #|
    ),
  )
  assert_eq(machine_body.to_owned(), current_body.to_owned())
  let (both_header, both_body) = windows_installer_script(
      package_test_spec([Nsis], nsis_install_mode=Both),
      "C:\\stage\\Demo App",
    )
    .replace_all(old=output_path, new="demo-app-setup.exe")
    .split_once("Section \"Install\"\n")
    .unwrap()
  inspect(
    both_header.to_owned(),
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
      #|Name "Demo App"
      #|OutFile "demo-app-setup.exe"
      #|!define MULTIUSER_MUI
      #|!define MULTIUSER_EXECUTIONLEVEL Highest
      #|!define MULTIUSER_INSTALLMODE_COMMANDLINE
      #|!define MULTIUSER_USE_PROGRAMFILES64
      #|!define MULTIUSER_INSTALLMODE_INSTDIR "Demo App"
      #|!define MULTIUSER_INSTALLMODE_DEFAULT_REGISTRY_KEY "Software\dev.proton.demo"
      #|!define MULTIUSER_INSTALLMODE_DEFAULT_REGISTRY_VALUENAME "InstallDir"
      #|!define MULTIUSER_INSTALLMODE_FUNCTION ProtonRestoreInstallDir
      #|!include "MultiUser.nsh"
      #|InstallDir "placeholder\Demo App"
      #|Var ProtonInstallDirOverride
      #|
      #|Function ProtonRestoreInstallDir
      #|  ReadRegStr $0 SHCTX "Software\dev.proton.demo" "InstallDir"
      #|  ${If} $0 != ""
      #|    StrCpy $INSTDIR $0
      #|  ${EndIf}
      #|  ${If} $ProtonInstallDirOverride != "placeholder\Demo App"
      #|    StrCpy $INSTDIR $ProtonInstallDirOverride
      #|  ${EndIf}
      #|FunctionEnd
      #|
      #|VIProductVersion "1.2.3.0"
      #|VIAddVersionKey "ProductName" "Demo App"
      #|VIAddVersionKey "FileVersion" "1.2.3"
      #|VIAddVersionKey "ProductVersion" "1.2.3"
      #|VIAddVersionKey "FileDescription" "Demo App Setup"
      #|Function .onInit
      #|  StrCpy $ProtonInstallDirOverride $INSTDIR
      #|  !insertmacro MULTIUSER_INIT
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
      #|  ${If} $ProtonUpdate == "1"
      #|    ${If} $ProtonInstallDirOverride == "placeholder\Demo App"
      #|      Abort "The update installation directory is missing."
      #|    ${EndIf}
      #|    ReadRegStr $0 HKCU "Software\dev.proton.demo" "InstallDir"
      #|    ReadRegStr $1 HKLM "Software\dev.proton.demo" "InstallDir"
      #|    ${If} $0 == $ProtonInstallDirOverride
      #|    ${AndIf} $1 != $ProtonInstallDirOverride
      #|      Call MultiUser.InstallMode.CurrentUser
      #|    ${ElseIf} $1 == $ProtonInstallDirOverride
      #|    ${AndIf} $0 != $ProtonInstallDirOverride
      #|      Call MultiUser.InstallMode.AllUsers
      #|      ${If} $MultiUser.InstallMode != "AllUsers"
      #|        Abort "The update requires administrator privileges."
      #|      ${EndIf}
      #|    ${Else}
      #|      Abort "The update installation scope could not be determined."
      #|    ${EndIf}
      #|  ${EndIf}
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
      #|  !insertmacro MULTIUSER_UNINIT
      #|  ReadRegStr $0 HKCU "Software\dev.proton.demo" "InstallDir"
      #|  ${If} $0 == $INSTDIR
      #|    Call un.MultiUser.InstallMode.CurrentUser
      #|  ${Else}
      #|    ReadRegStr $0 HKLM "Software\dev.proton.demo" "InstallDir"
      #|    ${If} $0 == $INSTDIR
      #|      Call un.MultiUser.InstallMode.AllUsers
      #|    ${EndIf}
      #|  ${EndIf}
      #|FunctionEnd
      #|
      #|!define MUI_ABORTWARNING
      #|!insertmacro MULTIUSER_PAGE_INSTALLMODE
      #|!insertmacro MUI_PAGE_DIRECTORY
      #|!insertmacro MUI_PAGE_INSTFILES
      #|!define MUI_FINISHPAGE_SHOWREADME
      #|!define MUI_FINISHPAGE_SHOWREADME_TEXT "Create a desktop shortcut"
      #|!define MUI_FINISHPAGE_SHOWREADME_FUNCTION CreateDesktopShortcut
      #|!insertmacro MUI_PAGE_FINISH
      #|!insertmacro MUI_UNPAGE_CONFIRM
      #|!insertmacro MUI_UNPAGE_INSTFILES
      #|!insertmacro MUI_LANGUAGE "English"
      #|
      #|
    ),
  )
  assert_eq(
    both_body.to_owned(),
    current_body
    .to_owned()
    .replace_all(
      old="Uninstall.exe$\\\"\"",
      new="Uninstall.exe$\\\" /$MultiUser.InstallMode\"",
    ),
  )
  let (_, registration) = current_body
    .to_owned()
    .split_once("install_complete:\n")
    .unwrap()
  inspect(
    registration.to_owned(),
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
      #|; Stop only executables running inside $INSTDIR, terminating non-helper hosts
      #|; before sweeping remaining subprocesses so Chromium cannot respawn helpers.
      #|!macro ProtonStopInstalledProcesses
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
      #|!macroend
      #|
      #|Function ProtonStopInstalledProcesses
      #|  !insertmacro ProtonStopInstalledProcesses
      #|FunctionEnd
      #|
      #|Function un.ProtonStopInstalledProcesses
      #|  !insertmacro ProtonStopInstalledProcesses
      #|FunctionEnd
      #|
      #|Section "Uninstall"
      #|  Call un.ProtonStopInstalledProcesses
      #|  Delete "$SMPROGRAMS\Demo App.lnk"
      #|  ; A same-named desktop shortcut may belong to another installation.
      #|  StrCpy $4 "$DESKTOP\Demo App.lnk"
      #|  IfFileExists "$4" 0 desktop_done
      #|  !insertmacro ComHlpr_CreateInProcInstance ${CLSID_ShellLink} ${IID_IShellLink} r0 ""
      #|  ${If} $0 P<> 0
      #|    ${IUnknown::QueryInterface} $0 '("${IID_IPersistFile}",.r1)'
      #|    ${If} $1 P<> 0
      #|      ${IPersistFile::Load} $1 '(r4,${STGM_READ}).r2'
      #|      ${If} $2 = 0
      #|        ${IShellLink::GetPath} $0 '(.r3,${NSIS_MAX_STRLEN},0,0).r2'
      #|      ${EndIf}
      #|      ${IUnknown::Release} $1 ""
      #|      ${If} $2 = 0
      #|      ${AndIf} $3 == "$INSTDIR\demo-app.exe"
      #|        Delete "$4"
      #|      ${EndIf}
      #|    ${EndIf}
      #|    ${IUnknown::Release} $0 ""
      #|  ${EndIf}
      #|desktop_done:
      #|  RMDir /r "$INSTDIR"
      #|  RMDir /r "$INSTDIR.proton-previous"
      #|  RMDir /r "$INSTDIR.proton-next"
      #|  DeleteRegKey SHCTX "Software\dev.proton.demo"
      #|  DeleteRegKey SHCTX "Software\Microsoft\Windows\CurrentVersion\Uninstall\dev.proton.demo"
      #|  ReadRegStr $0 SHCTX "Software\Classes\devtoys\shell\open\command" ""
      #|  ${If} $0 == "$\"$INSTDIR\demo-app.exe$\" $\"%1$\""
      #|    DeleteRegKey SHCTX "Software\Classes\devtoys"
      #|  ${EndIf}
      #|SectionEnd
      #|
    ),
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
    script.contains("VIAddVersionKey \"ProductName\" \"开放探索\""),
  )
  assert_true(
    script.contains(
      "VIAddVersionKey \"LegalCopyright\" \"© 2026 开放探索\"",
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
}

///|
#cfg(target="native")
async test "makensis compiles generated UTF-8 scripts with non-ASCII metadata without warnings" {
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
  ensure_dir(stage)
  ensure_dir(out)
  write_text(path_join(stage, "app.exe"), "stub")
  let spec = PackageSpec(
    path_join(stage, "app.exe"),
    "开放探索",
    "com.example.open-seek",
    "1.0.0",
    [Nsis],
    out,
    copyright="© 2026 开放探索",
  )
  if @path.sep == '\\' {
    create_windows_installer(spec, stage, false)
    assert_true(path_is_file(windows_installer_path(spec)))
    return
  }
  let raw_script = windows_installer_script(spec, stage).replace(
    old="File /r \"\{windows_installer_quote(stage)}\\*.*\"",
    new="File /r \"\{windows_installer_quote(stage)}/*\"",
  )
  let script_path = windows_installer_script_path(spec)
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
  let binary = @async_fs.read_binary(windows_installer_staging_path(spec))
  // UTF-16LE encoding of "开放探索": U+5F00 U+653E U+63A2 U+7D22
  assert_true(binary.find(b"\x00\x5f\x3e\x65\xa2\x63\x22\x7d") is Some(_))
}

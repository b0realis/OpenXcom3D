; Per-user installer. The profile belongs to the player and is never uninstalled.
Unicode true
RequestExecutionLevel user
SetCompressor /SOLID lzma
Name "OpenXcom3D ${VERSION}"
OutFile "${OUTPUT}"
!include "MUI2.nsh"
!include "FileFunc.nsh"
!include "x64.nsh"
!define MUI_ICON "${ROOT}\openxcom3d.ico"
!define MUI_UNICON "${ROOT}\openxcom3d.ico"
!define APP "$LOCALAPPDATA\Programs\OpenXcom3D"
!define MENU "$SMPROGRAMS\OpenXcom3D"
!define PROFILE "$DOCUMENTS\OpenXcom3D"
!define KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\OpenXcom3D"
!define SHORTCUT "$DESKTOP\OpenXcom3D.lnk"

Var source
Var sourceBox
Var makeDesktop
Var desktopBox

Page custom OptionsPage ReadOptions
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"

Function .onInit
  ${IfNot} ${RunningX64}
    MessageBox MB_ICONSTOP "OpenXcom3D requires 64-bit Windows." /SD IDOK
    Abort
  ${EndIf}
  ; Fixed path even in silent mode. Never install on top of a portable copy.
  StrCpy $INSTDIR "${APP}"
  StrCpy $makeDesktop ${BST_UNCHECKED}
  ReadRegDWORD $0 HKCU "${KEY}" "DesktopShortcut"
  ${If} $0 == 1
  ${AndIf} ${FileExists} "${SHORTCUT}"
    StrCpy $makeDesktop ${BST_CHECKED}
  ${EndIf}
  ${GetParameters} $0
  ${GetOptions} $0 "/IMPORT=" $source
  ClearErrors
FunctionEnd

Function Browse
  nsDialogs::SelectFolderDialog "Select the old folder containing play.bat and user" ""
  Pop $0
  ${If} $0 != error
    ${NSD_SetText} $sourceBox "$0"
  ${EndIf}
FunctionEnd

Function OptionsPage
  !insertmacro MUI_HEADER_TEXT "OpenXcom3D ${VERSION}" "Install for your Windows account. Close the game first."
  nsDialogs::Create 1018
  Pop $0
  ${NSD_CreateLabel} 0 0 100% 30u "Updates and uninstall keep your campaigns, mods and settings in$\r$\n${PROFILE}"
  Pop $0
  ${NSD_CreateLabel} 0 32u 100% 14u "Import a portable copy (optional)"
  Pop $0
  ${NSD_CreateDirRequest} 0 49u 77% 13u "$source"
  Pop $sourceBox
  ${NSD_CreateBrowseButton} 79% 49u 21% 13u "Browse..."
  Pop $0
  ${NSD_OnClick} $0 Browse
  ${NSD_CreateLabel} 0 69u 100% 40u "Select the old folder containing play.bat to copy missing saves and third-party mods. Setup skips existing files and leaves your old copy intact. Supply your own UFO or TFTD game data."
  Pop $0
  ${NSD_CreateCheckbox} 0 118u 100% 14u "Create a desktop shortcut"
  Pop $desktopBox
  ${NSD_SetState} $desktopBox $makeDesktop
  nsDialogs::Show
FunctionEnd

Function ReadOptions
  ${NSD_GetText} $sourceBox $source
  ${NSD_GetState} $desktopBox $makeDesktop
  Call ValidateSource
FunctionEnd

Function ValidateSource
  ${If} $source != ""
    ${IfNot} ${FileExists} "$source\play.bat"
    ${OrIfNot} ${FileExists} "$source\user\*.*"
    ${OrIf} ${FileExists} "$source\installed.flag"
      MessageBox MB_ICONEXCLAMATION "Select an extracted OpenXcom3D ZIP folder with play.bat and user, or leave the field empty." /SD IDOK
      Abort
    ${EndIf}
  ${EndIf}
FunctionEnd

; A campaign can have any mod ID. Only take save files directly inside it.
; Skip linked directories, including Steam game junctions. Never merge mod trees.
Function ImportProfile
  StrCpy $source "$source\user"
  FindFirst $0 $1 "$source\*"
  ${While} $1 != ""
    ${If} $1 != "."
    ${AndIf} $1 != ".."
    ${AndIf} $1 != "mods"
    ${AndIf} $1 != "UFO"
    ${AndIf} $1 != "TFTD"
      ${GetFileAttributes} "$source\$1" "REPARSE_POINT" $2
      ${GetFileAttributes} "${PROFILE}\$1" "REPARSE_POINT" $3
      ${If} $2 == 0
      ${AndIf} $3 != 1
        ${If} ${FileExists} "$source\$1\*.sav"
        ${OrIf} ${FileExists} "$source\$1\*.asav"
          nsExec::ExecToLog '"$SYSDIR\robocopy.exe" "$source\$1" "${PROFILE}\$1" *.sav *.asav /XC /XN /XO /XJ /R:0 /W:0 /NP /NJH /NJS'
          Call CheckCopy
        ${EndIf}
      ${EndIf}
    ${EndIf}
    FindNext $0 $1
  ${EndWhile}
  FindClose $0
  ${GetFileAttributes} "$source\mods" "REPARSE_POINT" $2
  ${GetFileAttributes} "${PROFILE}\mods" "REPARSE_POINT" $3
  ${If} $2 != 0
  ${OrIf} $3 == 1
    Return
  ${EndIf}
  FindFirst $0 $1 "$source\mods\*"
  ${While} $1 != ""
    ${If} $1 != "."
    ${AndIf} $1 != ".."
    ${AndIf} $1 != "OpenXcom3D"
    ${AndIfNot} ${FileExists} "${PROFILE}\mods\$1"
      ${GetFileAttributes} "$source\mods\$1" "REPARSE_POINT" $2
      ${If} $2 == 0
        ${If} ${FileExists} "$source\mods\$1\metadata.yml"
          nsExec::ExecToLog '"$SYSDIR\robocopy.exe" "$source\mods\$1" "${PROFILE}\mods\$1" /E /XJ /R:0 /W:0 /NP /NJH /NJS'
          Call CheckCopy
        ${Else}
          ${GetFileExt} "$1" $2
          ${If} $2 == "zip"
          ${AndIf} $1 != "OpenXcom3D.zip"
            System::Call 'kernel32::CopyFileW(w "$source\mods\$1", w "${PROFILE}\mods\$1", i 1)i.r2'
            StrCmp $2 1 +2
              Call ImportError
          ${EndIf}
        ${EndIf}
      ${EndIf}
    ${EndIf}
    FindNext $0 $1
  ${EndWhile}
  FindClose $0
FunctionEnd

Function CheckCopy
  Pop $2
  ${If} $2 == "error"
  ${OrIf} $2 == "timeout"
  ${OrIf} $2 >= 8
    Call ImportError
  ${EndIf}
FunctionEnd

Function ImportError
  MessageBox MB_ICONEXCLAMATION "Installed, but the import could not finish. Check $1 in your new profile. Your original files are safe." /SD IDOK
  SetErrorLevel 2
  Quit
FunctionEnd

Section "OpenXcom3D"
  Call ValidateSource
  ${If} $DOCUMENTS == ""
    Abort "Cannot locate your Documents folder."
  ${EndIf}
  ClearErrors
  CreateDirectory "${PROFILE}\mods"
  IfErrors 0 +2
    Abort "Cannot create your profile in Documents."
  ; Ask the previous release to remove its own files, including retired DLLs and rules.
  ${If} ${FileExists} "$INSTDIR\installed.flag"
    ReadRegStr $0 HKCU "${KEY}" "InstallLocation"
    StrCmp $0 "$INSTDIR" 0 conflict
    ExecWait '"$INSTDIR\Uninstall.exe" /S _?=$INSTDIR' $0
    IfErrors conflict
    StrCmp $0 0 install
  ${ElseIfNot} ${FileExists} "$INSTDIR\*.*"
    Goto install
  ${EndIf}
  conflict:
    MessageBox MB_ICONSTOP "Close OpenXcom3D and check the installation folder before retrying.$\r$\n$INSTDIR" /SD IDOK
    Abort
  install:
  SetOutPath "$INSTDIR"
  File /r "${ROOT}\*"
  WriteUninstaller "$INSTDIR\Uninstall.exe"
  WriteRegStr HKCU "${KEY}" "DisplayName" "OpenXcom3D"
  WriteRegStr HKCU "${KEY}" "DisplayVersion" "${VERSION}"
  WriteRegStr HKCU "${KEY}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKCU "${KEY}" "DisplayIcon" "$INSTDIR\openxcom3d.ico"
  WriteRegStr HKCU "${KEY}" "UninstallString" '"$INSTDIR\Uninstall.exe"'
  WriteRegDWORD HKCU "${KEY}" "NoModify" 1
  WriteRegDWORD HKCU "${KEY}" "NoRepair" 1
  CreateDirectory "${MENU}"
  CreateShortcut "${MENU}\OpenXcom3D.lnk" "$INSTDIR\play.bat" "" "$INSTDIR\openxcom3d.ico"
  CreateShortcut "${MENU}\Play TWoTS.lnk" "$INSTDIR\Play-TWoTS.bat" "" "$INSTDIR\openxcom3d.ico"
  CreateShortcut "${MENU}\Open Mods Folder.lnk" "${PROFILE}\mods"
  ${If} $makeDesktop == ${BST_CHECKED}
  ${AndIfNot} ${FileExists} "${SHORTCUT}"
    CreateShortcut "${SHORTCUT}" "$INSTDIR\play.bat" "" "$INSTDIR\openxcom3d.ico"
    WriteRegDWORD HKCU "${KEY}" "DesktopShortcut" 1
  ${EndIf}
  ${If} $source != ""
    Call ImportProfile
  ${EndIf}
SectionEnd

Section "Uninstall"
  StrCmp $INSTDIR "${APP}" 0 blocked
  IfFileExists "$INSTDIR\installed.flag" 0 blocked
  ; An active game holds the executable open. Fail before removing any files.
  ClearErrors
  Delete "$INSTDIR\bin\openxcom.exe"
  IfErrors blocked
  !include "${CLEANUP}"
  ReadRegDWORD $0 HKCU "${KEY}" "DesktopShortcut"
  ${If} $0 == 1
    Delete "${SHORTCUT}"
  ${EndIf}
  Delete "${MENU}\OpenXcom3D.lnk"
  Delete "${MENU}\Play TWoTS.lnk"
  Delete "${MENU}\Open Mods Folder.lnk"
  RMDir "${MENU}"
  DeleteRegKey HKCU "${KEY}"
  Delete "$INSTDIR\Uninstall.exe"
  RMDir "$INSTDIR"
  Goto done
  blocked:
    MessageBox MB_ICONSTOP "Close the game and run Uninstall from the installed copy." /SD IDOK
    Abort
  done:
SectionEnd

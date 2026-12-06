; Fjordpulse - Windows installer (NSIS 3)
; Copyright (c) 2026 Jonas Olsen-Sund (LastJaegerVA). MIT License.
;
; Build: ./build.sh   (or: makensis /INPUTCHARSET UTF8 /DVERSION=1.0.0 installer/fjordpulse.nsi)
;
; Installs for all users in Program Files. The overlay runs with admin rights (Windows only lets
; admin programs read frame timing), so its files must live where normal programs can't change them.

Unicode true
SetCompressor /SOLID lzma
ManifestDPIAware true

!ifndef VERSION
  !define VERSION "0.0.0"
!endif
!define APPNAME "Fjordpulse"
!define PUBLISHER "LastJaegerVA"
!define APPEXE "Fjordpulse.exe"
!define OVEXE "Fjordpulse Overlay.exe"
!define TASKNAME "Fjordpulse Overlay"
!define UNINSTKEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\${APPNAME}"
!define SRC "..\dist\win-unpacked"
!define NATIVE "..\dist\native"

Name "${APPNAME}"
OutFile "..\dist\Fjordpulse-Windows-Setup-${VERSION}.exe"
InstallDir "$PROGRAMFILES64\${APPNAME}"
InstallDirRegKey HKLM "Software\${APPNAME}" "InstallDir"
RequestExecutionLevel admin
BrandingText "${APPNAME} ${VERSION}"

VIProductVersion "${VERSION}.0"
VIAddVersionKey /LANG=1033 "ProductName" "${APPNAME}"
VIAddVersionKey /LANG=1033 "CompanyName" "${PUBLISHER}"
VIAddVersionKey /LANG=1033 "FileDescription" "${APPNAME} Setup"
VIAddVersionKey /LANG=1033 "FileVersion" "${VERSION}"
VIAddVersionKey /LANG=1033 "ProductVersion" "${VERSION}"
VIAddVersionKey /LANG=1033 "LegalCopyright" "© 2026 Jonas Olsen-Sund (${PUBLISHER})"

!include "MUI2.nsh"
!include "FileFunc.nsh"
!include "x64.nsh"
!include "LogicLib.nsh"

!define MUI_ICON "fjordpulse.ico"
!define MUI_UNICON "fjordpulse.ico"
!define MUI_WELCOMEFINISHPAGE_BITMAP "welcome.bmp"
!define MUI_UNWELCOMEFINISHPAGE_BITMAP "welcome.bmp"
!define MUI_HEADERIMAGE
!define MUI_HEADERIMAGE_RIGHT
!define MUI_HEADERIMAGE_BITMAP "header.bmp"
!define MUI_ABORTWARNING
!define MUI_COMPONENTSPAGE_NODESC

!define MUI_WELCOMEPAGE_TITLE "$(WelcomeTitle)"
!define MUI_WELCOMEPAGE_TEXT "$(WelcomeText)"
!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_LICENSE "..\LICENSE"
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_COMPONENTS
!insertmacro MUI_PAGE_INSTFILES
!define MUI_FINISHPAGE_RUN
!define MUI_FINISHPAGE_RUN_TEXT "$(RunApp)"
!define MUI_FINISHPAGE_RUN_FUNCTION RunApp
!insertmacro MUI_PAGE_FINISH

!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES

!insertmacro MUI_LANGUAGE "English"
!insertmacro MUI_LANGUAGE "Norwegian"

LangString WelcomeTitle ${LANG_ENGLISH} "Welcome to Fjordpulse"
LangString WelcomeTitle ${LANG_NORWEGIAN} "Velkommen til Fjordpulse"
LangString WelcomeText ${LANG_ENGLISH} "Fjordpulse shows FPS, frame times and hardware stats on top of your games, without hooking into them.$\r$\n$\r$\nIt has two parts: a small overlay that runs in the background, and the Fjordpulse app where you choose what it shows and where. You can close the app; the overlay keeps working.$\r$\n$\r$\nClick Next to continue."
LangString WelcomeText ${LANG_NORWEGIAN} "Fjordpulse viser FPS, bildetider og maskinvareverdier oppå spillene dine, uten å koble seg inn i dem.$\r$\n$\r$\nDen har to deler: et lite overlay som kjører i bakgrunnen, og Fjordpulse-appen der du velger hva som vises og hvor. Du kan lukke appen; overlayet fortsetter å virke.$\r$\n$\r$\nKlikk Neste for å fortsette."
LangString SecApp ${LANG_ENGLISH} "Fjordpulse (required)"
LangString SecApp ${LANG_NORWEGIAN} "Fjordpulse (påkrevd)"
LangString SecDesktop ${LANG_ENGLISH} "Desktop shortcut"
LangString SecDesktop ${LANG_NORWEGIAN} "Snarvei på skrivebordet"
LangString SecAutostart ${LANG_ENGLISH} "Start the overlay with Windows"
LangString SecAutostart ${LANG_NORWEGIAN} "Start overlayet med Windows"
LangString RunApp ${LANG_ENGLISH} "Open Fjordpulse"
LangString RunApp ${LANG_NORWEGIAN} "Åpne Fjordpulse"
LangString Need64 ${LANG_ENGLISH} "Fjordpulse needs 64-bit Windows 10 or 11."
LangString Need64 ${LANG_NORWEGIAN} "Fjordpulse trenger 64-biters Windows 10 eller 11."

Function .onInit
  ${IfNot} ${RunningX64}
    MessageBox MB_ICONSTOP "$(Need64)"
    Abort
  ${EndIf}
  SetRegView 64
  !insertmacro MUI_LANGDLL_DISPLAY
FunctionEnd

Function CloseRunning
  ; close running copies so files can be replaced when updating
  nsExec::Exec 'taskkill /IM "${OVEXE}" /F'
  nsExec::Exec 'taskkill /IM "${APPEXE}" /F /T'
  Sleep 500
FunctionEnd

Function un.CloseRunning
  nsExec::Exec 'taskkill /IM "${OVEXE}" /F'
  nsExec::Exec 'taskkill /IM "${APPEXE}" /F'
  Sleep 500
FunctionEnd

; Open the app as the signed-in user (not as admin) through Explorer.
Function RunApp
  Exec '"$WINDIR\explorer.exe" "$INSTDIR\${APPEXE}"'
FunctionEnd

Section "$(SecApp)" SecMain
  SectionIn RO
  Call CloseRunning
  SetOutPath "$INSTDIR"
  ; clear out files from an older version first
  RMDir /r "$INSTDIR\resources"
  RMDir /r "$INSTDIR\locales"
  File /r "${SRC}\*.*"
  File "${NATIVE}\${OVEXE}"
  File "${NATIVE}\fjordpulse-ctl.exe"
  File "/oname=$INSTDIR\LICENSE.txt" "..\LICENSE"
  File "/oname=$INSTDIR\THIRD_PARTY_NOTICES.txt" "..\THIRD_PARTY_NOTICES.md"
  WriteUninstaller "$INSTDIR\Uninstall Fjordpulse.exe"

  CreateShortCut "$SMPROGRAMS\${APPNAME}.lnk" "$INSTDIR\${APPEXE}" "" "$INSTDIR\${APPEXE}" 0

  WriteRegStr HKLM "Software\${APPNAME}" "InstallDir" "$INSTDIR"
  WriteRegStr HKLM "${UNINSTKEY}" "DisplayName" "${APPNAME}"
  WriteRegStr HKLM "${UNINSTKEY}" "DisplayVersion" "${VERSION}"
  WriteRegStr HKLM "${UNINSTKEY}" "Publisher" "${PUBLISHER}"
  WriteRegStr HKLM "${UNINSTKEY}" "DisplayIcon" "$INSTDIR\${APPEXE}"
  WriteRegStr HKLM "${UNINSTKEY}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKLM "${UNINSTKEY}" "URLInfoAbout" "https://github.com/LastJaegerVA/fjordpulse"
  WriteRegStr HKLM "${UNINSTKEY}" "UninstallString" '"$INSTDIR\Uninstall Fjordpulse.exe"'
  WriteRegStr HKLM "${UNINSTKEY}" "QuietUninstallString" '"$INSTDIR\Uninstall Fjordpulse.exe" /S'
  WriteRegDWORD HKLM "${UNINSTKEY}" "NoModify" 1
  WriteRegDWORD HKLM "${UNINSTKEY}" "NoRepair" 1
  ${GetSize} "$INSTDIR" "/S=0K" $0 $1 $2
  IntFmt $0 "0x%08X" $0
  WriteRegDWORD HKLM "${UNINSTKEY}" "EstimatedSize" "$0"
SectionEnd

Section "$(SecDesktop)" SecDesk
  CreateShortCut "$DESKTOP\${APPNAME}.lnk" "$INSTDIR\${APPEXE}" "" "$INSTDIR\${APPEXE}" 0
SectionEnd

; The overlay applies "start with Windows" itself (it creates the scheduled task with admin rights).
; Here we start it once with the --autostart flag, which turns the setting on.
Section "$(SecAutostart)" SecAuto
  Exec '"$INSTDIR\${OVEXE}" --autostart'
SectionEnd

Section "Uninstall"
  SetRegView 64
  Call un.CloseRunning
  nsExec::Exec 'schtasks.exe /Delete /F /TN "${TASKNAME}"'
  ; only remove the whole folder when it is Fjordpulse's own folder
  ${GetFileName} "$INSTDIR" $0
  ${If} $0 == "Fjordpulse"
    RMDir /r "$INSTDIR"
  ${Else}
    Delete "$INSTDIR\${APPEXE}"
    Delete "$INSTDIR\${OVEXE}"
    Delete "$INSTDIR\fjordpulse-ctl.exe"
    Delete "$INSTDIR\Uninstall Fjordpulse.exe"
  ${EndIf}
  Delete "$SMPROGRAMS\${APPNAME}.lnk"
  Delete "$DESKTOP\${APPNAME}.lnk"
  DeleteRegKey HKLM "${UNINSTKEY}"
  DeleteRegKey HKLM "Software\${APPNAME}"
  ; Your settings and benchmarks are kept (AppData\Roaming\Fjordpulse and Documents\Fjordpulse).
SectionEnd

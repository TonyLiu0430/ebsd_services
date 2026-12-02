; -*- coding: utf-8 -*-
Unicode true
!include "MUI2.nsh"
!include "FileFunc.nsh"
!include "LogicLib.nsh"
!include "x64.nsh"
!include "WinVer.nsh"

!ifndef PAYLOAD
  !error "Specify /DPAYLOAD=<staged application directory>"
!endif
!ifndef OUTPUT
  !error "Specify /DOUTPUT=<setup.exe>"
!endif
!ifndef DELETE_MANIFEST
  !error "Specify /DDELETE_MANIFEST=<generated uninstall include>"
!endif
!ifndef APP_VERSION
  !error "Specify /DAPP_VERSION=YYYY.MM.DD.BUILD"
!endif

Name "EBSD Studio"
OutFile "${OUTPUT}"
RequestExecutionLevel user
InstallDir "$LOCALAPPDATA\Programs\EBSD Studio"
SetCompressor /SOLID zlib
SetDatablockOptimize on
ShowInstDetails show
ShowUninstDetails show
VIProductVersion "${APP_VERSION}"
VIAddVersionKey /LANG=1033 "ProductName" "EBSD Studio"
VIAddVersionKey /LANG=1033 "FileDescription" "EBSD Studio offline Windows installer"
VIAddVersionKey /LANG=1033 "FileVersion" "${APP_VERSION}"
VIAddVersionKey /LANG=1033 "LegalCopyright" "EBSD Studio contributors; third-party notices included"

Var UninstallKey
!define MUI_ABORTWARNING
!define MUI_WELCOMEPAGE_TEXT "Install EBSD Studio with its complete offline runtime.$\r$\n$\r$\nPython, Node, Qt WebEngine and the analysis libraries are included. Docker and additional runtime installations are not required.$\r$\n$\r$\nYour local library is stored separately from the application and is kept when uninstalling."
!define MUI_FINISHPAGE_RUN "$INSTDIR\EBSD Studio.exe"
!define MUI_FINISHPAGE_RUN_TEXT "Open EBSD Studio"
!insertmacro MUI_PAGE_WELCOME
!define MUI_PAGE_CUSTOMFUNCTION_LEAVE ValidateDirectory
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"
!insertmacro MUI_LANGUAGE "TradChinese"

Function .onInit
  ${IfNot} ${RunningX64}
    MessageBox MB_ICONSTOP "EBSD Studio requires 64-bit Windows."
    SetErrorLevel 1
    Quit
  ${EndIf}
  ${IfNot} ${AtLeastWin10}
    MessageBox MB_ICONSTOP "EBSD Studio requires Windows 10 or newer."
    SetErrorLevel 1
    Quit
  ${EndIf}
  SetRegView 64
  SetShellVarContext current
  StrCpy $UninstallKey "Software\Microsoft\Windows\CurrentVersion\Uninstall\EBSDStudio"
FunctionEnd

Function ValidateDirectory
  StrLen $R0 "$INSTDIR"
  IntOp $R0 $R0 + ${MAX_PAYLOAD_PATH}
  ${If} $R0 >= 260
    Abort "The installation path is too long for the bundled Windows runtime. Choose a shorter directory."
  ${EndIf}
  ${If} $INSTDIR == ""
    Abort "Choose an application directory."
  ${EndIf}
  ${GetRoot} "$INSTDIR" $R0
  ${If} $INSTDIR == $R0
  ${OrIf} $INSTDIR == "$R0\"
  ${OrIf} $INSTDIR == "$LOCALAPPDATA"
  ${OrIf} $INSTDIR == "$PROGRAMFILES64"
  ${OrIf} $INSTDIR == "$WINDIR"
    Abort "Choose a dedicated EBSD Studio subdirectory."
  ${EndIf}
  FindFirst $R1 $R2 "$INSTDIR\*"
  directory_scan:
    ${If} $R2 == ""
      FindClose $R1
      Goto directory_ok
    ${EndIf}
    ${If} $R2 == "."
    ${OrIf} $R2 == ".."
      FindNext $R1 $R2
      Goto directory_scan
    ${EndIf}
  FindClose $R1
  ReadINIStr $R0 "$INSTDIR\ebsd-package.ini" "Product" "Id"
  ${If} $R0 != "EBSD-Studio-Desktop-7B592E71"
    Abort "The selected directory is not empty. Choose a dedicated EBSD Studio directory."
  ${EndIf}
  directory_ok:
FunctionEnd

Section "EBSD Studio" SEC_APP
  Call ValidateDirectory
  SetOutPath "$INSTDIR"
  SetOverwrite on
  ClearErrors
  File /r "${PAYLOAD}\*.*"
  ${If} ${Errors}
    Abort "Some application files could not be installed. Check free space and choose a shorter directory."
  ${EndIf}
  WriteUninstaller "$INSTDIR\Uninstall.exe"
  WriteRegStr HKCU "$UninstallKey" "DisplayName" "EBSD Studio"
  WriteRegStr HKCU "$UninstallKey" "DisplayVersion" "${APP_VERSION}"
  WriteRegStr HKCU "$UninstallKey" "Publisher" "EBSD"
  WriteRegStr HKCU "$UninstallKey" "InstallLocation" "$INSTDIR"
  WriteRegStr HKCU "$UninstallKey" "DisplayIcon" "$INSTDIR\EBSD Studio.exe"
  WriteRegStr HKCU "$UninstallKey" "UninstallString" '$\"$INSTDIR\Uninstall.exe$\"'
  WriteRegStr HKCU "$UninstallKey" "QuietUninstallString" '$\"$INSTDIR\Uninstall.exe$\" /S'
  WriteRegDWORD HKCU "$UninstallKey" "NoModify" 1
  WriteRegDWORD HKCU "$UninstallKey" "NoRepair" 1
  CreateDirectory "$SMPROGRAMS\EBSD Studio"
  CreateShortcut "$SMPROGRAMS\EBSD Studio\EBSD Studio.lnk" "$INSTDIR\EBSD Studio.exe"
  CreateShortcut "$SMPROGRAMS\EBSD Studio\Uninstall.lnk" "$INSTDIR\Uninstall.exe"
SectionEnd

Section "Uninstall"
  SetRegView 64
  SetShellVarContext current
  ReadINIStr $R0 "$INSTDIR\ebsd-package.ini" "Product" "Id"
  ${If} $R0 != "EBSD-Studio-Desktop-7B592E71"
    Abort "The application directory marker is missing. No files were removed."
  ${EndIf}
  StrCpy $UninstallKey "Software\Microsoft\Windows\CurrentVersion\Uninstall\EBSDStudio"
  Delete "$SMPROGRAMS\EBSD Studio\EBSD Studio.lnk"
  Delete "$SMPROGRAMS\EBSD Studio\Uninstall.lnk"
  RMDir "$SMPROGRAMS\EBSD Studio"
  ; Only known packaged files are deleted. Never recursively remove a
  ; user-selected directory or the separately stored local database.
  !include "${DELETE_MANIFEST}"
  Delete "$INSTDIR\Uninstall.exe"
  DeleteRegKey HKCU "$UninstallKey"
  RMDir "$INSTDIR"
SectionEnd

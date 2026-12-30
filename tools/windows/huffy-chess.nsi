Unicode true
Name "Huffy Chess"
OutFile "HuffyChess-0.1.1-win64-installer.exe"
InstallDir "$PROGRAMFILES64\Huffy Chess"
RequestExecutionLevel admin
!include "MUI2.nsh"

!define MUI_ICON "huffy-chess.ico"
!define MUI_UNICON "huffy-chess.ico"

!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!define MUI_FINISHPAGE_RUN "$INSTDIR\huffy-chess.exe"
!insertmacro MUI_PAGE_FINISH

!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES

!insertmacro MUI_LANGUAGE "English"

Section "Install"
  SetOutPath "$INSTDIR"
  File "huffy-chess.exe"
  File "SDL2.dll"
  File "SDL2_ttf.dll"
  File "SDL2_mixer.dll"
  File "huffy.png"
  SetOutPath "$INSTDIR\assets\pieces\cburnett"
  File /r "assets\pieces\cburnett\*.svg"
  SetOutPath "$INSTDIR\assets\sounds"
  File /r "assets\sounds\*.mp3"
  SetOutPath "$INSTDIR"

  CreateDirectory "$SMPROGRAMS\Huffy Chess"
  CreateShortCut "$SMPROGRAMS\Huffy Chess\Huffy Chess.lnk" "$INSTDIR\huffy-chess.exe"
  CreateShortCut "$SMPROGRAMS\Huffy Chess\Uninstall.lnk" "$INSTDIR\Uninstall.exe"
  IfSilent noDesktopShortcut 0
  MessageBox MB_YESNO|MB_ICONQUESTION "Create a desktop shortcut for Huffy Chess?" IDNO noDesktopShortcut
  CreateShortCut "$DESKTOP\Huffy Chess.lnk" "$INSTDIR\huffy-chess.exe"
  noDesktopShortcut:

  WriteUninstaller "$INSTDIR\Uninstall.exe"
  WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\HuffyChess" "DisplayName" "Huffy Chess"
  WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\HuffyChess" "UninstallString" "$INSTDIR\Uninstall.exe"
  WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\HuffyChess" "DisplayIcon" "$INSTDIR\huffy-chess.exe"
  WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\HuffyChess" "DisplayVersion" "0.1.1"
  WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\HuffyChess" "Publisher" "Huffy Chess"
SectionEnd

Section "Uninstall"
  Delete "$INSTDIR\huffy-chess.exe"
  Delete "$INSTDIR\SDL2.dll"
  Delete "$INSTDIR\SDL2_ttf.dll"
  Delete "$INSTDIR\SDL2_mixer.dll"
  Delete "$INSTDIR\huffy.png"
  Delete "$INSTDIR\Uninstall.exe"
  RMDir /r "$INSTDIR\assets"
  RMDir "$INSTDIR"
  Delete "$SMPROGRAMS\Huffy Chess\Huffy Chess.lnk"
  Delete "$SMPROGRAMS\Huffy Chess\Uninstall.lnk"
  RMDir "$SMPROGRAMS\Huffy Chess"
  Delete "$DESKTOP\Huffy Chess.lnk"
  DeleteRegKey HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\HuffyChess"
SectionEnd

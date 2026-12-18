; Quidcoin Wallet installer (per user, no admin needed).
; Under development. Built with AI assistance. No guarantees.
Unicode true
!include "MUI2.nsh"
Name "Quidcoin Wallet"
OutFile "Quidcoin-Wallet-Setup.exe"
InstallDir "$LOCALAPPDATA\Programs\Quidcoin Wallet"
RequestExecutionLevel user
SetCompressor /SOLID lzma
VIProductVersion "0.5.0.0"
VIAddVersionKey "ProductName" "Quidcoin Wallet"
VIAddVersionKey "FileDescription" "Quidcoin Wallet setup"
VIAddVersionKey "FileVersion" "0.5.0"
VIAddVersionKey "LegalCopyright" "MIT licence, the Quidcoin developers"
!define MUI_ICON "quidcoin.ico"
!define MUI_UNICON "quidcoin.ico"
!define MUI_WELCOMEPAGE_TITLE "Quidcoin Wallet"
!define MUI_WELCOMEPAGE_TEXT "Under development. Built with AI assistance. No guarantees.$\r$\n$\r$\nThis installs the Quidcoin wallet with its own Tor. It runs a full Quidcoin node on this computer and connects over Tor (you can choose clearnet in File > Network and sharing).$\r$\n$\r$\nYour wallet and keys stay on this computer, in %APPDATA%\Quidcoin-Wallet. Back them up. Nobody can recover lost keys."
!define MUI_FINISHPAGE_RUN "$INSTDIR\Quidcoin Wallet.exe"
!define MUI_FINISHPAGE_RUN_TEXT "Start Quidcoin Wallet"
!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_LICENSE "COPYING.txt"
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"

Section "Install"
  SetOutPath "$INSTDIR"
  File "Quidcoin Wallet.exe"
  File "quidcoin-qt.exe"
  File "quidcoin-cli.exe"
  File "README.txt"
  File "How-to-use-new-features.txt"
  File "COPYING.txt"
  SetOutPath "$INSTDIR\tor"
  File /r "tor\*.*"
  SetOutPath "$INSTDIR\tools"
  File "tools\node-setup.ps1"
  File "tools\copy-my-node-address.ps1"
  File "tools\add-a-node.ps1"
  SetOutPath "$INSTDIR\licences"
  File /r "licences\*.*"
  SetOutPath "$INSTDIR"
  WriteUninstaller "$INSTDIR\Uninstall.exe"
  CreateDirectory "$SMPROGRAMS\Quidcoin Wallet"
  CreateShortcut "$SMPROGRAMS\Quidcoin Wallet\Quidcoin Wallet.lnk" "$INSTDIR\Quidcoin Wallet.exe"
  CreateShortcut "$SMPROGRAMS\Quidcoin Wallet\Copy my node address.lnk" "powershell.exe" '-NoProfile -ExecutionPolicy Bypass -WindowStyle Hidden -File "$INSTDIR\tools\copy-my-node-address.ps1"' "$INSTDIR\Quidcoin Wallet.exe"
  CreateShortcut "$SMPROGRAMS\Quidcoin Wallet\Add a Quidcoin node.lnk" "powershell.exe" '-NoProfile -ExecutionPolicy Bypass -WindowStyle Hidden -File "$INSTDIR\tools\add-a-node.ps1"' "$INSTDIR\Quidcoin Wallet.exe"
  CreateShortcut "$SMPROGRAMS\Quidcoin Wallet\Uninstall.lnk" "$INSTDIR\Uninstall.exe"
  CreateShortcut "$DESKTOP\Quidcoin Wallet.lnk" "$INSTDIR\Quidcoin Wallet.exe"
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\QuidcoinWallet" "DisplayName" "Quidcoin Wallet"
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\QuidcoinWallet" "DisplayIcon" "$INSTDIR\Quidcoin Wallet.exe"
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\QuidcoinWallet" "UninstallString" '"$INSTDIR\Uninstall.exe"'
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\QuidcoinWallet" "DisplayVersion" "0.5.0"
  WriteRegDWORD HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\QuidcoinWallet" "NoModify" 1
  WriteRegDWORD HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\QuidcoinWallet" "NoRepair" 1
SectionEnd

Section "Uninstall"
  ; Program files only. Your wallets and the chain in %APPDATA%\Quidcoin-Wallet are KEPT.
  Delete "$INSTDIR\Quidcoin Wallet.exe"
  Delete "$INSTDIR\quidcoin-qt.exe"
  Delete "$INSTDIR\quidcoin-cli.exe"
  Delete "$INSTDIR\README.txt"
  Delete "$INSTDIR\How-to-use-new-features.txt"
  Delete "$INSTDIR\COPYING.txt"
  Delete "$INSTDIR\Uninstall.exe"
  RMDir /r "$INSTDIR\tor"
  RMDir /r "$INSTDIR\licences"
  RMDir /r "$INSTDIR\tools"
  RMDir "$INSTDIR"
  Delete "$SMPROGRAMS\Quidcoin Wallet\Quidcoin Wallet.lnk"
  Delete "$SMPROGRAMS\Quidcoin Wallet\Uninstall.lnk"
  Delete "$SMPROGRAMS\Quidcoin Wallet\Copy my node address.lnk"
  Delete "$SMPROGRAMS\Quidcoin Wallet\Add a Quidcoin node.lnk"
  RMDir "$SMPROGRAMS\Quidcoin Wallet"
  Delete "$DESKTOP\Quidcoin Wallet.lnk"
  DeleteRegKey HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\QuidcoinWallet"
  MessageBox MB_OK "Quidcoin Wallet was removed. Your wallets and keys were NOT deleted. They are in %APPDATA%\Quidcoin-Wallet."
SectionEnd

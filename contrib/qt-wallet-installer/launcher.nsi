; Quidcoin Wallet launcher: starts a private Tor, then the Quidcoin wallet window.
; Tor stops by itself when this launcher ends (after the wallet window is closed).
; Under development. Built with AI assistance. No guarantees.
Unicode true
Name "Quidcoin Wallet"
OutFile "Quidcoin Wallet.exe"
Icon "quidcoin.ico"
RequestExecutionLevel user
SilentInstall silent
VIProductVersion "0.3.2.0"
VIAddVersionKey "ProductName" "Quidcoin Wallet"
VIAddVersionKey "FileDescription" "Quidcoin Wallet launcher (Tor + wallet)"
VIAddVersionKey "FileVersion" "0.3.2"
VIAddVersionKey "LegalCopyright" "MIT licence, the Quidcoin developers"

Section
  StrCpy $1 "$APPDATA\Quidcoin-Wallet"
  CreateDirectory "$1"
  CreateDirectory "$1\tor-data"
  ; Writes quidcoin.conf on a new install, or turns on onion listening once on an older one.
  nsExec::Exec 'powershell.exe -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "$EXEDIR\tools\node-setup.ps1"'
  Pop $0
  IfFileExists "$1\quidcoin.conf" conf_ok
    ; Fallback if PowerShell could not run: old Tor-only defaults (no onion listening).
    FileOpen $3 "$1\quidcoin.conf" w
    FileWrite $3 "proxy=127.0.0.1:9360$\r$\nonlynet=onion$\r$\nlisten=0$\r$\nport=27381$\r$\ndnsseed=0$\r$\nfixedseeds=0$\r$\n"
    FileWrite $3 "addnode=vddqmnh7frpxz54mscd5botbrqnuwhmz7ftjnwlw3hnxflfsuo2xfoad.onion:27333$\r$\n"
    FileWrite $3 "addnode=fwmuaeyd7drae7rahjnphlj55ou67ztzezgsxtbgok2mnvgmyzmt7qid.onion:27333$\r$\n"
    FileClose $3
  conf_ok:
  System::Call 'kernel32::GetCurrentProcessId() i .r2'
  ExecShell "" "$EXEDIR\tor\tor.exe" '--defaults-torrc "$EXEDIR\tor\empty-torrc" -f "$EXEDIR\tor\empty-torrc" --SocksPort 9360 --ControlPort 9361 --CookieAuthentication 1 --DataDirectory "$1\tor-data" --GeoIPFile "$EXEDIR\tor\geoip" --GeoIPv6File "$EXEDIR\tor\geoip6" --__OwningControllerProcess $2' SW_HIDE
  ExecWait '"$EXEDIR\quidcoin-qt.exe" -datadir="$1" -txindex=1'
SectionEnd

# Quidcoin Wallet: add another Quidcoin node by its .onion address. It is saved, so the wallet
# connects to it every time. Only .onion addresses are accepted (Tor only, no IP addresses).
param([string]$DataDir = (Join-Path $env:APPDATA 'Quidcoin-Wallet'), [string]$Cli = (Join-Path (Split-Path $PSScriptRoot) 'quidcoin-cli.exe'), [string]$Address = '', [switch]$NoGui)
function Say([string]$m) { if ($NoGui) { Write-Output $m } else { Add-Type -AssemblyName System.Windows.Forms; [void][System.Windows.Forms.MessageBox]::Show($m, 'Quidcoin Wallet') } }
if (-not $Address -and -not $NoGui) {
  Add-Type -AssemblyName Microsoft.VisualBasic
  $Address = [Microsoft.VisualBasic.Interaction]::InputBox("Paste the node address (it ends with .onion or .onion:27333):", 'Add a Quidcoin node', '')
}
$a = $Address.Trim().ToLower()
if (-not $a) { exit 0 }
if ($a -notmatch '^[a-z2-7]{56}\.onion(:[0-9]{1,5})?$') { Say "That is not a Tor v3 .onion address:`n$Address"; exit 1 }
if ($a -notmatch ':') { $a = "${a}:27333" }
$conf = Join-Path $DataDir 'quidcoin.conf'
$have = (Test-Path $conf) -and (@(Get-Content $conf | Where-Object { $_.Trim().ToLower() -eq "addnode=$a" }).Count -gt 0)
if (-not $have) { if ((Test-Path $conf) -and ((Get-Content $conf -Raw) -notmatch "`n$")) { Add-Content -Path $conf -Value '' -Encoding ASCII }
  Add-Content -Path $conf -Value "addnode=$a" -Encoding ASCII }
& $Cli "-datadir=$DataDir" addnode $a add 2>$null | Out-Null
& $Cli "-datadir=$DataDir" addnode $a onetry 2>$null | Out-Null
Say "Saved: $a`nYour wallet will connect to it (now if it is open, and every time it starts)."

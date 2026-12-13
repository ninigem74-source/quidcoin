# Quidcoin Wallet: copies THIS wallet's own node address (.onion:port) so you can share it.
# Anyone who adds it can connect to your node over Tor. It does not show your IP address.
# Note: whoever you give it to can link that address to you, so share it only where you want.
param([string]$DataDir = (Join-Path $env:APPDATA 'Quidcoin-Wallet'), [string]$Cli = (Join-Path (Split-Path $PSScriptRoot) 'quidcoin-cli.exe'), [switch]$NoGui)
function Say([string]$m) { if ($NoGui) { Write-Output $m } else { Add-Type -AssemblyName System.Windows.Forms; [void][System.Windows.Forms.MessageBox]::Show($m, 'Quidcoin Wallet') } }
try { $info = (& $Cli "-datadir=$DataDir" getnetworkinfo 2>$null | Out-String | ConvertFrom-Json) } catch { $info = $null }
if (-not $info) { Say 'The wallet is not running yet. Open Quidcoin Wallet, wait 1-2 minutes, then try again.'; exit 1 }
$onion = @($info.localaddresses | Where-Object { $_.address -like '*.onion' }) | Select-Object -First 1
if (-not $onion) { Say 'Your node address is not ready yet (Tor needs 1-2 minutes after the wallet opens). Try again soon.'; exit 1 }
$addr = "$($onion.address):$($onion.port)"
if (-not $NoGui) { Set-Clipboard -Value $addr }
Say "Your node address (copied):`n`n$addr`n`nOthers can add it with 'Add a Quidcoin node'."

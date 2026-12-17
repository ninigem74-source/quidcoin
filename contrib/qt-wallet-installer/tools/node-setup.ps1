# Quidcoin Wallet: prepares quidcoin.conf before the wallet starts (run hidden by the launcher).
# New install: writes the default settings. Older install: turns on onion listening ONCE.
# Everything stays Tor only. The node listens on 127.0.0.1 only; others reach it through
# its own .onion address, so your IP address is never shown.
# To switch the seed part off later: put  listenonion=0  in quidcoin.conf (this script then leaves it alone).
param([string]$DataDir = (Join-Path $env:APPDATA 'Quidcoin-Wallet'))
$ErrorActionPreference = 'Stop'
$conf = Join-Path $DataDir 'quidcoin.conf'
New-Item -ItemType Directory -Force -Path $DataDir | Out-Null

$seedLines = [ordered]@{
  'listen'      = 'listen=1'
  'bind'        = @('bind=127.0.0.1', 'bind=127.0.0.1:27382=onion')
  'listenonion' = 'listenonion=1'
  'torcontrol'  = 'torcontrol=127.0.0.1:9361'
  'discover'    = 'discover=0'
  'natpmp'      = 'natpmp=0'
  'server'      = 'server=1'
}

if (-not (Test-Path $conf)) {
  $lines = @(
    '# Quidcoin Wallet settings. Everything goes over Tor only (change it in File > Network and sharing).',
    'network=tor', 'proxy=127.0.0.1:9360', 'onlynet=onion', 'port=27381', 'dnsseed=0', 'fixedseeds=0',
    '# Your wallet is also a seed node: other nodes reach it at its own .onion address. Your IP stays hidden.',
    '# To switch that off, change listenonion=1 to listenonion=0.'
  ) + @($seedLines.Values | ForEach-Object { $_ }) + @(
    '# Starting nodes. Your wallet also learns every other Quidcoin node from them.',
    'addnode=vddqmnh7frpxz54mscd5botbrqnuwhmz7ftjnwlw3hnxflfsuo2xfoad.onion:27333',
    'addnode=fwmuaeyd7drae7rahjnphlj55ou67ztzezgsxtbgok2mnvgmyzmt7qid.onion:27333'
  )
  [IO.File]::WriteAllText($conf, ($lines -join "`r`n") + "`r`n", [Text.Encoding]::ASCII)
  exit 0
}

$old = [IO.File]::ReadAllLines($conf)
function KeyOf([string]$l) { $t = $l.Trim(); if ($t -match '^([A-Za-z0-9_.-]+)\s*=') { return $Matches[1].ToLower() } return '' }
if (@($old | Where-Object { (KeyOf $_) -eq 'listenonion' }).Count -gt 0) { exit 0 }   # already done, or user chose

$present = @{}
$new = foreach ($l in $old) {
  $k = KeyOf $l
  if ($k) { $present[$k] = $true }
  if ($k -eq 'listen' -and $l.Trim() -match '=\s*0$') { 'listen=1' } else { $l }
}
$add = @('# Added by Quidcoin Wallet 0.3.2: your wallet is also a seed node over its own .onion address (IP stays hidden).',
         '# To switch that off, change listenonion=1 to listenonion=0.')
foreach ($k in $seedLines.Keys) { if (-not $present[$k]) { $add += $seedLines[$k] } }
Copy-Item $conf "$conf.before-0.3.2" -Force
[IO.File]::WriteAllText($conf, ((@($new) + $add) -join "`r`n") + "`r`n", [Text.Encoding]::ASCII)

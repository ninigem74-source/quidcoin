# Quidcoin Wallet for Windows. Under development. Built with AI assistance. No guarantees.
# Your key stays in this folder on YOUR computer. It never leaves it.
# This app runs its own small Quidcoin node (in .\data) that downloads the chain over Tor from the onion
# address in wallet.conf, checks every block itself, and signs payments right here.
# Start it by double-clicking "Start Wallet.cmd".
param([switch]$Selftest)
$ErrorActionPreference = "Stop"
$W = $PSScriptRoot
$Inv = [Globalization.CultureInfo]::InvariantCulture
$Cli = Join-Path $W "quidcoin-cli.exe"; $Node = Join-Path $W "quidcoind.exe"; $TorExe = Join-Path $W "tor\tor.exe"
$Data = Join-Path $W "data"; $KeyFile = Join-Path $W "MY-WALLET-KEY.csv"; $Tmp = Join-Path $W "tmp"
$RpcPort = 27395; $P2pPort = 27391; $SocksPort = 9350     # own ports: never clash with another Quidcoin node, Tor Browser or BTC
$Conn = @("-datadir=`"$Data`"", "-rpcport=$RpcPort")   # quoted: the folder path may contain spaces
$Fee1 = [decimal]0.0002     # fee per coin spent (one 30 KB signature each)
foreach ($d in @($Data, $Tmp)) { if (-not (Test-Path $d)) { New-Item -ItemType Directory $d | Out-Null } }

$Seed = ""; $Seeds = @()
if (Test-Path (Join-Path $W "wallet.conf")) {
    foreach ($l in Get-Content (Join-Path $W "wallet.conf")) { if ($l -match '^\s*onion\s*=\s*(\S+)') { $Seed = $Matches[1]; $Seeds += $Matches[1] } }
}

# ---- quidcoin-cli helper: arguments go in a BOM-free temp file (PowerShell 5.1 safe). $QExit = 0 means OK.
function QCli([string]$method, [string[]]$params = @()) {
    $id = [guid]::NewGuid().ToString("N")
    $fin = Join-Path $Tmp "$id.in"; $fout = Join-Path $Tmp "$id.out"; $ferr = Join-Path $Tmp "$id.err"
    $text = ""; if ($params.Count -gt 0) { $text = ($params -join "`n") + "`n" }
    [IO.File]::WriteAllText($fin, $text, (New-Object Text.UTF8Encoding $false))
    try {
        $p = Start-Process -FilePath $Cli -ArgumentList ($Conn + @("-stdin", $method)) -WindowStyle Hidden -Wait -PassThru `
             -RedirectStandardInput $fin -RedirectStandardOutput $fout -RedirectStandardError $ferr
        $out = ""; if (Test-Path $fout) { $out = [IO.File]::ReadAllText($fout).Trim() }
        $script:QErr = ""; if (Test-Path $ferr) { $script:QErr = [IO.File]::ReadAllText($ferr).Trim() }
        $script:QExit = $p.ExitCode; if ($null -eq $script:QExit) { $script:QExit = $(if ($script:QErr) { 1 } else { 0 }) }
        if ($script:QExit -ne 0) { return $null }
        return $out
    } finally { Remove-Item -Force -ErrorAction SilentlyContinue $fin, $fout, $ferr }
}
function QJson([string]$method, [string[]]$params = @()) {
    $t = QCli $method $params; if ($QExit -ne 0 -or -not $t) { return $null }; return ($t | ConvertFrom-Json)
}
function D($x) { return [decimal]::Parse(([string]$x), $Inv) }
function Fmt([decimal]$x) { return $x.ToString("0.########", $Inv) }

# ---- start Tor and the node (only our own copies, found by their path)
function OurProc($name, $path) { Get-Process $name -ErrorAction SilentlyContinue | Where-Object { $_.Path -eq $path } }
# ---- first start: fetch the official Tor Expert Bundle from torproject.org and check its SHA256 fingerprint
function Say($t) { if ($script:lStatus) { $script:lStatus.Text = $t; [Windows.Forms.Application]::DoEvents() } else { Write-Host $t } }
function Get-Tor {
    if (Test-Path $TorExe) { return }
    [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
    $base = "https://dist.torproject.org/torbrowser/"
    Say "First start: downloading Tor from torproject.org..."
    $idx = (Invoke-WebRequest -UseBasicParsing $base).Content
    $vers = [regex]::Matches($idx, 'href="(\d+(?:\.\d+)+)/"') | ForEach-Object { $_.Groups[1].Value } | Sort-Object { [version]$_ } -Descending
    foreach ($v in $vers) {
        $name = "tor-expert-bundle-windows-x86_64-$v.tar.gz"
        try { $sums = (Invoke-WebRequest -UseBasicParsing "$base$v/sha256sums-signed-build.txt").Content } catch { continue }
        $line = ($sums -split "`n") | Where-Object { $_ -match ([regex]::Escape($name) + '\s*$') } | Select-Object -First 1
        if (-not $line) { continue }
        $want = ($line -split '\s+')[0].ToLower()
        $file = Join-Path $Tmp $name
        Invoke-WebRequest -UseBasicParsing "$base$v/$name" -OutFile $file
        $got = (Get-FileHash -Algorithm SHA256 $file).Hash.ToLower()
        if ($got -ne $want) { Remove-Item -Force $file; throw "Tor download failed its fingerprint check. Nothing was installed. Try again later." }
        & tar.exe -xzf $file -C $W
        Remove-Item -Force $file
        if (Test-Path $TorExe) { Say "Tor $v installed (fingerprint OK)."; return }
        throw "Tor was downloaded but tor\tor.exe is missing."
    }
    throw "Could not find Tor on torproject.org. Check the internet connection."
}

function Start-Backend {
    Get-Tor
    if (-not (OurProc "tor" $TorExe)) {
        $torrc = Join-Path $W "torrc"
        "SocksPort $SocksPort`nDataDirectory `"$((Join-Path $W 'tor-data') -replace '\\','/')`"`nAvoidDiskWrites 1`n" | Set-Content -Encoding ascii $torrc
        Start-Process $TorExe -ArgumentList "-f", "`"$torrc`"" -WindowStyle Hidden
    }
    if (-not (OurProc "quidcoind" $Node)) {
        $a = @("-datadir=`"$Data`"", "-port=$P2pPort", "-rpcport=$RpcPort", "-listen=0", "-discover=0", "-dnsseed=0", "-fixedseeds=0",
               "-proxy=127.0.0.1:$SocksPort", "-onlynet=onion", "-maxconnections=8", "-printtoconsole=0")
        foreach ($sd in $Seeds) { $a += "-addnode=$sd" }
        Start-Process $Node -ArgumentList $a -WindowStyle Hidden
    }
    for ($i = 0; $i -lt 120; $i++) { QCli "getblockcount" | Out-Null; if ($QExit -eq 0) { return $true }; Start-Sleep 1 }
    return $false
}
function Stop-Backend {
    QCli "stop" | Out-Null
    for ($i = 0; $i -lt 30 -and (OurProc "quidcoind" $Node); $i++) { Start-Sleep 1 }
    OurProc "tor" $TorExe | Stop-Process -Force -ErrorAction SilentlyContinue
}

# ---- key: one address, made on first start
function Get-Key {
    if (Test-Path $KeyFile) { return (Import-Csv $KeyFile | Select-Object -First 1) }
    $k = QJson "pqgetnewkey"
    if (-not $k) { throw "Could not make a key: $QErr" }
    "number,address,pubkey,privkey`n1,$($k.address),$($k.pubkey),$($k.privkey)" | Set-Content -Encoding ascii $KeyFile
    return (Import-Csv $KeyFile | Select-Object -First 1)
}

# ---- coins of our address that are confirmed, unlocked and not already being spent by a waiting payment
function New-Address {
    $k = QJson "pqgetnewkey"
    if (-not $k) { throw "Could not make a key: $QErr" }
    $n = @(Import-Csv $KeyFile).Count + 1
    "$n,$($k.address),$($k.pubkey),$($k.privkey)" | Add-Content -Encoding ascii $KeyFile
    Load-Keys
    return $k.address
}

# ---- all keys: MY-WALLET-KEY.csv plus every key file imported into .\imported-keys  (address -> private key)
$ImportDir = Join-Path $W "imported-keys"
function Load-Keys {
    $script:Keys = @{}
    $files = @($KeyFile) + @(Get-ChildItem (Join-Path $ImportDir "*.csv") -ErrorAction SilentlyContinue | ForEach-Object { $_.FullName })
    foreach ($fl in $files) {
        if (-not (Test-Path $fl)) { continue }
        foreach ($row in (Import-Csv $fl)) { if ($row.address -and $row.privkey) { $script:Keys[[string]$row.address] = [string]$row.privkey } }
    }
}
function Import-KeyFile([string]$path) {
    $first = Import-Csv $path | Select-Object -First 1
    if (-not $first -or -not $first.address -or -not $first.privkey) { throw "That file has no address and privkey columns." }
    if (-not (Test-Path $ImportDir)) { New-Item -ItemType Directory $ImportDir | Out-Null }
    $dest = Join-Path $ImportDir ([IO.Path]::GetFileName($path))
    Copy-Item $path $dest -Force
    $before = $script:Keys.Count; Load-Keys
    return ($script:Keys.Count - $before)
}

# ---- coins of all our addresses: confirmed, unlocked and not already being spent by a waiting payment
function Get-Coins {
    $addrs = @($script:Keys.Keys); $all = @(); $h = 0
    for ($i = 0; $i -lt $addrs.Count; $i += 5000) {     # big key files are scanned in parts of 5,000 addresses
        $part = $addrs[$i..([Math]::Min($i + 4999, $addrs.Count - 1))]
        $r = QJson "scantxoutset" @("start", ('[' + (($part | ForEach-Object { '"addr(' + $_ + ')"' }) -join ',') + ']'))
        if (-not $r) { return $null }
        $h = [int]$r.height; $all += @($r.unspents)
    }
    foreach ($u in $all) { if ($u.desc -match 'addr\(([0-9a-z]+)\)') { $u | Add-Member -NotePropertyName address -NotePropertyValue $Matches[1] -Force } }
    $spending = @{}
    if ($all.Count -gt 0) {
        $q = '[' + (($all | ForEach-Object { '{"txid":"' + $_.txid + '","vout":' + $_.vout + '}' }) -join ',') + ']'
        $s = QJson "gettxspendingprevout" @($q)
        if ($s) { foreach ($e in $s) { if ($e.spendingtxid) { $spending["$($e.txid):$($e.vout)"] = $true } } }
    }
    $res = [ordered]@{ ready = @(); locked = [decimal]0; pending = [decimal]0; total = [decimal]0; all = $all; height = $h }
    foreach ($u in $all) {
        $v = D $u.amount; $res.total += $v
        if ($spending.ContainsKey("$($u.txid):$($u.vout)")) { $res.pending += $v }
        elseif ($u.coinbase -and ($h + 1 - [int]$u.height) -lt 500) { $res.locked += $v }
        else { $res.ready += $u }
    }
    return $res
}

# ---- build, sign here, and send a payment. Returns the txid, or throws with a plain message.
function Send-Coins($key, [string]$to, [decimal]$amount) {
    $va = QJson "validateaddress" @($to)
    if (-not $va -or -not $va.isvalid) { throw "That is not a valid Quidcoin address." }
    if ($amount -le 0) { throw "The amount must be more than 0." }
    $c = Get-Coins; if (-not $c) { throw "Could not read your coins: $QErr" }
    $ins = @(); $sum = [decimal]0
    foreach ($u in ($c.ready | Sort-Object { D $_.amount } -Descending)) {
        if ($ins.Count -ge 10) { throw "This payment would need more than 10 coins (too big for one transaction). Send it in smaller parts." }
        $ins += $u; $sum += D $u.amount
        if ($sum -ge $amount + $Fee1 * $ins.Count) { break }
    }
    $fee = $Fee1 * $ins.Count
    if ($ins.Count -eq 0 -or $sum -lt $amount + $fee) { throw "Not enough coins ready to spend. Ready: $(Fmt $sum) QDC, needed: $(Fmt ($amount + $Fee1)) QDC or more." }
    $change = $sum - $amount - $fee
    if ($change -gt 0 -and $change -lt [decimal]0.0003) { $fee += $change; $change = 0 }
    $i = '[' + (($ins | ForEach-Object { '{"txid":"' + $_.txid + '","vout":' + $_.vout + '}' }) -join ',') + ']'
    $o = '[{"' + $to + '":' + (Fmt $amount) + '}'
    if ($change -gt 0) { $o += ',{"' + $key.address + '":' + (Fmt $change) + '}' }
    $o += ']'
    $raw = QCli "createrawtransaction" @($i, $o); if ($QExit -ne 0) { throw "Could not build the payment: $QErr" }
    $pks = @($ins | ForEach-Object { $script:Keys[[string]$_.address] } | Where-Object { $_ } | Select-Object -Unique)
    $sg = QJson "pqsignrawtransaction" @($raw, ('[' + (($pks | ForEach-Object { '"' + $_ + '"' }) -join ',') + ']'))
    if (-not $sg -or -not $sg.complete) { throw "Signing failed. $QErr" }
    $txid = QCli "sendrawtransaction" @($sg.hex); if ($QExit -ne 0) { throw "The network refused the payment: $QErr" }
    "$([DateTime]::Now.ToString('yyyy-MM-dd HH:mm', $Inv)),$(Fmt $amount),$(Fmt $fee),$to,$txid" | Add-Content -Encoding ascii (Join-Path $W "sent-payments.csv")
    return @{ txid = $txid; fee = $fee }
}

# ---- self-test (no window): start, show status, stop.   powershell -ExecutionPolicy Bypass -File QuidcoinWallet.ps1 -Selftest
if ($Selftest) {
    if (-not (Start-Backend)) { Write-Host "Node did not start: $QErr"; exit 1 }
    $k = Get-Key; Load-Keys; $bi = QJson "getblockchaininfo"; $n = QCli "getconnectioncount"
    Write-Host "Address: $($k.address)"; Write-Host "Blocks: $($bi.blocks) of $($bi.headers)  Connections: $n"
    $c = Get-Coins; if ($c) { Write-Host "Ready: $(Fmt ($c.total - $c.locked - $c.pending)) QDC" }
    Stop-Backend; exit 0
}


# ---- window (laid out like Bitcoin Core: Overview, Send, Receive, Transactions, plus a status bar)
Add-Type -AssemblyName System.Windows.Forms, System.Drawing
[Windows.Forms.Application]::EnableVisualStyles()
$f = New-Object Windows.Forms.Form
$f.Text = "Quidcoin Wallet  -  Under development. Built with AI assistance."; $f.Size = New-Object Drawing.Size(760, 500)
$f.StartPosition = "CenterScreen"; $f.Font = New-Object Drawing.Font("Segoe UI", 10)
$tabs = New-Object Windows.Forms.TabControl; $tabs.Dock = "Fill"; $f.Controls.Add($tabs)
function Tab($name) { $t = New-Object Windows.Forms.TabPage; $t.Text = $name; $tabs.TabPages.Add($t); return $t }
function L($p, $text, $x, $y, $w = 680, $h = 24) { $l = New-Object Windows.Forms.Label; $l.Text = $text; $l.Location = "$x,$y"; $l.Size = "$w,$h"; $p.Controls.Add($l); return $l }
function T($p, $x, $y, $w) { $t = New-Object Windows.Forms.TextBox; $t.Location = "$x,$y"; $t.Width = $w; $p.Controls.Add($t); return $t }
function B($p, $text, $x, $y, $w = 120) { $b = New-Object Windows.Forms.Button; $b.Text = $text; $b.Location = "$x,$y"; $b.Size = "$w,30"; $p.Controls.Add($b); return $b }
function Grid($p, $cols) {
    $g = New-Object Windows.Forms.ListView; $g.View = "Details"; $g.FullRowSelect = $true; $g.Location = "10,10"; $g.Size = "715,330"; $g.Anchor = "Top,Left,Right,Bottom"
    foreach ($c in $cols) { [void]$g.Columns.Add($c[0], $c[1]) }; $p.Controls.Add($g); return $g
}
$bold = New-Object Drawing.Font("Segoe UI", 16, [Drawing.FontStyle]::Bold)

# Overview
$tO = Tab "Overview"
L $tO "Balances" 15 15 | Out-Null
L $tO "Available:" 15 50 120 | Out-Null; $lAvail = L $tO "..." 140 45 500 34; $lAvail.Font = $bold
L $tO "Pending:" 15 90 120 | Out-Null;   $lPend = L $tO "0 QDC" 140 90 500
L $tO "Locked (mined):" 15 120 120 | Out-Null; $lLock = L $tO "0 QDC" 140 120 500
L $tO "Network" 15 170 | Out-Null
$bar = New-Object Windows.Forms.ProgressBar; $bar.Location = "15,200"; $bar.Size = "700,22"; $bar.Maximum = 1000; $tO.Controls.Add($bar)
$lSync = L $tO "" 15 230 700
$lPeers = L $tO "" 15 260 700 60
L $tO "Experimental software. No guarantees. Payments cannot be undone." 15 370 700 | Out-Null

# Send
$tS = Tab "Send"
L $tS "Pay to (qd1... address):" 15 20 | Out-Null; $tTo = T $tS 15 45 700
L $tS "Amount (QDC):" 15 90 | Out-Null; $tAmt = T $tS 15 115 200
L $tS "Fee: about 0.0002 QDC for each coin used (added on top)." 230 118 480 | Out-Null
$bSend = B $tS "Send" 15 160; $bSend.Enabled = $false
$bClear = B $tS "Clear" 145 160
$lMsg = L $tS "" 15 210 700 80

# Receive
$tR = Tab "Receive"
L $tR "Your address. Give it to people who pay you:" 15 20 | Out-Null
$tAddr = New-Object Windows.Forms.ComboBox; $tAddr.DropDownStyle = "DropDownList"; $tAddr.Location = "15,45"; $tAddr.Width = 700; $tR.Controls.Add($tAddr)
$bCopy = B $tR "Copy address" 15 85 140
$bBack = B $tR "Back up key..." 165 85 140
$bImp = B $tR "Import key file..." 315 85 160
$bNew = B $tR "New address" 485 85 130
$lRmsg = L $tR "" 15 130 700 40
L $tR "Your key is MY-WALLET-KEY.csv in the wallet folder. Never send it to anyone. If you lose it (and every backup), the coins are gone for good." 15 180 700 50 | Out-Null

# Transactions
$tT = Tab "Transactions"
$gTx = Grid $tT @(@("Date / block", 150), @("Type", 90), @("Amount (QDC)", 120), @("Address / transaction", 350))
L $tT "Shows coins you hold now and payments sent from this wallet." 10 350 700 | Out-Null

$script:lStatus = $lSync
$script:Key = $null
function Refresh-View {
    $bi = QJson "getblockchaininfo"
    if (-not $bi) { $lSync.Text = "Node not answering yet..."; $bSend.Enabled = $false; return }
    $peers = @(); $pi = QJson "getpeerinfo"; if ($pi) { $peers = @($pi) }
    $n = $peers.Count
    $synced = ($n -gt 0 -and -not $bi.initialblockdownload -and $bi.blocks -ge $bi.headers)
    $bar.Value = [int][Math]::Min(1000, [Math]::Max(0, [double]$bi.verificationprogress * 1000))
    if ($n -eq 0) { $lSync.Text = "Connecting over Tor... (the first time can take a few minutes)" }
    elseif (-not $synced) { $lSync.Text = "Downloading and checking blocks: $($bi.blocks) of $($bi.headers)" }
    else { $bar.Value = 1000; $lSync.Text = "Up to date. Block $($bi.blocks)." }
    $lPeers.Text = "Connected nodes (over Tor): $n" + $(if ($n -gt 0) { "`n" + (($peers | ForEach-Object { "$($_.addr)  ping $([int]([double]$_.pingtime*1000)) ms" }) -join "`n") } else { "" })
    $c = Get-Coins
    if ($c) {
        $ready = [decimal]0; foreach ($u in $c.ready) { $ready += D $u.amount }
        $lAvail.Text = "$(Fmt $ready) QDC"; $lPend.Text = "$(Fmt $c.pending) QDC"; $lLock.Text = "$(Fmt $c.locked) QDC"
        $gTx.BeginUpdate(); $gTx.Items.Clear()
        $sf = Join-Path $W "sent-payments.csv"
        if (Test-Path $sf) {
            foreach ($l in (Get-Content $sf | Select-Object -Last 200)) {
                $p = $l -split ','; if ($p.Count -lt 5) { continue }
                $it = New-Object Windows.Forms.ListViewItem($p[0]); [void]$it.SubItems.Add("Sent"); [void]$it.SubItems.Add("-" + $p[1]); [void]$it.SubItems.Add("to $($p[3])  tx $($p[4])"); [void]$gTx.Items.Insert(0, $it)
            }
        }
        foreach ($u in ($c.all | Sort-Object { [int]$_.height } -Descending)) {
            $conf = [int]$c.height - [int]$u.height + 1
            $it = New-Object Windows.Forms.ListViewItem("block $($u.height) ($conf conf.)")
            [void]$it.SubItems.Add($(if ($u.coinbase) { "Mined" } else { "Coin held" })); [void]$it.SubItems.Add((Fmt (D $u.amount))); [void]$it.SubItems.Add("$($u.address)  tx $($u.txid)")
            [void]$gTx.Items.Add($it)
        }
        $gTx.EndUpdate()
    }
    $bSend.Enabled = $synced
}
$bCopy.Add_Click({ [Windows.Forms.Clipboard]::SetText([string]$tAddr.SelectedItem); $lRmsg.Text = "Address copied." })
$bBack.Add_Click({
    $d = New-Object Windows.Forms.SaveFileDialog; $d.FileName = "MY-WALLET-KEY-backup.csv"; $d.Filter = "CSV file|*.csv"
    $d.Title = "Save a copy of your key (a USB stick is best)"
    if ($d.ShowDialog() -eq "OK") { Copy-Item $KeyFile $d.FileName -Force; $lRmsg.Text = "Key copied to $($d.FileName). Keep it private and safe." }
})
$bImp.Add_Click({
    $d = New-Object Windows.Forms.OpenFileDialog; $d.Filter = "Key file (*.csv)|*.csv"; $d.Title = "Choose a key file (columns address and privkey)"
    if ($d.ShowDialog() -ne "OK") { return }
    $f.Cursor = "WaitCursor"; $lRmsg.Text = "Importing and scanning (big files take a while)..."; $f.Refresh()
    try { $n = Import-KeyFile $d.FileName; $lRmsg.Text = "Imported $n new addresses. A copy is now in this wallet's imported-keys folder: back it up, keep it private."; Refresh-View }
    catch { $lRmsg.Text = $_.Exception.Message }
    $f.Cursor = "Default"
})
function Fill-Addresses { $tAddr.Items.Clear(); foreach ($r in (Import-Csv $KeyFile)) { [void]$tAddr.Items.Add($r.address) }; $tAddr.SelectedIndex = $tAddr.Items.Count - 1 }
$bNew.Add_Click({
    try { $a = New-Address; Fill-Addresses; $lRmsg.Text = "New address made and saved in MY-WALLET-KEY.csv. Back up the key file again." }
    catch { $lRmsg.Text = $_.Exception.Message }
})
$bClear.Add_Click({ $tTo.Text = ""; $tAmt.Text = ""; $lMsg.Text = "" })
$bSend.Add_Click({
    $amt = [decimal]0
    if (-not [decimal]::TryParse($tAmt.Text.Trim(), [Globalization.NumberStyles]::Number, $Inv, [ref]$amt)) { $lMsg.Text = "Type the amount like 1.5"; return }
    $to = $tTo.Text.Trim()
    $ok = [Windows.Forms.MessageBox]::Show("Send $(Fmt $amt) QDC to`n$to ?`n`nA fee of about $(Fmt $Fee1) QDC per coin used is added. Payments cannot be undone.", "Confirm payment", "YesNo", "Question")
    if ($ok -ne "Yes") { return }
    $f.Cursor = "WaitCursor"; $lMsg.Text = "Signing (a few seconds)..."; $f.Refresh()
    try { $r = Send-Coins $script:Key $to $amt; $lMsg.Text = "Sent. Fee $(Fmt $r.fee) QDC.`nTransaction: $($r.txid)"; $tTo.Text = ""; $tAmt.Text = "" }
    catch { $lMsg.Text = $_.Exception.Message }
    Refresh-View; $f.Cursor = "Default"
})
$tabs.Add_SelectedIndexChanged({ if ($script:Key) { Refresh-View } })
$timer = New-Object Windows.Forms.Timer; $timer.Interval = 60000; $timer.Add_Tick({ Refresh-View })
$f.Add_Shown({
    $f.Refresh()
    if (-not $Seed) { $lSync.Text = "wallet.conf has no onion address."; return }
    try { if (-not (Start-Backend)) { $lSync.Text = "The node did not start. Close and try again."; return } }
    catch { $lSync.Text = $_.Exception.Message; return }
    try { $script:Key = Get-Key; Load-Keys } catch { $lSync.Text = $_.Exception.Message; return }
    Fill-Addresses
    Refresh-View; $timer.Start()
})
$f.Add_FormClosing({ $timer.Stop(); $lSync.Text = "Closing, please wait..."; $f.Refresh(); Stop-Backend })
[void]$f.ShowDialog()

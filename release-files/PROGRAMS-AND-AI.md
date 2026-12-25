# Using Quidcoin from programs and AI

Any program, script or AI agent can use Quidcoin by talking to your own
node. It needs no account, no company and no permission: just a node on the
same computer. This guide shows three uses:

1. **Payments** - a program or AI agent pays and gets paid.
2. **Fingerprints** - prove when a file (for example AI output) existed.
3. **Signed identity** - prove a text came from a certain address.

Every command here works with node 0.5 (or Wallet 0.5).

---

## 0. How a program talks to the node

The node listens on `http://127.0.0.1:27332/` (your computer only).
A program sends JSON like this:

```json
{"jsonrpc":"1.0","id":1,"method":"getblockcount","params":[]}
```

The password is in the file `.cookie` in the node's data folder. The node
writes it fresh each time it starts.

| Setup | Data folder |
|---|---|
| Node in C:\Quidcoin | `C:\Quidcoin\data` |
| Wallet app (window must be open) | `%APPDATA%\Quidcoin-Wallet` |
| Linux / phone | `~/.quidcoin` |

If your `quidcoin.conf` has a line `rpcport=...`, use that port instead of 27332.

**PowerShell** (paste once per window; change the folder if needed):

```powershell
$cookie = (Get-Content C:\Quidcoin\data\.cookie -Raw).Trim()
$h = @{ Authorization = "Basic " + [Convert]::ToBase64String([Text.Encoding]::ASCII.GetBytes($cookie)) }
function qrpc($method, $params = @()) {
  $body = @{ jsonrpc = "1.0"; id = 1; method = $method; params = @($params) } | ConvertTo-Json -Depth 6 -Compress
  (Invoke-RestMethod -Uri "http://127.0.0.1:27332/" -Method Post -Headers $h -ContentType "application/json" -Body $body).result
}
qrpc getblockcount
```

**curl** (Linux, phone, or `curl.exe` on Windows):

```bash
curl -s --user "$(cat ~/.quidcoin/.cookie)" -H 'content-type: application/json' \
  --data '{"jsonrpc":"1.0","id":1,"method":"getblockcount","params":[]}' \
  http://127.0.0.1:27332/
```

**Python** (no extra packages):

```python
import base64, json, urllib.request
cookie = open("/home/me/.quidcoin/.cookie").read().strip()
def qrpc(method, *params):
    req = urllib.request.Request("http://127.0.0.1:27332/",
        json.dumps({"jsonrpc": "1.0", "id": 1, "method": method, "params": list(params)}).encode(),
        {"Authorization": "Basic " + base64.b64encode(cookie.encode()).decode(),
         "Content-Type": "application/json"})
    return json.load(urllib.request.urlopen(req))["result"]
print(qrpc("getblockcount"))
```

If more than one wallet is open, add the wallet name to the address:
`http://127.0.0.1:27332/wallet/NAME`.

---

## 1. Payments (programs and AI agents)

| What | Command |
|---|---|
| New address to get paid | `getnewaddress "order-123" fast` (Fast, qd1r, cheap) |
| Has it been paid? (1 = one confirmation) | `getreceivedbyaddress qd1r... 1` |
| Pay someone | `sendtoaddress qd1... 2.5` (amount in QDC, returns the txid) |
| How many confirmations? | `gettransaction TXID` (look at `confirmations`) |
| Balance | `getbalance` |
| Payment link / QR text | `paymentrequest qd1r... 2.5 "Shop" "order 123"` |

PowerShell example: an agent asks for 2.5 QDC and waits for it.

```powershell
$addr = qrpc getnewaddress @("order-123", "fast")
qrpc paymentrequest @($addr, 2.5, "My bot", "order 123")   # show this link to the payer
while ((qrpc getreceivedbyaddress @($addr, 1)) -lt 2.5) { Start-Sleep 60 }
"Paid"
```

curl example: pay 1 QDC.

```bash
curl -s --user "$(cat ~/.quidcoin/.cookie)" -H 'content-type: application/json' \
  --data '{"jsonrpc":"1.0","id":1,"method":"sendtoaddress","params":["qd1rTHEIR_ADDRESS",1]}' \
  http://127.0.0.1:27332/
```

**Safety for agents**

- Give an agent its **own wallet** with only a small amount in it:
  `createwallet "agent"`, then send it a little, then use
  `http://127.0.0.1:27332/wallet/agent`. A bug or a tricked AI can then
  lose only that small amount.
- A payment can not be undone. Let the program check the amount and
  address before `sendtoaddress`.
- Never open the RPC port to the internet (do not change `rpcallowip`
  or `rpcbind`). Anyone with the cookie can spend the wallet.
- Wait for confirmations before treating a payment as final
  (more for bigger amounts).

---

## 2. Fingerprints (prove when a file existed)

A fingerprint is the SHA-256 hash of a file. Only those 64 characters go
into the chain; the file itself never leaves your computer. Later anyone
with the same file can see the block and date it was first stamped. If
one letter of the file changes, it is not found.

Use for: AI-made texts, pictures or code ("this existed on this date"),
contracts, research, logs.

| What | Command |
|---|---|
| Stamp a file on this computer | `stampfile C:\docs\report.pdf` |
| Stamp a fingerprint your program made | `senddata 9f86d0...0a08 hex` |
| Find when it was stamped (no txid needed) | `findstamp C:\docs\report.pdf` or `findstamp 9f86d0...0a08` |
| Check against a known txid | `checkstamp C:\docs\report.pdf TXID` |

PowerShell: fingerprint an AI answer and stamp it.

```powershell
Set-Content -Encoding utf8 C:\Quidcoin\work\answer.txt "the AI's answer text"
$fp = (Get-FileHash C:\Quidcoin\work\answer.txt -Algorithm SHA256).Hash.ToLower()
qrpc senddata @($fp, "hex")       # gives the txid
qrpc findstamp @($fp)             # after it is in a block: found, height, time
```

Linux: `sha256sum answer.txt` gives the same fingerprint.

Cost: a stamp is 32 bytes, so it pays the smallest data fee step
(1/3 of the block reward per 10,000 bytes, counted in 100-byte steps)
plus a normal small fee. For many files, stamp one fingerprint of a list
of fingerprints, so one stamp covers all of them.

Private stamp (nobody can guess the file from the fingerprint):
`stampfile C:\docs\bid.txt true` saves `bid.txt.qdcsalt` next to the
file. Keep it: without it the stamp can never be proved. Check with
`findstamp C:\docs\bid.txt C:\docs\bid.txt.qdcsalt`.

---

## 3. Signed identity (prove who wrote something)

An address can sign a message. Anyone can check the signature against the
address, with no coins moving. An AI agent or a program can have its own
address and sign everything it publishes.

| What | Command |
|---|---|
| Sign | `signmessage qd1r... "message"` (the address must be in your wallet) |
| Check | `verifymessage qd1r... SIGNATURE "message"` (gives true or false) |

The signature is long (Fast qd1r about 7,000 characters, Vault qd1z about
40,000), so keep it in a file. The message must be exactly the same, letter
for letter.

PowerShell:

```powershell
$me  = qrpc getnewaddress @("my-bot", "fast")
$msg = "Report 2026-12-18 by my-bot. Fingerprint: $fp"
$sig = qrpc signmessage @($me, $msg)
$sig | Set-Content -Encoding ascii C:\Quidcoin\work\sig.txt
qrpc verifymessage @($me, (Get-Content C:\Quidcoin\work\sig.txt -Raw).Trim(), $msg)   # True
```

Tip: put the fingerprint of the content in the signed message (as above).
Then one signature proves both who made it and exactly what they made, and
the stamp from part 2 proves when.

Note: `quidcoin-cli` on Windows can not take a Vault signature on the
command line (too long); the JSON way above has no such limit.

---

## Help for any command

`qrpc help @("findstamp")` or `quidcoin-cli help findstamp`.

Quidcoin is an experiment, built with AI assistance. No guarantees.

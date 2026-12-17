// Copyright (c) 2026 The Quidcoin developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <qt/quidtools.h>

#include <core_io.h>
#include <crypto/sha256.h>
#include <random.h>
#include <rpc/util.h>
#include <util/moneystr.h>
#include <interfaces/node.h>
#include <qt/walletmodel.h>
#include <univalue.h>
#include <util/strencodings.h>

#include <QComboBox>
#include <QDateTimeEdit>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QRadioButton>
#include <QSpinBox>
#include <QTabWidget>
#include <QTextStream>
#include <QUrl>
#include <QVBoxLayout>

#include <memory>
#include <stdexcept>
#include <thread>

namespace {
QString Q(const std::string& s) { return QString::fromStdString(s); }
std::string S(const QString& s) { return s.trimmed().toStdString(); }

QLabel* Note(const QString& text)
{
    auto* l = new QLabel(text);
    l->setWordWrap(true);
    l->setTextInteractionFlags(Qt::TextSelectableByMouse);
    return l;
}

QLabel* Status()
{
    auto* l = new QLabel();
    l->setWordWrap(true);
    l->setTextInteractionFlags(Qt::TextSelectableByMouse);
    return l;
}

std::string ReadAll(const QString& path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    return f.readAll().toStdString();
}

bool WriteAll(const QString& path, const std::string& data)
{
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    return f.write(data.data(), data.size()) == qint64(data.size());
}

std::string FileSha256(const QString& path, bool& ok)
{
    QFile f(path);
    ok = f.open(QIODevice::ReadOnly);
    if (!ok) return {};
    CSHA256 h;
    while (!f.atEnd()) {
        const QByteArray b = f.read(1 << 20);
        h.Write(reinterpret_cast<const unsigned char*>(b.data()), b.size());
    }
    unsigned char out[32];
    h.Finalize(out);
    return HexStr(out);
}

//! The data pushed by an OP_RETURN script (hex in, bytes out).
std::string OpReturnData(const std::string& script_hex)
{
    const std::vector<unsigned char> s{ParseHex(script_hex)};
    if (s.empty() || s[0] != 0x6a) return {};
    std::string out;
    size_t i{1};
    while (i < s.size()) {
        const unsigned char op{s[i++]};
        size_t len{0};
        if (op >= 1 && op <= 75) len = op;
        else if (op == 76 && i + 1 <= s.size()) { len = s[i]; i += 1; }
        else if (op == 77 && i + 2 <= s.size()) { len = s[i] | (s[i + 1] << 8); i += 2; }
        else if (op == 78 && i + 4 <= s.size()) { len = s[i] | (s[i + 1] << 8) | (size_t(s[i + 2]) << 16) | (size_t(s[i + 3]) << 24); i += 4; }
        else break;
        if (i + len > s.size()) break;
        out.append(reinterpret_cast<const char*>(s.data() + i), len);
        i += len;
    }
    return out;
}

//! Private timestamps: on-chain hash = SHA-256( 32 secret salt bytes, then the file bytes ).
std::vector<unsigned char> MakeSalt()
{
    std::vector<unsigned char> s(32);
    GetStrongRandBytes(s);
    return s;
}

std::string SaltedFileSha256(const QString& path, const std::vector<unsigned char>& salt, bool& ok)
{
    QFile f(path);
    ok = f.open(QIODevice::ReadOnly);
    if (!ok) return {};
    CSHA256 h;
    h.Write(salt.data(), salt.size());
    while (!f.atEnd()) {
        const QByteArray b = f.read(1 << 20);
        h.Write(reinterpret_cast<const unsigned char*>(b.data()), b.size());
    }
    unsigned char out[32];
    h.Finalize(out);
    return HexStr(out);
}

struct SaltInfo {
    std::vector<unsigned char> salt;
    std::string txid;
};

SaltInfo ReadSaltFile(const QString& path)
{
    SaltInfo r;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return r;
    for (const QString& raw : QString::fromUtf8(f.readAll()).split('\n')) {
        const QString line = raw.trimmed();
        if (line.startsWith("salt:")) {
            const std::string hex = S(line.mid(5));
            if (hex.size() == 64 && IsHex(hex)) r.salt = ParseHex(hex);
        } else if (line.startsWith("txid:")) {
            const std::string hex = S(line.mid(5));
            if (hex.size() == 64 && IsHex(hex)) r.txid = hex;
        }
    }
    return r;
}

bool WriteSaltFile(const QString& path, const QString& file_name, const std::vector<unsigned char>& salt, const std::string& fingerprint)
{
    std::string t;
    t += "Quidcoin private timestamp - SECRET SALT. Keep this file with your file.\n";
    t += "Anyone with your file AND this salt can check the stamp. Without this salt it can never be proved.\n";
    t += "file: " + file_name.toStdString() + "\n";
    t += "salt: " + HexStr(salt) + "\n";
    t += "fingerprint: " + fingerprint + "\n";
    t += "rule: fingerprint = SHA-256 of the 32 salt bytes followed by the file bytes\n";
    if (!WriteAll(path, t)) return false;
    return ReadSaltFile(path).salt == salt; // read back: the salt must be on disk before we send
}

//! Add the txid line after sending (append only, so the salt already saved is never at risk).
bool AppendTxid(const QString& path, const std::string& txid)
{
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Append)) return false;
    const std::string line = "txid: " + txid + "\n";
    return f.write(line.data(), line.size()) == qint64(line.size());
}

//! "<file>.qdcsalt", or "<file>-2.qdcsalt", ... so an older salt is never overwritten.
QString FreeSaltPath(const QString& file)
{
    QString p = file + ".qdcsalt";
    for (int i = 2; QFile::exists(p); ++i) p = file + "-" + QString::number(i) + ".qdcsalt";
    return p;
}
} // namespace

QuidToolsDialog::QuidToolsDialog(WalletModel* model, QWidget* parent)
    : QDialog(parent), m_model(model)
{
    setWindowTitle(tr("Quidcoin tools"));
    resize(760, 560);
    auto* tabs = new QTabWidget(this);
    tabs->addTab(MakeImportTab(), tr("Import key file"));
    tabs->addTab(MakeMiningTab(), tr("Mining addresses"));
    tabs->addTab(MakeTimeLockTab(), tr("Time-locked payment"));
    tabs->addTab(MakeTimestampTab(), tr("Timestamp a file"));
    tabs->addTab(MakeVaultTab(), tr("Shared vault (2 of 3)"));
    tabs->addTab(MakeTextTab(), tr("Text"));
    auto* lay = new QVBoxLayout(this);
    lay->addWidget(tabs);
}

UniValue QuidToolsDialog::Rpc(const std::string& method, const UniValue& params, bool wallet)
{
    std::string uri;
    if (wallet) uri = "/wallet/" + QUrl::toPercentEncoding(m_model->getWalletName()).toStdString();
    return m_model->node().executeRpc(method, params, uri);
}

bool QuidToolsDialog::Unlock()
{
    return true; // unlocking is done per action with WalletModel::requestUnlock (see RunInBackground callers)
}

void QuidToolsDialog::RunInBackground(QLabel* status, const QString& working, std::function<QString()> work)
{
    if (m_busy) { status->setText(tr("Please wait: another task is still running.")); return; }
    // Keep the wallet unlocked (if it is encrypted) until the work is done.
    std::shared_ptr<WalletModel::UnlockContext> unlock(new WalletModel::UnlockContext(m_model->requestUnlock()));
    if (!unlock->isValid()) { status->setText(tr("The wallet is locked.")); return; }
    m_busy = true;
    status->setText(working);
    QPointer<QuidToolsDialog> self(this);
    QPointer<QLabel> st(status);
    std::thread([self, st, work, unlock]() mutable {
        QString result;
        try {
            result = work();
        } catch (const UniValue& e) {
            const UniValue& msg = e.find_value("message");
            result = tr("Error: %1").arg(msg.isStr() ? Q(msg.get_str()) : Q(e.write()));
        } catch (const std::exception& e) {
            result = tr("Error: %1").arg(Q(e.what()));
        }
        unlock.reset();
        if (!self) return;
        QMetaObject::invokeMethod(self, [self, st, result] {
            if (!self) return;
            self->m_busy = false;
            if (st) st->setText(result);
        }, Qt::QueuedConnection);
    }).detach();
}

UniValue QuidToolsDialog::GetTx(const std::string& txid)
{
    try {
        UniValue p(UniValue::VARR);
        p.push_back(txid);
        p.push_back(true);
        return Rpc("getrawtransaction", p, false);
    } catch (...) {
    }
    try {
        UniValue p(UniValue::VARR);
        p.push_back(txid);
        p.push_back(false);
        p.push_back(true);
        const UniValue w = Rpc("gettransaction", p, true);
        UniValue tx = w["decoded"];
        if (w.exists("blocktime")) tx.pushKV("blocktime", w["blocktime"]);
        return tx;
    } catch (...) {
    }
    throw std::runtime_error(tr("Transaction not found. To read any transaction (not only this wallet's), "
                                "start the wallet with -txindex=1 (the Quidcoin Wallet launcher does this).").toStdString());
}

QString QuidToolsDialog::NewAddress(bool prefer_fast)
{
    if (prefer_fast) {
        try {
            UniValue p(UniValue::VARR);
            p.push_back("");
            p.push_back("fast");
            return Q(Rpc("getnewaddress", p).get_str());
        } catch (...) {
            // before the update: Vault address instead
        }
    }
    UniValue p(UniValue::VARR);
    p.push_back("");
    p.push_back("vault");
    return Q(Rpc("getnewaddress", p).get_str());
}

QWidget* QuidToolsDialog::MakeImportTab()
{
    auto* w = new QWidget;
    auto* lay = new QVBoxLayout(w);
    lay->addWidget(Note(tr("Move the coins of an old key file (for example C:\\Quidcoin\\keys\\my-50k-keys.csv) into this wallet. "
                           "The file stays on your computer; the wallet reads the private keys only to sign the payments. "
                           "Coins mined less than 500 blocks ago are not ready yet: run it again later for them.")));
    auto* row = new QHBoxLayout;
    auto* path = new QLineEdit;
    auto* browse = new QPushButton(tr("Choose file…"));
    row->addWidget(path);
    row->addWidget(browse);
    lay->addLayout(row);
    auto* find = new QPushButton(tr("1. Find coins"));
    auto* move = new QPushButton(tr("2. Move them into this wallet"));
    lay->addWidget(find);
    lay->addWidget(move);
    auto* status = Status();
    lay->addWidget(status);
    lay->addStretch();
    connect(browse, &QPushButton::clicked, [this, path] {
        const QString f = QFileDialog::getOpenFileName(this, tr("Key file"), QString(), tr("Key files (*.csv *.txt);;All files (*)"));
        if (!f.isEmpty()) path->setText(f);
    });
    connect(find, &QPushButton::clicked, [this, path, status] {
        const std::string file = S(path->text());
        RunInBackground(status, tr("Looking for coins…"), [this, file] {
            UniValue p(UniValue::VARR);
            p.push_back(file);
            p.push_back(Q(Rpc("getnewaddress", UniValue(UniValue::VARR)).get_str()).toStdString());
            p.push_back(3);
            p.push_back(true);
            const UniValue r = Rpc("sweepkeyfile", p, /*wallet=*/false);
            return tr("%1 keys read. %2 coins ready to move, %3 QDC in total. %4 coins not mature yet.")
                .arg(r["keys"].getInt<int>()).arg(r["coins"].getInt<int>()).arg(Q(r["amount"].getValStr())).arg(r["immature"].getInt<int>());
        });
    });
    connect(move, &QPushButton::clicked, [this, path, status] {
        if (QMessageBox::question(this, tr("Move coins"), tr("Move all ready coins of this key file into this wallet now? Vault keys take about a second per coin.")) != QMessageBox::Yes) return;
        const std::string file = S(path->text());
        RunInBackground(status, tr("Signing and sending… (this can take a while)"), [this, file] {
            UniValue p(UniValue::VARR);
            p.push_back(file);
            p.push_back(NewAddress(true).toStdString());
            const UniValue r = Rpc("sweepkeyfile", p, /*wallet=*/false);
            return tr("Done: %1 coins (%2 QDC) moved in %3 payments. They show in the wallet after they confirm.")
                .arg(r["coins"].getInt<int>()).arg(Q(r["amount"].getValStr())).arg(r["txids"].size());
        });
    });
    return w;
}

QWidget* QuidToolsDialog::MakeMiningTab()
{
    auto* w = new QWidget;
    auto* lay = new QVBoxLayout(w);
    lay->addWidget(Note(tr("Make a list of new addresses of this wallet for mining. The built-in miner pays each block to the next address "
                           "in the list (block 1 to address 1, block 2 to address 2, … then round again). "
                           "To use it: Settings → Options → Open Configuration File, add the line\n"
                           "mineaddressfile=<the file you saved>\n(and remove any mine= line), then restart the wallet.")));
    auto* form = new QFormLayout;
    auto* count = new QSpinBox;
    count->setRange(1, 50000);
    count->setValue(1000);
    auto* type = new QComboBox;
    type->addItem(tr("Fast (qd1r, from block 3000)"));
    type->addItem(tr("Vault (qd1z, slower to make)"));
    form->addRow(tr("How many addresses"), count);
    form->addRow(tr("Kind"), type);
    lay->addLayout(form);
    auto* save = new QPushButton(tr("Make and save the list…"));
    lay->addWidget(save);
    auto* status = Status();
    lay->addWidget(status);
    lay->addStretch();
    connect(save, &QPushButton::clicked, [this, count, type, status] {
        const QString file = QFileDialog::getSaveFileName(this, tr("Save address list"), "mining-addresses.csv", tr("CSV (*.csv)"));
        if (file.isEmpty()) return;
        const int n = count->value();
        const bool fast = type->currentIndex() == 0;
        RunInBackground(status, tr("Making %1 addresses…").arg(n), [this, file, n, fast] {
            std::string out{"number,address\n"};
            for (int i = 1; i <= n; ++i) {
                UniValue p(UniValue::VARR);
                p.push_back("mining");
                p.push_back(fast ? "fast" : "vault");
                out += strprintf("%d,%s\n", i, Rpc("getnewaddress", p).get_str());
            }
            if (!WriteAll(file, out)) return tr("Could not write %1").arg(file);
            return tr("Saved %1 addresses to %2").arg(n).arg(file);
        });
    });
    return w;
}

QWidget* QuidToolsDialog::MakeTimeLockTab()
{
    auto* w = new QWidget;
    auto* lay = new QVBoxLayout(w);
    lay->addWidget(Note(tr("For inheritance or a gift for later: make a signed payment that the network only accepts from a chosen date. "
                           "Save the file and give it to the person (or keep it). From that date on, anyone holding the file can send it.\n"
                           "Until then the coins stay yours: the wallet sets them aside, and if you spend them anyway the saved payment simply stops working. "
                           "It is not a lock the network enforces on you.")));
    auto* form = new QFormLayout;
    auto* to = new QLineEdit;
    auto* amount = new QLineEdit;
    auto* when = new QDateTimeEdit(QDateTime::currentDateTime().addYears(1));
    when->setCalendarPopup(true);
    form->addRow(tr("Pay to address"), to);
    form->addRow(tr("Amount (QDC)"), amount);
    form->addRow(tr("Not before (about)"), when);
    lay->addLayout(form);
    auto* make = new QPushButton(tr("Make and save the payment…"));
    auto* send = new QPushButton(tr("Send a saved payment now…"));
    lay->addWidget(make);
    lay->addWidget(send);
    auto* status = Status();
    lay->addWidget(status);
    lay->addStretch();
    connect(make, &QPushButton::clicked, [this, to, amount, when, status] {
        const QString file = QFileDialog::getSaveFileName(this, tr("Save time-locked payment"), "time-locked-payment.txt", tr("Text (*.txt)"));
        if (file.isEmpty()) return;
        const std::string addr = S(to->text()), amt = S(amount->text());
        const int64_t secs = QDateTime::currentDateTime().secsTo(when->dateTime());
        RunInBackground(status, tr("Making the payment…"), [this, file, addr, amt, secs] {
            const int height = Rpc("getblockcount", UniValue(UniValue::VARR), false).getInt<int>();
            const int unlock = height + int(std::max<int64_t>(secs, 0) / 300) + 1; // ~5 minutes per block
            UniValue outs(UniValue::VARR), o(UniValue::VOBJ);
            o.pushKV(addr, UniValue(UniValue::VNUM, amt));
            outs.push_back(o);
            UniValue opts(UniValue::VOBJ);
            opts.pushKV("locktime", unlock);
            opts.pushKV("add_to_wallet", false);
            UniValue p(UniValue::VARR);
            p.push_back(outs);
            p.push_back(NullUniValue);
            p.push_back("unset");
            p.push_back(NullUniValue);
            p.push_back(opts);
            const UniValue r = Rpc("send", p);
            const std::string hex = r["hex"].get_str();
            // Set the coins aside so the wallet does not spend them by accident.
            UniValue dp(UniValue::VARR);
            dp.push_back(hex);
            const UniValue dec = Rpc("decoderawtransaction", dp, false);
            UniValue lockins(UniValue::VARR);
            for (const UniValue& in : dec["vin"].getValues()) {
                UniValue x(UniValue::VOBJ);
                x.pushKV("txid", in["txid"]);
                x.pushKV("vout", in["vout"]);
                lockins.push_back(x);
            }
            UniValue lp(UniValue::VARR);
            lp.push_back(false);
            lp.push_back(lockins);
            lp.push_back(true);
            Rpc("lockunspent", lp);
            const std::string text = strprintf("Quidcoin time-locked payment. Valid from block %d (about %s).\n"
                                               "To send it: Quidcoin wallet, Tools, Time-locked payment, Send a saved payment, or: quidcoin-cli sendrawtransaction <hex>\n%s\n",
                                               unlock, "the date you chose", hex);
            if (!WriteAll(file, text)) return tr("Could not write %1").arg(file);
            return tr("Saved. The payment works from block %1. The coins are set aside in this wallet.").arg(unlock);
        });
    });
    connect(send, &QPushButton::clicked, [this, status] {
        const QString file = QFileDialog::getOpenFileName(this, tr("Saved payment"), QString(), tr("Text (*.txt);;All files (*)"));
        if (file.isEmpty()) return;
        std::string hex;
        for (const auto& line : util::SplitString(ReadAll(file), "\n")) {
            const std::string t{util::TrimString(line)};
            if (t.size() > 100 && IsHex(t)) hex = t;
        }
        RunInBackground(status, tr("Sending…"), [this, hex] {
            if (hex.empty()) return tr("No payment found in that file.");
            UniValue p(UniValue::VARR);
            p.push_back(hex);
            try {
                return tr("Sent: %1").arg(Q(Rpc("sendrawtransaction", p, false).get_str()));
            } catch (const UniValue& e) {
                const std::string m = e.find_value("message").isStr() ? e.find_value("message").get_str() : "";
                if (m.find("non-final") != std::string::npos) return tr("Too early: this payment is not valid yet.");
                throw;
            }
        });
    });
    return w;
}

QWidget* QuidToolsDialog::MakeTimestampTab()
{
    auto* w = new QWidget;
    auto* lay = new QVBoxLayout(w);
    lay->addWidget(Note(tr("Prove a file existed at a certain time: a fingerprint (SHA-256) is written into the chain. The file itself stays on your computer. "
                           "Fee: 1/3 of the block reward per 10,000 bytes, counted in 100-byte steps from block 5555, so one fingerprint costs about 1/300 of a block reward (about 0.07 QDC).")));
    auto* pub = new QRadioButton(tr("Public: fingerprint of the file only. Anyone who has the same file can see it was stamped."));
    auto* priv = new QRadioButton(tr("Private (secret salt): the wallet mixes a random secret into the fingerprint and saves it in a .qdcsalt file next to your file. "
                                     "Nobody can guess the file from the chain, even a short or predictable one (a bid, a vote, a price). To prove it later, show the file AND the .qdcsalt file."));
    pub->setChecked(true);
    lay->addWidget(pub);
    lay->addWidget(priv);
    auto* row = new QHBoxLayout;
    auto* path = new QLineEdit;
    auto* browse = new QPushButton(tr("Choose file…"));
    row->addWidget(new QLabel(tr("File")));
    row->addWidget(path);
    row->addWidget(browse);
    lay->addLayout(row);
    auto* stamp = new QPushButton(tr("Write its fingerprint into the chain"));
    lay->addWidget(stamp);
    auto* form = new QFormLayout;
    auto* txid = new QLineEdit;
    auto* saltrow = new QHBoxLayout;
    auto* salt = new QLineEdit;
    salt->setPlaceholderText(tr("only for Private stamps"));
    auto* saltbrowse = new QPushButton(tr("Choose…"));
    saltrow->addWidget(salt);
    saltrow->addWidget(saltbrowse);
    form->addRow(tr("Transaction id (to check)"), txid);
    form->addRow(tr("Salt file (.qdcsalt)"), saltrow);
    lay->addLayout(form);
    auto* check = new QPushButton(tr("Check the file against that transaction"));
    lay->addWidget(check);
    auto* status = Status();
    lay->addWidget(status);
    lay->addStretch();
    connect(browse, &QPushButton::clicked, [this, path, salt, txid] {
        const QString f = QFileDialog::getOpenFileName(this, tr("File"));
        if (f.isEmpty()) return;
        path->setText(f);
        // A salt file next to the file means a Private stamp: fill it in for checking.
        const QString sf = f + ".qdcsalt";
        if (QFile::exists(sf)) {
            salt->setText(sf);
            const SaltInfo si = ReadSaltFile(sf);
            if (!si.txid.empty()) txid->setText(Q(si.txid));
        } else {
            salt->clear();
        }
    });
    connect(saltbrowse, &QPushButton::clicked, [this, salt, txid] {
        const QString f = QFileDialog::getOpenFileName(this, tr("Salt file"), QString(), tr("Salt files (*.qdcsalt);;All files (*)"));
        if (f.isEmpty()) return;
        salt->setText(f);
        const SaltInfo si = ReadSaltFile(f);
        if (!si.txid.empty() && txid->text().trimmed().isEmpty()) txid->setText(Q(si.txid));
    });
    connect(stamp, &QPushButton::clicked, [this, path, status, txid, priv, salt] {
        const QString file = path->text().trimmed();
        if (!priv->isChecked()) {
            bool ok;
            const std::string h = FileSha256(file, ok);
            if (!ok) { status->setText(tr("Cannot read the file.")); return; }
            if (QMessageBox::question(this, tr("Timestamp"), tr("PUBLIC stamp: write fingerprint %1 into the chain? This is a payment with the text fee.").arg(Q(h))) != QMessageBox::Yes) return;
            RunInBackground(status, tr("Sending…"), [this, h] {
                const std::string id = SendFingerprint(h);
                return tr("Done. Fingerprint %1 is in transaction %2. Keep this transaction id with the file.").arg(Q(h)).arg(Q(id));
            });
            return;
        }
        // Private: new random secret salt, saved BEFORE anything is sent.
        const std::vector<unsigned char> s{MakeSalt()};
        bool ok;
        const std::string h = SaltedFileSha256(file, s, ok);
        if (!ok) { status->setText(tr("Cannot read the file.")); return; }
        const QString sf = FreeSaltPath(file);
        if (QMessageBox::question(this, tr("Timestamp"), tr("PRIVATE stamp: the secret salt will be saved as\n%1\n\nKeep that file with your file. Without it the stamp can never be proved.\n\nWrite salted fingerprint %2 into the chain? This is a payment with the text fee.").arg(sf).arg(Q(h))) != QMessageBox::Yes) return;
        if (!WriteSaltFile(sf, QFileInfo(file).fileName(), s, h)) { status->setText(tr("Cannot save the salt file %1. Nothing was sent.").arg(sf)); return; }
        salt->setText(sf);
        RunInBackground(status, tr("Sending…"), [this, h, s, sf, file] {
            const std::string id = SendFingerprint(h);
            const bool saved = AppendTxid(sf, id);
            QString msg = tr("Done. Salted fingerprint %1 is in transaction %2.\nSecret salt saved in %3. Keep the file and the .qdcsalt file together; share them only when you want to prove it.").arg(Q(h)).arg(Q(id)).arg(sf);
            if (!saved) msg += tr("\nWARNING: could not add the transaction id to the salt file. Write it down: %1").arg(Q(id));
            return msg;
        });
    });
    connect(check, &QPushButton::clicked, [this, path, status, txid, salt] {
        const QString file = path->text().trimmed();
        const QString sf = salt->text().trimmed();
        bool ok;
        std::string h;
        if (sf.isEmpty()) {
            h = FileSha256(file, ok);
        } else {
            const SaltInfo si = ReadSaltFile(sf);
            if (si.salt.size() != 32) { status->setText(tr("The salt file %1 cannot be read or has no valid salt.").arg(sf)); return; }
            h = SaltedFileSha256(file, si.salt, ok);
        }
        if (!ok) { status->setText(tr("Cannot read the file.")); return; }
        const std::string id = S(txid->text());
        if (id.empty()) { status->setText(tr("Enter the transaction id.")); return; }
        const bool salted = !sf.isEmpty();
        RunInBackground(status, tr("Checking…"), [this, h, id, salted] {
            const UniValue tx = GetTx(id);
            bool found{false};
            for (const UniValue& o : tx["vout"].getValues()) {
                if (HexStr(OpReturnData(o["scriptPubKey"]["hex"].get_str())) == h) found = true;
            }
            if (!found) return salted ? tr("NO MATCH: this transaction does not hold the salted fingerprint of this file with this salt file.")
                                      : tr("NO MATCH: this transaction does not hold the fingerprint of this file. (For a Private stamp, choose its .qdcsalt file too.)");
            if (!tx.exists("blocktime")) return tr("Match, but the transaction is not in a block yet.");
            const QDateTime t = QDateTime::fromSecsSinceEpoch(tx["blocktime"].getInt<int64_t>());
            return (salted ? tr("MATCH (private stamp): this file existed on %1 (block time).") : tr("MATCH: this file existed on %1 (block time).")).arg(t.toString());
        });
    });
    return w;
}

std::string QuidToolsDialog::SendFingerprint(const std::string& hex)
{
    UniValue outs(UniValue::VARR), o(UniValue::VOBJ);
    o.pushKV("data", hex);
    outs.push_back(o);
    UniValue p(UniValue::VARR);
    p.push_back(outs);
    const UniValue r = Rpc("send", p);
    return r["txid"].get_str();
}

QWidget* QuidToolsDialog::MakeVaultTab()
{
    auto* w = new QWidget;
    auto* lay = new QVBoxLayout(w);
    lay->addWidget(Note(tr("A shared vault needs 2 of 3 people to agree before coins move. Each person makes a vault key and shares only the PUBLIC key. "
                           "Put the three public keys in the same order everywhere. One person starts a payment, a second adds a signature and sends it.")));
    auto* mk = new QPushButton(tr("Make my vault key and save it…"));
    lay->addWidget(mk);
    auto* form = new QFormLayout;
    auto* pk1 = new QLineEdit; auto* pk2 = new QLineEdit; auto* pk3 = new QLineEdit;
    form->addRow(tr("Public key 1"), pk1);
    form->addRow(tr("Public key 2"), pk2);
    form->addRow(tr("Public key 3"), pk3);
    lay->addLayout(form);
    auto* addr = new QPushButton(tr("Show the vault address"));
    lay->addWidget(addr);
    auto* form2 = new QFormLayout;
    auto* to = new QLineEdit;
    auto* amount = new QLineEdit;
    auto* keyfile = new QLineEdit;
    form2->addRow(tr("Pay to address"), to);
    form2->addRow(tr("Amount (QDC)"), amount);
    form2->addRow(tr("My vault key file"), keyfile);
    lay->addLayout(form2);
    auto* start = new QPushButton(tr("Start a payment (first signature)"));
    lay->addWidget(start);
    auto* hexbox = new QPlainTextEdit;
    hexbox->setPlaceholderText(tr("Payment to pass on (or paste the one you received here)"));
    lay->addWidget(hexbox);
    auto* finish = new QPushButton(tr("Add my signature and send"));
    lay->addWidget(finish);
    auto* status = Status();
    lay->addWidget(status);

    auto keys = [pk1, pk2, pk3] {
        UniValue a(UniValue::VARR);
        a.push_back(S(pk1->text())); a.push_back(S(pk2->text())); a.push_back(S(pk3->text()));
        return a;
    };
    auto my_key = [keyfile]() -> std::string {
        for (const auto& f : util::SplitString(ReadAll(keyfile->text().trimmed()), "\n\r\t ,\"{}:")) {
            if (f.size() == 256 && IsHex(f)) return f;
        }
        return {};
    };
    connect(mk, &QPushButton::clicked, [this, status] {
        const QString file = QFileDialog::getSaveFileName(this, tr("Save my vault key (SECRET)"), "my-vault-key.txt", tr("Text (*.txt)"));
        if (file.isEmpty()) return;
        const UniValue k = Rpc("pqgetnewkey", UniValue(UniValue::VARR), false);
        const std::string text = strprintf("Quidcoin vault key. SECRET: anyone with this file is one of the 3 signers.\npublic key: %s\nprivate key: %s\n",
                                           k["pubkey"].get_str(), k["privkey"].get_str());
        if (!WriteAll(file, text)) { status->setText(tr("Could not write the file.")); return; }
        status->setText(tr("Saved. Your PUBLIC key (share this one): %1").arg(Q(k["pubkey"].get_str())));
    });
    connect(addr, &QPushButton::clicked, [this, keys, status] {
        try {
            UniValue p(UniValue::VARR);
            p.push_back(keys());
            status->setText(tr("Vault address: %1").arg(Q(Rpc("pqcreatemultisig", p, false)["address"].get_str())));
        } catch (const UniValue& e) {
            status->setText(tr("Error: %1").arg(Q(e.find_value("message").getValStr())));
        }
    });
    connect(start, &QPushButton::clicked, [this, keys, my_key, to, amount, hexbox, status] {
        const UniValue ks = keys();
        const std::string dest = S(to->text()), amt = S(amount->text()), sk = my_key();
        if (sk.empty()) { status->setText(tr("No private key found in the key file.")); return; }
        RunInBackground(status, tr("Finding the vault's coins and signing…"), [this, ks, dest, amt, sk, hexbox] {
            UniValue p(UniValue::VARR);
            p.push_back(ks);
            const std::string vault = Rpc("pqcreatemultisig", p, false)["address"].get_str();
            UniValue sp(UniValue::VARR), descs(UniValue::VARR);
            descs.push_back("addr(" + vault + ")");
            sp.push_back("start");
            sp.push_back(descs);
            const UniValue scan = Rpc("scantxoutset", sp, false);
            UniValue ins(UniValue::VARR);
            CAmount total{0};
            for (const UniValue& u : scan["unspents"].getValues()) {
                UniValue x(UniValue::VOBJ);
                x.pushKV("txid", u["txid"]);
                x.pushKV("vout", u["vout"]);
                ins.push_back(x);
                total += AmountFromValue(u["amount"]);
            }
            if (ins.empty()) return tr("The vault %1 has no coins.").arg(Q(vault));
            const CAmount want{AmountFromValue(UniValue(UniValue::VNUM, amt))};
            const CAmount fee{CAmount(ins.size()) * 15200 * 3 + 600};
            if (total < want + fee) return tr("Not enough in the vault (%1 QDC).").arg(Q(FormatMoney(total)));
            UniValue outs(UniValue::VARR), o1(UniValue::VOBJ), o2(UniValue::VOBJ);
            o1.pushKV(dest, ValueFromAmount(want));
            outs.push_back(o1);
            if (total - want - fee > 100000) { o2.pushKV(vault, ValueFromAmount(total - want - fee)); outs.push_back(o2); }
            UniValue cp(UniValue::VARR);
            cp.push_back(ins);
            cp.push_back(outs);
            const std::string raw = Rpc("createrawtransaction", cp, false).get_str();
            UniValue sgp(UniValue::VARR), privs(UniValue::VARR), sets(UniValue::VARR);
            privs.push_back(sk);
            sets.push_back(ks);
            sgp.push_back(raw);
            sgp.push_back(privs);
            sgp.push_back(sets);
            const std::string hex = Rpc("pqsignrawtransaction", sgp, false)["hex"].get_str();
            QMetaObject::invokeMethod(hexbox, [hexbox, hex] { hexbox->setPlainText(Q(hex)); }, Qt::QueuedConnection);
            return tr("Signed once. Copy the text in the box and send it to a second vault owner.");
        });
    });
    connect(finish, &QPushButton::clicked, [this, keys, my_key, hexbox, status] {
        const UniValue ks = keys();
        const std::string hex = S(hexbox->toPlainText()), sk = my_key();
        if (sk.empty()) { status->setText(tr("No private key found in the key file.")); return; }
        RunInBackground(status, tr("Signing…"), [this, ks, hex, sk] {
            UniValue sgp(UniValue::VARR), privs(UniValue::VARR), sets(UniValue::VARR);
            privs.push_back(sk);
            sets.push_back(ks);
            sgp.push_back(hex);
            sgp.push_back(privs);
            sgp.push_back(sets);
            const UniValue r = Rpc("pqsignrawtransaction", sgp, false);
            if (!r["complete"].get_bool()) return tr("Still needs another signature (or the keys/order do not match).");
            UniValue p(UniValue::VARR);
            p.push_back(r["hex"].get_str());
            return tr("Sent: %1").arg(Q(Rpc("sendrawtransaction", p, false).get_str()));
        });
    });
    return w;
}

QWidget* QuidToolsDialog::MakeTextTab()
{
    auto* w = new QWidget;
    auto* lay = new QVBoxLayout(w);
    lay->addWidget(Note(tr("Save text in the chain, exactly as written (up to 1,000,000 bytes). Anyone can read it, forever. "
                           "Fee: 1/3 of the block reward for each 10,000 bytes, counted in 100-byte steps from block 5555. It goes to the miners of the next 10 blocks.")));
    auto* text = new QPlainTextEdit;
    lay->addWidget(text);
    auto* size = new QLabel;
    lay->addWidget(size);
    connect(text, &QPlainTextEdit::textChanged, [text, size] {
        const int n = text->toPlainText().toUtf8().size();
        size->setText(QObject::tr("%1 bytes = %2 fee unit(s)").arg(n).arg((n + 6 + 9999) / 10000));
    });
    auto* save = new QPushButton(tr("Save this text in the chain"));
    lay->addWidget(save);
    auto* form = new QFormLayout;
    auto* txid = new QLineEdit;
    form->addRow(tr("Transaction id"), txid);
    lay->addLayout(form);
    auto* read = new QPushButton(tr("Read the text of that transaction"));
    lay->addWidget(read);
    auto* status = Status();
    lay->addWidget(status);
    connect(save, &QPushButton::clicked, [this, text, status] {
        const QByteArray b = text->toPlainText().toUtf8();
        if (b.isEmpty()) return;
        if (QMessageBox::question(this, tr("Save text"), tr("Save %1 bytes in the chain for everyone to read, forever?").arg(b.size())) != QMessageBox::Yes) return;
        const std::string hex = HexStr(std::span<const unsigned char>{reinterpret_cast<const unsigned char*>(b.data()), size_t(b.size())});
        RunInBackground(status, tr("Sending…"), [this, hex] {
            UniValue outs(UniValue::VARR), o(UniValue::VOBJ);
            o.pushKV("data", hex);
            outs.push_back(o);
            UniValue p(UniValue::VARR);
            p.push_back(outs);
            const UniValue r = Rpc("send", p);
            return tr("Saved in transaction %1").arg(Q(r["txid"].get_str()));
        });
    });
    connect(read, &QPushButton::clicked, [this, txid, text, status] {
        const std::string id = S(txid->text());
        RunInBackground(status, tr("Reading…"), [this, id, text] {
            const UniValue tx = GetTx(id);
            std::string all;
            for (const UniValue& o : tx["vout"].getValues()) all += OpReturnData(o["scriptPubKey"]["hex"].get_str());
            if (all.empty()) return tr("That transaction has no text.");
            const QString t = QString::fromUtf8(all.data(), int(all.size()));
            QMetaObject::invokeMethod(text, [text, t] { text->setPlainText(t); }, Qt::QueuedConnection);
            return tr("Text loaded into the box above (%1 bytes).").arg(all.size());
        });
    });
    return w;
}

// Copyright (c) 2026 The Quidcoin developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <qt/quidnetwork.h>

#include <common/args.h>
#include <interfaces/node.h>
#include <qt/qrimagewidget.h>
#include <univalue.h>
#include <util/fs.h>

#include <QApplication>
#include <QClipboard>
#include <QFile>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPointer>
#include <QProgressDialog>
#include <QPushButton>
#include <QRadioButton>
#include <QTextStream>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

#include <thread>

namespace {
QString Q(const std::string& s) { return QString::fromStdString(s); }

QLabel* Note(const QString& text)
{
    auto* l = new QLabel(text);
    l->setWordWrap(true);
    return l;
}

//! Keys this dialog manages in quidcoin.conf. A new choice comments the old lines out (nothing is deleted).
const QStringList MANAGED{"network", "proxy", "onion", "onlynet", "bind", "listen", "listenonion", "torcontrol", "discover", "natpmp"};

QString CurrentChoice()
{
    const std::string n{gArgs.GetArg("-network", "")};
    if (!n.empty()) return Q(n);
    const auto only{gArgs.GetArgs("-onlynet")};
    if (only.size() == 1 && only[0] == "onion") return "tor";
    if (!gArgs.GetArg("-proxy", "").empty()) return "tor";
    return "tor";
}
} // namespace

bool QuidWriteNetworkChoice(const QString& choice, QString& error)
{
    const QString path{Q(fs::PathToString(gArgs.GetConfigFilePath()))};
    QStringList lines;
    {
        QFile f(path);
        if (f.exists()) {
            if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) { error = QObject::tr("Cannot read %1").arg(path); return false; }
            lines = QString::fromUtf8(f.readAll()).split('\n');
        }
    }
    // The wallet's own Tor (started by the launcher) listens on 9360/9361; a plain node uses 9050/9051.
    QString tor_socks{"127.0.0.1:9050"}, tor_control{"127.0.0.1:9051"}, onion_bind{"127.0.0.1:27334=onion"};
    for (const QString& raw : lines) {
        const QString l{raw.trimmed()};
        if (l.startsWith("proxy=127.0.0.1:9360") || l.startsWith("onion=127.0.0.1:9360") || l.startsWith("#q4444 proxy=127.0.0.1:9360") || l.startsWith("#q4444 onion=127.0.0.1:9360")) {
            tor_socks = "127.0.0.1:9360"; tor_control = "127.0.0.1:9361"; onion_bind = "127.0.0.1:27382=onion";
        }
    }
    QStringList out;
    for (const QString& raw : lines) {
        const QString l{raw.trimmed()};
        const int eq = l.indexOf('=');
        const QString key{eq > 0 ? l.left(eq).trimmed().toLower() : QString()};
        if (!key.isEmpty() && !l.startsWith('#') && MANAGED.contains(key)) {
            out << "#q4444 " + l; // kept, switched off
        } else if (l.startsWith("# Network choice (Quidcoin Wallet)")) {
            // old header: drop, a new one follows
        } else {
            out << raw;
        }
    }
    while (!out.isEmpty() && out.last().trimmed().isEmpty()) out.removeLast();
    out << "# Network choice (Quidcoin Wallet): tor, clearnet or both. Lines marked #q4444 were switched off by it.";
    out << "network=" + choice;
    if (choice == "tor") {
        out << "proxy=" + tor_socks << "onlynet=onion" << "bind=127.0.0.1" << "bind=" + onion_bind << "listenonion=1" << "torcontrol=" + tor_control << "discover=0" << "natpmp=0";
    } else if (choice == "both") {
        out << "onion=" + tor_socks << "listen=1" << "bind=0.0.0.0" << "bind=" + onion_bind << "listenonion=1" << "torcontrol=" + tor_control << "natpmp=1";
    } else {
        out << "listen=1" << "listenonion=0" << "natpmp=1";
    }
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) { error = QObject::tr("Cannot write %1").arg(path); return false; }
    f.write((out.join("\n") + "\n").toUtf8());
    return true;
}

QuidNetworkDialog::QuidNetworkDialog(interfaces::Node& node, const QString& wallet_name, QWidget* parent)
    : QDialog(parent), m_node(node), m_wallet_name(wallet_name)
{
    setWindowTitle(tr("Network and sharing"));
    resize(680, 640);
    auto* lay = new QVBoxLayout(this);

    lay->addWidget(Note(tr("<b>How your wallet connects</b> (Tor is the default)")));
    auto* tor = new QRadioButton(tr("Tor (private): your home IP address stays hidden. Slower to sync."));
    auto* clear = new QRadioButton(tr("Clearnet (normal internet, IPv4/IPv6): faster, but other nodes see your home IP address. "
                                      "Only works if some clearnet Quidcoin nodes exist."));
    auto* both = new QRadioButton(tr("Both: clearnet plus Tor nodes. Faster and reaches everyone, but shows your home IP address."));
    const QString cur{CurrentChoice()};
    (cur == "clearnet" ? clear : cur == "both" ? both : tor)->setChecked(true);
    lay->addWidget(tor);
    lay->addWidget(clear);
    lay->addWidget(both);
    lay->addWidget(Note(tr("Whatever you choose, your wallet also helps others: it shares the chain (acts as a seed) on that network.")));
    auto* save = new QPushButton(tr("Save choice (takes effect after restarting the wallet)"));
    lay->addWidget(save);
    auto* status = Note(QString());
    connect(save, &QPushButton::clicked, [=, this] {
        const QString choice{clear->isChecked() ? "clearnet" : both->isChecked() ? "both" : "tor"};
        if (choice != "tor" && QMessageBox::question(this, tr("Network"), tr("With %1, other nodes can see your home IP address. Continue?").arg(choice)) != QMessageBox::Yes) return;
        QString err;
        status->setText(QuidWriteNetworkChoice(choice, err) ? tr("Saved: %1. Close and start the wallet again to use it.").arg(choice) : err);
    });

    lay->addSpacing(12);
    lay->addWidget(Note(tr("<b>Share my node</b>: give this link to friends so their wallet can connect to yours.")));
    auto* mine = new QLineEdit;
    mine->setReadOnly(true);
    lay->addWidget(mine);
    auto* qr = new QRImageWidget;
    lay->addWidget(qr);
    auto* row = new QHBoxLayout;
    auto* copy = new QPushButton(tr("Copy link"));
    auto* announce = new QPushButton(tr("Announce my node on the chain (pays a small data fee)"));
    row->addWidget(copy);
    row->addWidget(announce);
    lay->addLayout(row);
    QString my_addr;
    try {
        const UniValue info{m_node.executeRpc("getnetworkinfo", UniValue(UniValue::VARR), "")};
        for (const UniValue& a : info["localaddresses"].getValues()) {
            const QString host{Q(a["address"].get_str())};
            const QString hp{host.contains(':') && !host.endsWith(".onion") ? "[" + host + "]" : host};
            my_addr = hp + ":" + QString::number(a["port"].getInt<int>());
            if (host.endsWith(".onion")) break; // prefer the onion address
        }
    } catch (...) {}
    if (my_addr.isEmpty()) {
        mine->setText(tr("No reachable address yet (Tor may still be starting). Open this window again in a minute."));
        copy->setEnabled(false);
        announce->setEnabled(false);
    } else {
        mine->setText("quidcoin-node:" + my_addr);
        qr->setQR("quidcoin-node:" + my_addr, my_addr);
    }
    connect(copy, &QPushButton::clicked, [mine] { QApplication::clipboard()->setText(mine->text()); });
    connect(announce, &QPushButton::clicked, [=, this] {
        if (m_wallet_name.isNull()) { status->setText(tr("Open a wallet first.")); return; }
        if (QMessageBox::question(this, tr("Announce"), tr("Write \"qdcnode:%1\" into the chain so every node can find yours? "
                                                           "This shows the address publicly (for clearnet: your IP address).").arg(my_addr)) != QMessageBox::Yes) return;
        try {
            UniValue p(UniValue::VARR);
            p.push_back("qdcnode:" + my_addr.toStdString());
            const UniValue r{m_node.executeRpc("senddata", p, "/wallet/" + QUrl::toPercentEncoding(m_wallet_name).toStdString())};
            status->setText(tr("Announced in transaction %1.").arg(Q(r["txid"].get_str())));
        } catch (const UniValue& e) {
            status->setText(tr("Error: %1").arg(Q(e.find_value("message").isStr() ? e.find_value("message").get_str() : e.write())));
        } catch (const std::exception& e) {
            status->setText(tr("Error: %1").arg(e.what()));
        }
    });

    lay->addSpacing(12);
    lay->addWidget(Note(tr("<b>Add a node</b>: paste a friend's link or address (for example quidcoin-node:abc…xyz.onion:27333).")));
    auto* addrow = new QHBoxLayout;
    auto* other = new QLineEdit;
    auto* add = new QPushButton(tr("Add"));
    addrow->addWidget(other);
    addrow->addWidget(add);
    lay->addLayout(addrow);
    connect(add, &QPushButton::clicked, [=, this] {
        QString a{other->text().trimmed()};
        if (a.startsWith("quidcoin-node:")) a = a.mid(14);
        if (a.isEmpty()) return;
        try {
            UniValue p(UniValue::VARR);
            p.push_back(a.toStdString());
            p.push_back("add");
            m_node.executeRpc("addnode", p, "");
        } catch (...) {} // already added is fine
        QFile f(Q(fs::PathToString(gArgs.GetConfigFilePath())));
        if (f.open(QIODevice::Append | QIODevice::Text)) f.write(("addnode=" + a + "\n").toUtf8());
        status->setText(tr("Added %1 (kept after restart too).").arg(a));
    });
    lay->addWidget(status);
    lay->addStretch();
}

QuidSplitWatcher::QuidSplitWatcher(interfaces::Node& node, QWidget* parent)
    : QObject(parent), m_node(node), m_parent(parent), m_timer(new QTimer(this))
{
    connect(m_timer, &QTimer::timeout, this, &QuidSplitWatcher::check);
    m_timer->start(60 * 1000);
}

void QuidSplitWatcher::check()
{
    if (m_busy) return;
    UniValue r;
    try {
        r = m_node.executeRpc("getchainsplit", UniValue(UniValue::VARR), "");
    } catch (...) {
        return;
    }
    if (!r["split"].get_bool() || !r["switch_offered"].get_bool()) return;
    const QString tip{Q(r["other_tip"].get_str())};
    if (tip == m_dismissed_tip) return;
    m_busy = true;
    QMessageBox box(QMessageBox::Warning, tr("Chain split"), Q(r["message"].get_str()) +
                    tr("\n\nOnly switch if you are sure it is the right chain (check BitcoinTalk or other nodes)."), QMessageBox::NoButton, m_parent);
    QPushButton* sw = box.addButton(tr("Switch"), QMessageBox::AcceptRole);
    box.addButton(tr("Not now"), QMessageBox::RejectRole);
    box.exec();
    m_busy = false;
    if (box.clickedButton() == sw) {
        doSwitch(tip);
    } else {
        m_dismissed_tip = tip; // ask again only if the other chain changes
    }
}

void QuidSplitWatcher::doSwitch(const QString& tip)
{
    m_busy = true;
    auto* progress = new QProgressDialog(tr("Switching chains: rolling back our blocks…"), QString(), 0, 0, m_parent);
    progress->setWindowTitle(tr("Switching"));
    progress->setMinimumDuration(0);
    progress->setAttribute(Qt::WA_DeleteOnClose);
    progress->show();
    auto* poll = new QTimer(progress);
    QPointer<QProgressDialog> pd(progress);
    connect(poll, &QTimer::timeout, progress, [this, pd] {
        try {
            const UniValue s{m_node.executeRpc("getchainsplit", UniValue(UniValue::VARR), "")};
            if (pd && s["split"].get_bool()) pd->setLabelText(Q(s["message"].get_str()) + tr("\nPayments in undone blocks go back to waiting."));
        } catch (...) {}
    });
    poll->start(2000);
    QPointer<QuidSplitWatcher> self(this);
    std::thread([this, self, pd, tip] {
        QString result;
        try {
            UniValue p(UniValue::VARR);
            p.push_back(tip.toStdString());
            const UniValue r{m_node.executeRpc("switchchain", p, "")};
            result = tr("Done. Now at block %1.").arg(r["height"].getInt<int>());
        } catch (const UniValue& e) {
            result = tr("Not finished: %1").arg(Q(e.find_value("message").isStr() ? e.find_value("message").get_str() : e.write()));
        } catch (const std::exception& e) {
            result = tr("Not finished: %1").arg(e.what());
        }
        if (!self) return;
        QMetaObject::invokeMethod(self, [self, pd, result] {
            if (!self) return;
            self->m_busy = false;
            if (pd) pd->close();
            QMessageBox::information(self->m_parent, QObject::tr("Switch"), result);
        }, Qt::QueuedConnection);
    }).detach();
}

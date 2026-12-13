// Copyright (c) 2026 The Quidcoin developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <qt/quidexplorer.h>

#include <chainparams.h>
#include <consensus/powalgo.h>
#include <interfaces/node.h>
#include <qt/clientmodel.h>
#include <univalue.h>

#include <QDateTime>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPointer>
#include <QPushButton>
#include <QSplitter>
#include <QTableWidget>
#include <QTextBrowser>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

#include <memory>
#include <thread>
#include <vector>

namespace {
constexpr int SHOW_BLOCKS{20};

QString Q(const std::string& s) { return QString::fromStdString(s); }
QString H(const std::string& s) { return Q(s).toHtmlEscaped(); }

QString Time(int64_t t) { return QDateTime::fromSecsSinceEpoch(t).toString("yyyy-MM-dd HH:mm:ss"); }

QString Speed(double hps)
{
    if (hps >= 1e12) return QString::number(hps / 1e12, 'f', 2) + " TH/s";
    if (hps >= 1e9) return QString::number(hps / 1e9, 'f', 2) + " GH/s";
    if (hps >= 1e6) return QString::number(hps / 1e6, 'f', 2) + " MH/s";
    if (hps >= 1e3) return QString::number(hps / 1e3, 'f', 2) + " kH/s";
    return QString::number(hps, 'f', 0) + " H/s";
}

QString Kind(const UniValue& block)
{
    const int height = block.find_value("height").getInt<int>();
    const int64_t version = block.find_value("version").getInt<int64_t>();
    if (height >= Params().GetConsensus().nQuidForkHeight && (version & QUID_SHA256D_VERSION_BIT)) return "SHA-256";
    return "RandomX";
}

/** First payout address of the coinbase (block verbosity 2), and the total paid. */
void Miner(const UniValue& block, QString& address, double& paid)
{
    address = "-";
    paid = 0;
    const UniValue& txs = block.find_value("tx");
    if (!txs.isArray() || txs.empty()) return;
    const UniValue& vout = txs[0].find_value("vout");
    for (size_t i = 0; i < vout.size(); ++i) {
        paid += vout[i].find_value("value").get_real();
        const UniValue& a = vout[i].find_value("scriptPubKey").find_value("address");
        if (address == "-" && a.isStr()) address = Q(a.get_str());
    }
}

QString Short(const QString& s, int keep = 10)
{
    return s.size() <= 2 * keep + 3 ? s : s.left(keep) + "…" + s.right(keep);
}

QString Row(const QString& name, const QString& value)
{
    return "<tr><td style='padding-right:14px'><b>" + name + "</b></td><td>" + value + "</td></tr>";
}

QString Link(const QString& id, const QString& text) { return "<a href='q:" + id + "'>" + text + "</a>"; }

struct Data {
    QString summary;
    struct B { int height; QString time, kind, miner, hash; int txs; int size; };
    std::vector<B> blocks;
};
} // namespace

QuidExplorerDialog::QuidExplorerDialog(interfaces::Node& node, ClientModel* client_model, QWidget* parent)
    : QDialog(parent), m_node(node)
{
    setWindowTitle(tr("Quidcoin explorer"));
    resize(900, 640);

    m_summary = new QLabel(tr("Loading…"));
    m_summary->setTextFormat(Qt::RichText);
    m_summary->setWordWrap(true);

    m_search = new QLineEdit;
    m_search->setPlaceholderText(tr("Block height, block hash or transaction id"));
    auto* go = new QPushButton(tr("Search"));
    auto* again = new QPushButton(tr("Refresh"));
    auto* bar = new QHBoxLayout;
    bar->addWidget(m_search, 1);
    bar->addWidget(go);
    bar->addWidget(again);

    m_table = new QTableWidget(0, 6);
    m_table->setHorizontalHeaderLabels({tr("Height"), tr("Time"), tr("Kind"), tr("Transactions"), tr("Size"), tr("Paid to")});
    m_table->verticalHeader()->setVisible(false);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setStretchLastSection(true);

    m_detail = new QTextBrowser;
    m_detail->setOpenLinks(false);
    m_detail->setHtml(tr("Click a block, or search for a block or transaction."));

    auto* split = new QSplitter(Qt::Vertical);
    split->addWidget(m_table);
    split->addWidget(m_detail);
    split->setStretchFactor(0, 1);
    split->setStretchFactor(1, 1);

    auto* lay = new QVBoxLayout(this);
    lay->addWidget(m_summary);
    lay->addLayout(bar);
    lay->addWidget(split, 1);

    connect(go, &QPushButton::clicked, [this] { search(m_search->text()); });
    connect(m_search, &QLineEdit::returnPressed, [this] { search(m_search->text()); });
    connect(again, &QPushButton::clicked, this, &QuidExplorerDialog::refresh);
    connect(m_table, &QTableWidget::cellClicked, [this](int row, int) {
        if (auto* item = m_table->item(row, 0)) search(item->text());
    });
    connect(m_detail, &QTextBrowser::anchorClicked, [this](const QUrl& url) {
        const QString s = url.toString();
        if (s.startsWith("q:")) search(s.mid(2));
    });
    if (client_model) {
        connect(client_model, &ClientModel::numBlocksChanged, [this](int count, const QDateTime&, double, SyncType header, SynchronizationState) {
            if (header == SyncType::BLOCK_SYNC && count != m_shown_height) refresh();
        });
    }
    QTimer::singleShot(0, this, &QuidExplorerDialog::refresh);
}

void QuidExplorerDialog::runInBackground(std::function<QString()> work, std::function<void(const QString&)> done)
{
    QPointer<QuidExplorerDialog> self(this);
    std::thread([self, work, done]() {
        QString result;
        try {
            result = work();
        } catch (const UniValue& e) {
            const UniValue& msg = e.find_value("message");
            result = "!" + tr("Not found or error: %1").arg(msg.isStr() ? H(msg.get_str()) : H(e.write()));
        } catch (const std::exception& e) {
            result = "!" + tr("Error: %1").arg(H(e.what()));
        }
        if (!self) return;
        QMetaObject::invokeMethod(self, [self, done, result] {
            if (self) done(result);
        }, Qt::QueuedConnection);
    }).detach();
}

void QuidExplorerDialog::refresh()
{
    if (m_busy) return;
    m_busy = true;
    auto data = std::make_shared<Data>();
    interfaces::Node* node = &m_node;
    runInBackground([node, data]() -> QString {
        const UniValue info = node->executeRpc("getblockchaininfo", UniValue(UniValue::VARR), "");
        const int tip = info.find_value("blocks").getInt<int>();
        double hps = 0;
        try { hps = node->executeRpc("getnetworkhashps", UniValue(UniValue::VARR), "").get_real(); } catch (...) {}
        int peers = 0;
        try { peers = node->executeRpc("getconnectioncount", UniValue(UniValue::VARR), "").getInt<int>(); } catch (...) {}
        int mempool = 0;
        try { mempool = node->executeRpc("getmempoolinfo", UniValue(UniValue::VARR), "").find_value("size").getInt<int>(); } catch (...) {}

        QString rx_diff = "-", sha_diff = "-";
        int rx_count = 0, sha_count = 0;
        for (int h = tip; h >= 0 && h > tip - SHOW_BLOCKS; --h) {
            UniValue p(UniValue::VARR);
            p.push_back(h);
            const std::string hash = node->executeRpc("getblockhash", p, "").get_str();
            UniValue q(UniValue::VARR);
            q.push_back(hash);
            q.push_back(2);
            const UniValue b = node->executeRpc("getblock", q, "");
            Data::B row;
            row.height = h;
            row.time = Time(b.find_value("time").getInt<int64_t>());
            row.kind = Kind(b);
            double paid;
            Miner(b, row.miner, paid);
            row.hash = Q(hash);
            row.txs = b.find_value("nTx").getInt<int>();
            row.size = b.find_value("size").getInt<int>();
            const QString diff = QString::number(b.find_value("difficulty").get_real(), 'g', 6);
            if (row.kind == "SHA-256") { ++sha_count; if (sha_diff == "-") sha_diff = diff; }
            else { ++rx_count; if (rx_diff == "-") rx_diff = diff; }
            data->blocks.push_back(row);
        }
        data->summary = "<b>" + tr("Height") + ":</b> " + QString::number(tip) +
            " &nbsp; <b>" + tr("Network speed") + ":</b> " + Speed(hps) +
            " &nbsp; <b>" + tr("Peers") + ":</b> " + QString::number(peers) +
            " &nbsp; <b>" + tr("Waiting payments") + ":</b> " + QString::number(mempool) + "<br>" +
            "<b>" + tr("Difficulty") + ":</b> RandomX " + rx_diff + " &nbsp; SHA-256 " + sha_diff +
            " &nbsp; <b>" + tr("Last %1 blocks").arg(SHOW_BLOCKS) + ":</b> RandomX " + QString::number(rx_count) +
            ", SHA-256 " + QString::number(sha_count);
        return QString();
    }, [this, data](const QString& error) {
        m_busy = false;
        if (error.startsWith("!")) { m_summary->setText(error.mid(1)); return; }
        m_summary->setText(data->summary);
        m_table->setRowCount(int(data->blocks.size()));
        for (int i = 0; i < int(data->blocks.size()); ++i) {
            const auto& b = data->blocks[i];
            m_table->setItem(i, 0, new QTableWidgetItem(QString::number(b.height)));
            m_table->setItem(i, 1, new QTableWidgetItem(b.time));
            m_table->setItem(i, 2, new QTableWidgetItem(b.kind));
            m_table->setItem(i, 3, new QTableWidgetItem(QString::number(b.txs)));
            m_table->setItem(i, 4, new QTableWidgetItem(QString::number(b.size)));
            m_table->setItem(i, 5, new QTableWidgetItem(Short(b.miner, 12)));
        }
        if (!data->blocks.empty()) m_shown_height = data->blocks.front().height;
    });
}

void QuidExplorerDialog::search(const QString& text_in)
{
    const QString text = text_in.trimmed();
    if (text.isEmpty()) return;
    m_detail->setHtml(tr("Looking up…"));
    interfaces::Node* node = &m_node;
    const std::string s = text.toStdString();
    runInBackground([node, s, text]() -> QString {
        bool is_number = false;
        const int height = text.toInt(&is_number);
        std::string block_hash;
        if (is_number) {
            UniValue p(UniValue::VARR);
            p.push_back(height);
            block_hash = node->executeRpc("getblockhash", p, "").get_str();
        } else if (s.size() == 64) {
            UniValue p(UniValue::VARR);
            p.push_back(s);
            try { node->executeRpc("getblockheader", p, ""); block_hash = s; } catch (...) {}
        } else {
            return "!" + tr("Type a block height, or a 64-character block hash or transaction id.");
        }

        QString html = "<table>";
        if (!block_hash.empty()) {
            UniValue q(UniValue::VARR);
            q.push_back(block_hash);
            q.push_back(2);
            const UniValue b = node->executeRpc("getblock", q, "");
            QString miner;
            double paid;
            Miner(b, miner, paid);
            const int h = b.find_value("height").getInt<int>();
            html = "<h3>" + tr("Block %1").arg(h) + "</h3>" + html;
            html += Row(tr("Hash"), H(block_hash));
            html += Row(tr("Time"), Time(b.find_value("time").getInt<int64_t>()));
            html += Row(tr("Kind"), Kind(b));
            html += Row(tr("Difficulty"), QString::number(b.find_value("difficulty").get_real(), 'g', 8));
            html += Row(tr("Confirmations"), QString::number(b.find_value("confirmations").getInt<int>()));
            html += Row(tr("Size"), tr("%1 bytes").arg(b.find_value("size").getInt<int>()));
            html += Row(tr("Paid to"), miner.toHtmlEscaped());
            html += Row(tr("Reward + fees"), QString::number(paid, 'f', 8) + " QDC");
            const UniValue& prev = b.find_value("previousblockhash");
            const UniValue& next = b.find_value("nextblockhash");
            QString nav;
            if (prev.isStr()) nav += Link(QString::number(h - 1), tr("« previous block"));
            if (next.isStr()) nav += (nav.isEmpty() ? "" : " &nbsp; ") + Link(QString::number(h + 1), tr("next block »"));
            if (!nav.isEmpty()) html += Row("", nav);
            html += "</table><h4>" + tr("Transactions") + "</h4>";
            const UniValue& txs = b.find_value("tx");
            for (size_t i = 0; i < txs.size(); ++i) {
                const QString id = Q(txs[i].find_value("txid").get_str());
                html += Link(id, id) + (i == 0 ? " (" + tr("new coins for the miner") + ")" : QString()) + "<br>";
            }
            return html;
        }

        UniValue p(UniValue::VARR);
        p.push_back(s);
        p.push_back(true);
        const UniValue tx = node->executeRpc("getrawtransaction", p, "");
        html = "<h3>" + tr("Transaction") + "</h3>" + html;
        html += Row(tr("Id"), H(s));
        const UniValue& bh = tx.find_value("blockhash");
        if (bh.isStr()) {
            UniValue r(UniValue::VARR);
            r.push_back(bh.get_str());
            const UniValue hdr = node->executeRpc("getblockheader", r, "");
            const int h = hdr.find_value("height").getInt<int>();
            html += Row(tr("In block"), Link(QString::number(h), QString::number(h)));
            html += Row(tr("Time"), Time(hdr.find_value("time").getInt<int64_t>()));
            html += Row(tr("Confirmations"), QString::number(tx.find_value("confirmations").getInt<int>()));
        } else {
            html += Row(tr("Status"), tr("Waiting to be mined"));
        }
        html += Row(tr("Size"), tr("%1 bytes").arg(tx.find_value("size").getInt<int>()));
        const UniValue& vin = tx.find_value("vin");
        QString from;
        for (size_t i = 0; i < vin.size(); ++i) {
            const UniValue& prev = vin[i].find_value("txid");
            if (prev.isStr()) from += Link(Q(prev.get_str()), Short(Q(prev.get_str()))) + " #" + QString::number(vin[i].find_value("vout").getInt<int>()) + "<br>";
            else from += tr("New coins (block reward)") + "<br>";
        }
        html += Row(tr("Spends"), from);
        const UniValue& vout = tx.find_value("vout");
        QString to;
        for (size_t i = 0; i < vout.size(); ++i) {
            const UniValue& spk = vout[i].find_value("scriptPubKey");
            const UniValue& a = spk.find_value("address");
            const QString amount = QString::number(vout[i].find_value("value").get_real(), 'f', 8) + " QDC";
            if (a.isStr()) to += H(a.get_str()) + " &nbsp; " + amount + "<br>";
            else if (spk.find_value("type").isStr() && spk.find_value("type").get_str() == "nulldata")
                to += tr("Text / fingerprint data (%1 bytes)").arg(spk.find_value("hex").get_str().size() / 2) + "<br>";
            else to += tr("Other script") + " &nbsp; " + amount + "<br>";
        }
        html += Row(tr("Pays"), to);
        return html + "</table>";
    }, [this](const QString& result) {
        m_detail->setHtml(result.startsWith("!") ? result.mid(1) : result);
    });
}

// Copyright (c) 2026 The Quidcoin developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOIN_QT_QUIDNETWORK_H
#define BITCOIN_QT_QUIDNETWORK_H

#include <QDialog>
#include <QObject>
#include <QString>

class QLabel;
class QTimer;
class QWidget;
namespace interfaces { class Node; }

/** Network and sharing: Tor / clearnet / both, share my node (link + QR + on-chain announcement), add a node. */
class QuidNetworkDialog : public QDialog
{
    Q_OBJECT
public:
    QuidNetworkDialog(interfaces::Node& node, const QString& wallet_name, QWidget* parent = nullptr);

private:
    interfaces::Node& m_node;
    QString m_wallet_name;
};

/** Watches for a chain split; shows one short warning with a Switch button when the other chain has
 *  4x our work for 6 hours (getchainsplit), and a little progress while switching (switchchain). */
class QuidSplitWatcher : public QObject
{
    Q_OBJECT
public:
    QuidSplitWatcher(interfaces::Node& node, QWidget* parent);

private:
    interfaces::Node& m_node;
    QWidget* m_parent;
    QTimer* m_timer;
    QString m_dismissed_tip;
    bool m_busy{false};
    void check();
    void doSwitch(const QString& tip);
};

/** Write -network choice into quidcoin.conf (tor, clearnet or both); returns false on error. */
bool QuidWriteNetworkChoice(const QString& choice, QString& error);

#endif // BITCOIN_QT_QUIDNETWORK_H

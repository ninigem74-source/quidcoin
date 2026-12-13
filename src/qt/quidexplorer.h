// Copyright (c) 2026 The Quidcoin developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOIN_QT_QUIDEXPLORER_H
#define BITCOIN_QT_QUIDEXPLORER_H

#include <QDialog>

#include <functional>

class ClientModel;
class QLabel;
class QLineEdit;
class QTableWidget;
class QTextBrowser;
namespace interfaces { class Node; }

/** Explorer window: latest blocks of this computer's own node, both difficulties,
 *  network speed, and search by block height, block hash or transaction id. Read-only. */
class QuidExplorerDialog : public QDialog
{
    Q_OBJECT
public:
    QuidExplorerDialog(interfaces::Node& node, ClientModel* client_model, QWidget* parent = nullptr);

public Q_SLOTS:
    void refresh();

private:
    interfaces::Node& m_node;
    bool m_busy{false};
    int m_shown_height{-1};
    QLabel* m_summary;
    QLineEdit* m_search;
    QTableWidget* m_table;
    QTextBrowser* m_detail;

    void runInBackground(std::function<QString()> work, std::function<void(const QString&)> done);
    void search(const QString& text);
};

#endif // BITCOIN_QT_QUIDEXPLORER_H

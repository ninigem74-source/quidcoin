// Copyright (c) 2026 The Quidcoin developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOIN_QT_QUIDTOOLS_H
#define BITCOIN_QT_QUIDTOOLS_H

#include <QDialog>

#include <functional>
#include <string>

class WalletModel;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QSpinBox;
class QComboBox;
class UniValue;

/** Quidcoin Tools window: import a key file, mining address list, time-locked payment,
 *  timestamp a file, 2-of-3 shared vault, save and read text. Uses the node's commands. */
class QuidToolsDialog : public QDialog
{
    Q_OBJECT
public:
    explicit QuidToolsDialog(WalletModel* model, QWidget* parent = nullptr);

private:
    WalletModel* m_model;
    bool m_busy{false};

    UniValue Rpc(const std::string& method, const UniValue& params, bool wallet = true);
    /** Run work in the background; done() gets its text in the window thread. */
    void RunInBackground(QLabel* status, const QString& working, std::function<QString()> work);
    QString NewAddress(bool prefer_fast);
    /** Decoded transaction (with blocktime if mined): from the chain index, or from this wallet. */
    UniValue GetTx(const std::string& txid);
    bool Unlock();

    QWidget* MakeImportTab();
    QWidget* MakeMiningTab();
    QWidget* MakeTimeLockTab();
    QWidget* MakeTimestampTab();
    std::string SendFingerprint(const std::string& hex);
    QWidget* MakeVaultTab();
    QWidget* MakeTextTab();
};

#endif // BITCOIN_QT_QUIDTOOLS_H

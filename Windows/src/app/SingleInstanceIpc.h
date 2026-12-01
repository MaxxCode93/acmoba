#pragma once

#include <QLocalServer>
#include <QObject>
#include <QStringList>
#include <QTimer>

namespace fluxcopy::app {

class SingleInstanceIpc : public QObject {
    Q_OBJECT
public:
    explicit SingleInstanceIpc(QObject* parent = nullptr);

    bool trySendArgsToPrimary(const QStringList& args);
    bool startServer();

signals:
    void showTrayFlyoutRequested();
    void sendFilesRequested(QStringList paths);

private slots:
    void onNewConnection();
    void flushPendingSend();

private:
    static QString serverName();

    QLocalServer server_;
    QStringList pendingPaths_;
    QTimer batchDebounce_;
};

} // namespace fluxcopy::app

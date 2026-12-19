#pragma once
#include <QLocalServer>
#include <QSet>
#include <QTimer>
#include <QJsonObject>
#include <functional>

class McpServer final : public QObject
{
    Q_OBJECT
public:
    using Handler = std::function<QJsonObject(const QString &, const QJsonObject &)>;
    McpServer(QObject *owner, Handler handler);
    ~McpServer() override;
    void enable(bool on);
    QString status() const;
    bool hasClient() const { return ownerSocket != nullptr; }
    QString clientName() const;
    bool recentlyActive() const { return recent.isActive(); }
    void releaseClient();
    static QString executable();
    static QString configuration();
    static QString installPrompt();
    static bool exportKit(const QString &path);
    static QJsonArray catalog();
    static int stdio();
    static QJsonObject dispatch(const QJsonObject &request, const Handler &handler);
signals:
    void statusChanged();

private:
    QLocalServer server;
    Handler invoke;
    QSet<class QLocalSocket *> sockets;
    QLocalSocket *ownerSocket = nullptr;
    QString agent, model, session;
    QJsonObject handle(QLocalSocket *peer, const QJsonObject &request);
    void clearOwner(bool remember = false);
    QTimer recent;
    QString recentStatus;
    bool enabled = false;
    bool invoking = false;
};

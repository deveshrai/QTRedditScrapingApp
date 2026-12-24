// A small MCP server (Streamable HTTP, JSON replies) so an AI model can operate the app.
//
// It listens on 127.0.0.1 only, wants "Authorization: Bearer <token>" on every request, and
// refuses requests whose Host or Origin isn't local, so that a web page can't reach it. It is
// off until it is turned on in Settings. The tools themselves are in mcptools.cpp.
#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QTcpServer>
#include <functional>

class QTcpSocket;

class McpServer : public QObject
{
    Q_OBJECT

public:
    using Handler = std::function<QJsonValue(const QString &tool, const QJsonObject &args)>; // throws QString

    McpServer(const QString &token, Handler handler, QObject *parent);

    QString listen(quint16 port); // returns "" or what went wrong
    quint16 port() const { return m_server.serverPort(); }
    static QString newToken();
    static QJsonArray toolList();

private:
    void accept();
    void handle(QTcpSocket *socket, const QByteArray &head, const QByteArray &body);
    // Answers messages one after another, then sends the replies.
    void answer(QTcpSocket *socket, QJsonArray messages, bool batch, QJsonArray replies);
    void waitIdle(QTcpSocket *socket, qint64 deadline, const std::function<void(const QJsonObject &)> &done);

    QTcpServer m_server;
    QByteArray m_token;
    Handler m_handler;
};

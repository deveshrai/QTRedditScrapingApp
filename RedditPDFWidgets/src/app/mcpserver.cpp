#include "mcpserver.h"

#include <QDateTime>
#include <QJsonDocument>
#include <QPointer>
#include <QRandomGenerator>
#include <QTcpSocket>
#include <QTimer>
#include <QUrl>

using namespace Qt::StringLiterals;

constexpr qsizetype kMaxHead = 32 * 1024, kMaxBody = 1024 * 1024;

McpServer::McpServer(const QString &token, Handler handler, QObject *parent)
    : QObject(parent), m_token(token.toLatin1()), m_handler(std::move(handler))
{
    connect(&m_server, &QTcpServer::newConnection, this, &McpServer::accept);
}

QString McpServer::newToken()
{
    quint32 random[8];
    QRandomGenerator::system()->fillRange(random);
    return QString::fromLatin1(QByteArray::fromRawData(reinterpret_cast<const char *>(random), sizeof random).toHex());
}

QString McpServer::listen(quint16 port)
{
    return m_server.listen(QHostAddress::LocalHost, port)
        ? QString() : u"Couldn't listen on 127.0.0.1:%1: %2"_s.arg(port).arg(m_server.errorString());
}

static void respond(QTcpSocket *s, const QByteArray &status, const QByteArray &body, const QByteArray &extra = {})
{
    s->write("HTTP/1.1 " + status + "\r\nContent-Type: application/json\r\nContent-Length: " + QByteArray::number(body.size())
             + "\r\nConnection: close\r\nCache-Control: no-store\r\n" + extra + "\r\n" + body);
    s->disconnectFromHost();
}

static QByteArray header(const QByteArray &head, const QByteArray &name)
{
    const QList<QByteArray> lines = head.split('\n');
    for (const QByteArray &line : lines) {
        const qsizetype colon = line.indexOf(':');
        if (colon > 0 && line.left(colon).trimmed().toLower() == name)
            return line.mid(colon + 1).trimmed();
    }
    return {};
}

void McpServer::accept()
{
    while (QTcpSocket *socket = m_server.nextPendingConnection()) {
        connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
        QTimer::singleShot(15000, socket, [socket] {
            if (!socket->property("asked").toBool())
                socket->abort(); // never finished its request
        });
        connect(socket, &QTcpSocket::readyRead, this, [this, socket] {
            if (socket->property("asked").toBool())
                return;
            const QByteArray data = socket->peek(kMaxHead + kMaxBody);
            const qsizetype end = data.indexOf("\r\n\r\n");
            if (end < 0) {
                if (data.size() > kMaxHead)
                    socket->abort();
                return;
            }
            const QByteArray head = data.left(end);
            const qint64 length = header(head, "content-length").toLongLong();
            if (length < 0 || length > kMaxBody) {
                socket->setProperty("asked", true);
                respond(socket, "413 Content Too Large", R"({"error":"body too large"})");
            } else if (data.size() >= end + 4 + length) {
                socket->setProperty("asked", true);
                socket->readAll();
                handle(socket, head, data.mid(end + 4, length));
            }
        });
    }
}

// Compares without stopping at the first difference.
static bool same(const QByteArray &a, const QByteArray &b)
{
    if (a.size() != b.size())
        return false;
    char difference = 0;
    for (qsizetype i = 0; i < a.size(); ++i)
        difference |= a[i] ^ b[i];
    return difference == 0;
}

static bool isLocal(const QString &host)
{
    return host == "127.0.0.1"_L1 || host == "localhost"_L1;
}

void McpServer::handle(QTcpSocket *socket, const QByteArray &head, const QByteArray &body)
{
    const QList<QByteArray> request = head.left(head.indexOf('\r')).split(' ');
    const QByteArray method = request.value(0), path = request.value(1).split('?').first();
    const QUrl host("http://"_L1 + QString::fromLatin1(header(head, "host")));
    const QByteArray origin = header(head, "origin");
    if (!isLocal(host.host()) || (host.port() != -1 && host.port() != port())
        || (!origin.isEmpty() && !isLocal(QUrl(QString::fromLatin1(origin)).host())))
        return respond(socket, "403 Forbidden", R"({"error":"forbidden"})");
    const QByteArray auth = header(head, "authorization");
    if (!auth.startsWith("Bearer ") || !same(auth.mid(7).trimmed(), m_token))
        return respond(socket, "401 Unauthorized", R"({"error":"missing or wrong bearer token"})", "WWW-Authenticate: Bearer\r\n");
    if (path != "/mcp")
        return respond(socket, "404 Not Found", R"({"error":"the endpoint is /mcp"})");
    if (method == "DELETE")
        return respond(socket, "200 OK", "{}");
    if (method != "POST")
        return respond(socket, "405 Method Not Allowed", R"({"error":"use POST"})", "Allow: POST\r\n");
    QJsonParseError error;
    const QJsonDocument doc = QJsonDocument::fromJson(body, &error);
    if (error.error != QJsonParseError::NoError)
        return respond(socket, "400 Bad Request", R"({"jsonrpc":"2.0","id":null,"error":{"code":-32700,"message":"parse error"}})");
    answer(socket, doc.isArray() ? doc.array() : QJsonArray{doc.object()}, doc.isArray(), {});
}

void McpServer::waitIdle(QTcpSocket *socket, qint64 deadline, const std::function<void(const QJsonObject &)> &done)
{
    QJsonObject state = m_handler(u"get_state"_s, {}).toObject();
    const bool busy = state.value("busy"_L1).toBool();
    if (!busy || QDateTime::currentMSecsSinceEpoch() >= deadline) {
        state.insert("timed_out"_L1, busy);
        done(state);
        return;
    }
    // The socket is the timer's context: if the client leaves, so does the wait.
    QTimer::singleShot(300, socket, [this, socket, deadline, done, self = QPointer(this)] {
        if (self)
            waitIdle(socket, deadline, done);
    });
}

void McpServer::answer(QTcpSocket *socket, QJsonArray messages, bool batch, QJsonArray replies)
{
    if (messages.isEmpty()) {
        if (replies.isEmpty())
            return respond(socket, "202 Accepted", {});
        const QJsonDocument out = batch ? QJsonDocument(replies) : QJsonDocument(replies.first().toObject());
        const bool first = !batch && replies.first()["result"_L1].toObject().contains("protocolVersion"_L1);
        return respond(socket, "200 OK", out.toJson(QJsonDocument::Compact),
                       first ? "Mcp-Session-Id: " + newToken().toLatin1() + "\r\n" : QByteArray());
    }
    const QJsonObject message = messages.takeAt(0).toObject();
    const QJsonValue id = message.value("id"_L1);
    const QString method = message.value("method"_L1).toString();
    const QJsonObject params = message.value("params"_L1).toObject();

    const auto next = [=, this](const QString &key, const QJsonObject &value) {
        QJsonArray all = replies;
        all.append(QJsonObject{{u"jsonrpc"_s, u"2.0"_s}, {u"id"_s, id}, {key, value}});
        answer(socket, messages, batch, all);
    };
    const auto result = [=](const QJsonObject &value) { next(u"result"_s, value); };
    const auto error = [=](int code, const QString &text) { next(u"error"_s, {{u"code"_s, code}, {u"message"_s, text}}); };
    const auto content = [=](const QJsonValue &value, bool isError) {
        const QString text = value.isString() ? value.toString()
            : QString::fromUtf8((value.isArray() ? QJsonDocument(value.toArray()) : QJsonDocument(value.toObject())).toJson());
        result({{u"content"_s, QJsonArray{QJsonObject{{u"type"_s, u"text"_s}, {u"text"_s, text}}}}, {u"isError"_s, isError}});
    };

    if (id.isUndefined()) { // a notification
        answer(socket, messages, batch, replies);
    } else if (method == "initialize"_L1) {
        result({{u"protocolVersion"_s, params.value("protocolVersion"_L1).toString(u"2025-03-26"_s)},
                {u"capabilities"_s, QJsonObject{{u"tools"_s, QJsonObject{{u"listChanged"_s, false}}}}},
                {u"serverInfo"_s, QJsonObject{{u"name"_s, u"reddit-pdf"_s}, {u"version"_s, QStringLiteral(APP_VERSION)}}},
                {u"instructions"_s,
                 u"Operates the Reddit → PDF app. Typical flow: get_state; load_posts (starts a job) then wait_idle; list_posts; "
                 "select_posts; download_selected then wait_idle. Or run_batch / get_pdf for a whole run or one link. Jobs run in the "
                 "background: call wait_idle, then get_state to see the result and any error."_s}});
    } else if (method == "ping"_L1) {
        result({});
    } else if (method == "tools/list"_L1) {
        result({{u"tools"_s, toolList()}});
    } else if (method == "tools/call"_L1) {
        const QString name = params.value("name"_L1).toString();
        const QJsonObject args = params.value("arguments"_L1).toObject();
        const QJsonArray tools = toolList();
        if (std::none_of(tools.begin(), tools.end(), [&](const QJsonValue &t) { return t["name"_L1].toString() == name; }))
            return error(-32602, "unknown tool: "_L1 + name);
        if (name == "wait_idle"_L1) {
            const double seconds = qBound(1.0, args.value("timeout_seconds"_L1).toDouble(60), 600.0);
            return waitIdle(socket, QDateTime::currentMSecsSinceEpoch() + qint64(seconds * 1000),
                            [content](const QJsonObject &state) { content(state, false); });
        }
        QJsonValue value;
        bool failed = false;
        try {
            value = m_handler(name, args);
        } catch (const QString &why) {
            value = why;
            failed = true;
        }
        content(value, failed);
    } else {
        error(-32601, "method not found: "_L1 + method);
    }
}

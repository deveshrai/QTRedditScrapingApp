// Blocking HTTP for the worker thread, on top of QNetworkAccessManager. Raising the
// CancelFlag stops a request that is under way.
#pragma once

#include <QByteArray>
#include <QHash>
#include <QNetworkAccessManager>
#include <QString>
#include <atomic>
#include <memory>

// Shared between the window (which raises it) and the worker (which checks it).
class CancelFlag
{
public:
    void cancel() const { m_flag->store(true); }
    bool isCancelled() const { return m_flag->load(); }
    void check() const; // throws ScrapeError when cancelled

private:
    std::shared_ptr<std::atomic_bool> m_flag = std::make_shared<std::atomic_bool>(false);
};

struct HttpResponse
{
    int status = 0; // 0 = no HTTP response (network error, timeout)
    QByteArray body;
    QString url; // after redirects
    QString error; // set when status is 0
    QHash<QByteArray, QByteArray> headers; // names in lower case
};

using HttpHeaders = QList<QPair<QByteArray, QByteArray>>;

class Http
{
public:
    Http(const QString &userAgent, const CancelFlag &cancel) : m_userAgent(userAgent.toUtf8()), m_cancel(cancel) { }

    // Sends cookies ("a=1; b=2") with every request to forUrl's host, and to no other.
    void setCookies(const QString &cookies, const QString &forUrl);

    HttpResponse get(const QString &url, const HttpHeaders &headers = {}, int timeoutMs = 60000, qint64 maxBytes = 0);
    HttpResponse post(const QString &url, const QByteArray &form, const HttpHeaders &headers, int timeoutMs = 60000);

private:
    HttpResponse send(const QString &url, const QByteArray *form, const HttpHeaders &headers, int timeoutMs, qint64 maxBytes);

    QByteArray m_userAgent;
    CancelFlag m_cancel;
    QByteArray m_cookies;
    QString m_cookieHost;
    QNetworkAccessManager m_net;
};

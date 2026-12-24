#include "http.h"
#include "model.h"

#include <QElapsedTimer>
#include <QEventLoop>
#include <QNetworkReply>
#include <QTimer>
#include <QUrl>

using namespace Qt::StringLiterals;

void CancelFlag::check() const
{
    if (isCancelled())
        throw ScrapeError{u"Cancelled."_s, true};
}

void Http::setCookies(const QString &cookies, const QString &forUrl)
{
    m_cookies = cookies.trimmed().toUtf8();
    m_cookieHost = QUrl(forUrl).host();
}

HttpResponse Http::get(const QString &url, const HttpHeaders &headers, int timeoutMs, qint64 maxBytes)
{
    return send(url, nullptr, headers, timeoutMs, maxBytes);
}

HttpResponse Http::post(const QString &url, const QByteArray &form, const HttpHeaders &headers, int timeoutMs)
{
    return send(url, &form, headers, timeoutMs, 0);
}

HttpResponse Http::send(const QString &address, const QByteArray *form, const HttpHeaders &headers, int timeoutMs, qint64 maxBytes)
{
    constexpr qint64 kLimit = 64 * 1024 * 1024;
    const qint64 limit = maxBytes > 0 ? maxBytes : kLimit;
    QElapsedTimer clock;
    clock.start();
    QUrl url(address);
    const QString firstHost = url.host();
    HttpResponse out;

    // Redirects are followed here rather than by Qt, so that the API token and the cookies
    // never reach another host.
    for (int hop = 0; hop < 10; ++hop) {
        out = {};
        out.url = url.toString(QUrl::FullyEncoded);
        QNetworkRequest request(url);
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, int(QNetworkRequest::ManualRedirectPolicy));
        request.setAttribute(QNetworkRequest::CookieLoadControlAttribute, int(QNetworkRequest::Manual));
        request.setAttribute(QNetworkRequest::CookieSaveControlAttribute, int(QNetworkRequest::Manual));
        request.setDecompressedSafetyCheckThreshold(kLimit);
        request.setRawHeader("User-Agent", m_userAgent);
        request.setRawHeader("Accept-Language", "en-US,en;q=0.9");
        if (url.host() == firstHost)
            for (const auto &[name, value] : headers)
                request.setRawHeader(name, value);
        if (!m_cookies.isEmpty() && url.host() == m_cookieHost)
            request.setRawHeader("Cookie", m_cookies);
        if (form)
            request.setRawHeader("Content-Type", "application/x-www-form-urlencoded");

        const std::unique_ptr<QNetworkReply> reply(form ? m_net.post(request, *form) : m_net.get(request));
        QString stopped;
        const auto stop = [&](const QString &why) {
            if (stopped.isEmpty() && !reply->isFinished()) {
                stopped = why;
                reply->abort();
            }
        };
        QEventLoop loop;
        QObject::connect(reply.get(), &QNetworkReply::finished, &loop, &QEventLoop::quit);
        QObject::connect(reply.get(), &QNetworkReply::downloadProgress, &loop, [&](qint64 got, qint64) {
            if (got > limit)
                stop(u"Response larger than %1 bytes"_s.arg(limit));
        });
        QTimer watch;
        QObject::connect(&watch, &QTimer::timeout, &loop, [&] {
            if (m_cancel.isCancelled())
                stop(u"cancelled"_s);
            else if (clock.elapsed() > timeoutMs)
                stop(u"timed out"_s);
        });
        watch.start(100);
        if (!reply->isFinished())
            loop.exec();

        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        // A transfer that broke off half way isn't an answer, even though it had a status.
        const bool broken = status < 400 && reply->error() != QNetworkReply::NoError;
        if (!stopped.isEmpty() || status == 0 || broken) {
            out.error = stopped.isEmpty() ? reply->errorString() : stopped;
            return out;
        }
        const QByteArray location = reply->rawHeader("Location");
        if (!form && status >= 300 && status < 400 && !location.isEmpty()) {
            const QUrl next = url.resolved(QUrl::fromEncoded(location));
            const bool allowed = next.scheme() == "https"_L1 || (next.scheme() == "http"_L1 && url.scheme() == "http"_L1);
            if (!allowed) {
                out.error = u"Redirected to an insecure address"_s;
                return out;
            }
            url = next;
            continue;
        }
        out.status = status;
        out.body = reply->readAll();
        const auto pairs = reply->rawHeaderPairs();
        for (const auto &[name, value] : pairs)
            out.headers.insert(name.toLower(), value);
        return out;
    }
    out.error = u"Too many redirects"_s;
    return out;
}

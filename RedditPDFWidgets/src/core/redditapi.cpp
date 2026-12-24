// The "api" mode: Reddit's official OAuth API with application-only access (no Reddit login).
// A "script" or "web" app needs a client ID and secret, an "installed app" only the client ID.
#include "scraper.h"

#include <QDateTime>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMutex>
#include <cmath>

using namespace Qt::StringLiterals;

static const QString kApiHost = u"https://oauth.reddit.com"_s;
static const QString kPublicHost = u"https://www.reddit.com"_s;
static const QString kApiHelp =
    u"The Reddit API needs your own (free) app credentials.\n"
    "1. Open https://www.reddit.com/prefs/apps and choose \"create another app\".\n"
    "2. Pick \"installed app\" (or \"script\"), any name, redirect URI http://localhost:8080.\n"
    "3. In Settings, enter the client ID (the string under the app name) and, for a \"script\" app, the secret."_s;

// Tokens last an hour or more; keep them across jobs instead of asking Reddit every time.
struct CachedToken
{
    QByteArray token;
    qint64 expires = 0; // ms since the epoch
};
static QMutex tokenMutex;
static QHash<QString, CachedToken> tokenCache;

static QString formatTime(double utcSeconds)
{
    return utcSeconds <= 0 ? QString() : QDateTime::fromSecsSinceEpoch(qint64(utcSeconds)).toString(u"yyyy-MM-dd HH:mm"_s);
}

static QString number(const QJsonValue &v)
{
    return QString::number(v.toInteger());
}

void RedditScraper::ensureToken()
{
    const QString id = m_options.clientId.trimmed(), secret = m_options.clientSecret.trimmed();
    if (id.isEmpty())
        throw ScrapeError{kApiHelp};
    const QString key = id + u':' + secret;
    {
        QMutexLocker lock(&tokenMutex);
        const CachedToken cached = tokenCache.value(key);
        if (cached.expires > QDateTime::currentMSecsSinceEpoch()) {
            m_token = cached.token;
            return;
        }
    }
    const QByteArray form = secret.isEmpty()
        ? encodeQuery({{u"grant_type"_s, u"https://oauth.reddit.com/grants/installed_client"_s},
                       {u"device_id"_s, u"DO_NOT_TRACK_THIS_DEVICE"_s}}).toLatin1()
        : "grant_type=client_credentials"_ba;
    m_log(u"Getting a Reddit API token…"_s);
    const HttpResponse r = m_http.post(kPublicHost + "/api/v1/access_token"_L1, form,
                                       {{"Authorization", "Basic " + key.toUtf8().toBase64()}});
    m_cancel.check();
    if (r.status == 0)
        throw ScrapeError{u"Couldn't reach Reddit to get an API token (%1)."_s.arg(r.error)};
    if (r.status == 401 || r.status == 403)
        throw ScrapeError{u"Reddit rejected the API client ID/secret (HTTP %1).\n"_s.arg(r.status) + kApiHelp};
    const QJsonObject o = QJsonDocument::fromJson(r.body).object();
    m_token = o.value("access_token"_L1).toString().toLatin1();
    if (m_token.isEmpty()) {
        const QString why = o.value("error"_L1).toString();
        throw ScrapeError{u"Reddit didn't give an API token (HTTP %1%2).\n"_s.arg(r.status).arg(why.isEmpty() ? QString() : ", "_L1 + why)
                          + kApiHelp};
    }
    const qint64 seconds = qMax<qint64>(60, o.value("expires_in"_L1).toInteger(3600) - 60);
    QMutexLocker lock(&tokenMutex);
    tokenCache.insert(key, {m_token, QDateTime::currentMSecsSinceEpoch() + seconds * 1000});
}

QByteArray RedditScraper::apiGet(const QString &path, QList<QPair<QString, QString>> params)
{
    params.append({u"raw_json"_s, u"1"_s});
    const QString url = kApiHost + path + u'?' + encodeQuery(params);
    for (int attempt = 0; attempt < 2; ++attempt) {
        ensureToken();
        const HttpResponse r = getWithRetry(url, {{"Authorization", "bearer " + m_token}});
        if (r.status == 401) { // the token ended early: get a new one
            QMutexLocker lock(&tokenMutex);
            tokenCache.remove(m_options.clientId.trimmed() + u':' + m_options.clientSecret.trimmed());
            continue;
        }
        if (r.status == 403)
            throw ScrapeError{u"HTTP 403 for %1 (private, quarantined or banned subreddit?)"_s.arg(QString(url))};
        if (r.status == 404)
            throw ScrapeError{u"HTTP 404 for %1 (no such post or subreddit?)"_s.arg(QString(url))};
        if (r.status != 200)
            throw ScrapeError{u"HTTP %1 for "_s.arg(r.status) + url};
        // Stay inside Reddit's rate limit (about 100 requests a minute).
        bool hasLeft = false, hasReset = false;
        const double left = r.headers.value("x-ratelimit-remaining").toDouble(&hasLeft);
        const double reset = r.headers.value("x-ratelimit-reset").toDouble(&hasReset);
        if (hasLeft && hasReset && left < 1) {
            m_log(u"  API rate limit reached. Waiting %1s…"_s.arg(std::ceil(reset)));
            sleep(reset + 1);
        }
        return r.body;
    }
    throw ScrapeError{u"Reddit keeps rejecting the API token for "_s + url};
}

QList<Post> RedditScraper::fetchPostsApi(const QString &sub, const QString &sort, const QString &time, int count,
                                         const Progress &progress, const QString &query)
{
    QList<Post> posts;
    QSet<QString> seen;
    QString after;
    const QString path = "/r/"_L1 + sub + u'/' + (query.isEmpty() ? sort : u"search"_s);
    while (posts.size() < count) {
        QList<QPair<QString, QString>> params{{u"limit"_s, QString::number(qBound(25, count, 100))}};
        if (!query.isEmpty()) {
            params += {{u"q"_s, query}, {u"restrict_sr"_s, u"on"_s}, {u"sort"_s, sort}, {u"type"_s, u"link"_s}};
            if (!time.isEmpty() && time != "all"_L1)
                params.append({u"t"_s, time});
        } else if (sortUsesTime(sort)) {
            params.append({u"t"_s, time});
        }
        if (!after.isEmpty())
            params.append({u"after"_s, after});
        m_log("Loading listing: "_L1 + kApiHost + path + u'?' + encodeQuery(params));

        QJsonParseError error;
        const QJsonObject data = QJsonDocument::fromJson(apiGet(path, params), &error).object().value("data"_L1).toObject();
        if (error.error != QJsonParseError::NoError)
            throw ScrapeError{u"Reddit sent something that isn't JSON (%1)."_s.arg(error.errorString())};
        const qsizetype before = posts.size();
        const QJsonArray children = data.value("children"_L1).toArray();
        for (const QJsonValue &child : children) {
            const QJsonObject d = child["data"_L1].toObject();
            const QString fullname = d.value("name"_L1).toString(), permalink = d.value("permalink"_L1).toString();
            if (child["kind"_L1] != "t3"_L1 || fullname.isEmpty() || permalink.isEmpty() || seen.contains(fullname))
                continue;
            seen.insert(fullname);
            Post p;
            p.rank = posts.size() + 1;
            p.fullname = fullname;
            p.title = d.value("title"_L1).toString();
            p.author = d.value("author"_L1).toString(u"[deleted]"_s);
            p.score = number(d.value("score"_L1));
            p.comments = d.value("num_comments"_L1).toInteger();
            p.url = kPublicHost + permalink;
            p.stickied = d.value("stickied"_L1).toBool();
            posts.append(p);
            if (posts.size() >= count)
                break;
        }
        if (posts.isEmpty()) {
            const QString what = query.isEmpty() ? "r/"_L1 + sub : "search \""_L1 + query + "\" in r/"_L1 + sub;
            throw ScrapeError{"No posts found for "_L1 + what + " ("_L1 + sort
                              + ") through the Reddit API.\nCheck the subreddit name; it may also be empty or private."_L1};
        }
        progress(posts.size(), count);
        after = data.value("after"_L1).toString();
        if (posts.size() == before || after.isEmpty())
            break;
        if (posts.size() < count)
            sleep(m_options.delay);
    }
    return posts;
}

static void walkComments(const QJsonArray &children, int depth, PostPage *page)
{
    for (const QJsonValue &child : children) {
        const QJsonObject d = child["data"_L1].toObject();
        const QString kind = child["kind"_L1].toString();
        Comment c;
        c.depth = depth;
        if (kind == "more"_L1) {
            const int n = d.value("count"_L1).toInt();
            c.note = true;
            c.bodyHtml = n > 0 ? u"%1 more %2 not loaded"_s.arg(n).arg(n == 1 ? u"reply"_s : u"replies"_s)
                               : u"Thread continues on Reddit"_s;
            page->comments.append(c);
        } else if (kind == "t1"_L1) {
            c.author = d.value("author"_L1).toString(u"[deleted]"_s);
            c.score = d.value("score_hidden"_L1).toBool() ? u"[score hidden]"_s : number(d.value("score"_L1));
            c.created = formatTime(d.value("created_utc"_L1).toDouble());
            c.bodyHtml = safeHtml(d.value("body_html"_L1).toString(), kPublicHost, page);
            page->comments.append(c);
            // `replies` is "" when there are none.
            walkComments(d.value("replies"_L1)["data"_L1]["children"_L1].toArray(), depth + 1, page);
        }
    }
}

bool parseApiPost(const QByteArray &json, const Post &post, PostPage *pg)
{
    const QJsonArray root = QJsonDocument::fromJson(json).array();
    const QJsonObject d = root.at(0)["data"_L1]["children"_L1][0]["data"_L1].toObject();
    if (d.isEmpty())
        return false;
    pg->title = d.value("title"_L1).toString(post.title);
    pg->author = d.value("author"_L1).toString(post.author.isEmpty() ? u"[deleted]"_s : post.author);
    pg->score = number(d.value("score"_L1));
    pg->numComments = d.value("num_comments"_L1).toInteger(post.comments);
    pg->subreddit = d.value("subreddit"_L1).toString();
    pg->created = formatTime(d.value("created_utc"_L1).toDouble());
    const QString permalink = d.value("permalink"_L1).toString();
    pg->pageUrl = permalink.isEmpty() ? post.url : kPublicHost + permalink;

    QString url = d.value("url_overridden_by_dest"_L1).toString();
    if (url.isEmpty())
        url = d.value("url"_L1).toString();
    if (!d.value("is_self"_L1).toBool() && !url.isEmpty())
        pg->linkUrl = url.startsWith(u'/') ? kPublicHost + url : url;

    // Images: gallery > direct image > preview picture. A crosspost's are in the original post.
    const QJsonObject original = d.value("crosspost_parent_list"_L1)[0].toObject();
    const QJsonObject source = original.isEmpty() ? d : original;
    QStringList media;
    if (source.value("is_gallery"_L1).toBool()) {
        const QJsonObject meta = source.value("media_metadata"_L1).toObject();
        const QJsonArray items = source.value("gallery_data"_L1)["items"_L1].toArray();
        for (const QJsonValue &item : items) {
            const QJsonValue picture = meta.value(item["media_id"_L1].toString())["s"_L1];
            const QString u = picture["u"_L1].toString(picture["gif"_L1].toString());
            if (!u.isEmpty())
                media << u;
        }
    } else {
        const QString preview = source.value("preview"_L1)["images"_L1][0]["source"_L1]["url"_L1].toString();
        const QString path = pg->linkUrl.section(u'?', 0, 0).toLower();
        bool direct = false;
        for (const auto ext : {".jpg"_L1, ".jpeg"_L1, ".png"_L1, ".gif"_L1, ".webp"_L1})
            direct = direct || path.endsWith(ext);
        if (direct)
            media << pg->linkUrl;
        else if (!preview.isEmpty())
            media << preview;
    }
    for (const QString &u : std::as_const(media))
        pg->mediaHtml += pg->imageRef(u) + "<br>"_L1;

    QString body = d.value("selftext_html"_L1).toString();
    if (body.isEmpty())
        body = original.value("selftext_html"_L1).toString();
    pg->bodyHtml = safeHtml(body, kPublicHost, pg);
    walkComments(root.at(1)["data"_L1]["children"_L1].toArray(), 0, pg);
    return true;
}

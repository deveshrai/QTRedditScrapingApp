#include "model.h"

#include <QDate>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>

using namespace Qt::StringLiterals;

const QStringList &siteList()
{
    static const QStringList l{kApiSite, u"http://localhost:8080"_s, u"https://old.reddit.com"_s, u"https://safereddit.com"_s};
    return l;
}

const QStringList &browseSorts()
{
    static const QStringList l{u"hot"_s, u"new"_s, u"top"_s, u"rising"_s, u"controversial"_s};
    return l;
}

const QStringList &searchSorts()
{
    static const QStringList l{u"relevance"_s, u"hot"_s, u"top"_s, u"new"_s, u"comments"_s};
    return l;
}

const QStringList &timeFilters()
{
    static const QStringList l{u"hour"_s, u"day"_s, u"week"_s, u"month"_s, u"year"_s, u"all"_s};
    return l;
}

int PostPage::imageIndex(const QString &url)
{
    const int i = imageUrls.indexOf(url);
    if (i >= 0)
        return i;
    imageUrls.append(url);
    return imageUrls.size() - 1;
}

QString PostPage::imageRef(const QString &url)
{
    return u"<img src=\"img:%1\">"_s.arg(imageIndex(url));
}

QString takeChars(const QString &text, int count)
{
    int i = 0;
    while (i < text.size() && count-- > 0)
        i += text.at(i).isHighSurrogate() && i + 1 < text.size() ? 2 : 1;
    return text.left(i);
}

QString cleanSubreddit(const QString &input)
{
    static const QRegularExpression site(u"^(https?://)?(old\\.|www\\.|m\\.)?reddit\\.com/"_s);
    static const QRegularExpression prefix(u"^/?r/"_s);
    static const QRegularExpression valid(u"^[A-Za-z0-9_+]{1,60}$"_s);
    QString t = input.trimmed();
    t.remove(site);
    t.remove(prefix);
    while (t.startsWith(u'/') || t.startsWith(u' '))
        t.remove(0, 1);
    const QString name = t.section(u'/', 0, 0).trimmed();
    if (!valid.match(name).hasMatch())
        throw ScrapeError{name.isEmpty() ? u"Enter a subreddit first."_s
                                         : u"'%1' doesn't look like a valid subreddit name."_s.arg(name)};
    return name;
}

static QString trimDots(QString s)
{
    while (s.endsWith(u' ') || s.endsWith(u'.'))
        s.chop(1);
    return s;
}

QString safeFileName(const QString &input, int maxLength)
{
    static const QRegularExpression bad(u"[\\\\/:*?\"<>|\\x00-\\x1f]"_s);
    static const QRegularExpression spaces(u"\\s+"_s);
    QString text = input;
    text.remove(bad);
    text.replace(spaces, u" "_s);
    text = trimDots(text);
    while (text.startsWith(u' ') || text.startsWith(u'.'))
        text.remove(0, 1);
    text = trimDots(takeChars(text, maxLength));
    // File names are limited to 255 bytes; leave room for " [id].pdf".
    while (text.toUtf8().size() > 200) {
        text.chop(text.size() > 1 && text.back().isLowSurrogate() ? 2 : 1);
        text = trimDots(text);
    }
    return text.isEmpty() ? u"untitled"_s : text;
}

QString siteMode(const QString &base)
{
    if (base.compare(kApiSite, Qt::CaseInsensitive) == 0 || base.compare("api"_L1, Qt::CaseInsensitive) == 0)
        return u"api"_s;
    return base.contains("old.reddit.com"_L1) ? u"old"_s : u"redlib"_s;
}

QString normalizeSite(const QString &site)
{
    QString s = site.trimmed();
    if (s.isEmpty() || siteMode(s) == "api"_L1)
        return kApiSite;
    if (!s.startsWith("http://"_L1) && !s.startsWith("https://"_L1))
        s.prepend("https://"_L1);
    while (s.endsWith(u'/'))
        s.chop(1);
    return s;
}

QString encodeQuery(const QList<QPair<QString, QString>> &items)
{
    // Form encoding: everything but unreserved characters, with spaces as "+".
    const auto encode = [](const QString &s) {
        return QString::fromLatin1(s.toUtf8().toPercentEncoding(" *", "~")).replace(u' ', u'+');
    };
    QStringList out;
    for (const auto &[k, v] : items)
        out << encode(k) + u'=' + encode(v);
    return out.join(u'&');
}

bool sortUsesTime(const QString &sort)
{
    return sort == "top"_L1 || sort == "controversial"_L1;
}

QString listingUrl(const QString &base, const QString &mode, const QString &sub, const QString &sort,
                   const QString &time, int limit, const QString &after, const QString &query)
{
    if (!query.isEmpty()) {
        QList<QPair<QString, QString>> q{{u"q"_s, query}, {u"restrict_sr"_s, u"on"_s}, {u"sort"_s, sort}};
        if (!time.isEmpty() && time != "all"_L1)
            q.append({u"t"_s, time});
        if (mode == "old"_L1)
            q.append({u"limit"_s, QString::number(limit)});
        if (!after.isEmpty())
            q.append({u"after"_s, after});
        return base + "/r/"_L1 + sub + "/search?"_L1 + encodeQuery(q);
    }
    QStringList params;
    if (mode == "old"_L1)
        params << u"limit=%1"_s.arg(limit);
    if (sortUsesTime(sort))
        params << "t="_L1 + time;
    if (!after.isEmpty())
        params << "after="_L1 + after;
    QString url = base + "/r/"_L1 + sub + u'/' + sort;
    if (mode == "old"_L1)
        url += u'/';
    return params.isEmpty() ? url : url + u'?' + params.join(u'&');
}

QString runTag(const QString &sort, const QString &time, const QString &query)
{
    if (query.isEmpty())
        return sortUsesTime(sort) ? sort + u'-' + time : sort;
    static const QRegularExpression notWord(u"[^\\p{L}\\p{N}_]+"_s);
    QString slug = query.trimmed().replace(notWord, u"-"_s);
    while (slug.startsWith(u'-'))
        slug.remove(0, 1);
    while (slug.endsWith(u'-'))
        slug.chop(1);
    slug = takeChars(slug, 40);
    QString tag = u"search-%1_%2"_s.arg(slug.isEmpty() ? u"query"_s : slug, sort);
    if (!time.isEmpty() && time != "all"_L1)
        tag += u'-' + time;
    return tag;
}

QString datedFolder(const QString &base)
{
    return base + u'_' + QDate::currentDate().toString(u"yyyy-MM-dd"_s);
}

QString pdfFileName(int rank, const QString &title, const QString &id)
{
    const QString prefix = rank > 0 ? u"%1 - "_s.arg(rank, 3, 10, '0'_L1) : QString();
    return prefix + safeFileName(title, 90) + " ["_L1 + id + "].pdf"_L1;
}

QString postIdFromLink(const QString &text)
{
    static const QRegularExpression forms[] = {
        QRegularExpression(u"/comments/([a-z0-9]+)"_s, QRegularExpression::CaseInsensitiveOption),
        QRegularExpression(u"^(?:https?://)?(?:www\\.)?redd\\.it/([a-z0-9]+)"_s, QRegularExpression::CaseInsensitiveOption),
        QRegularExpression(u"^(?:t3_)?([a-z0-9]{4,12})$"_s, QRegularExpression::CaseInsensitiveOption),
    };
    const QString s = text.trimmed();
    for (const QRegularExpression &re : forms) {
        const auto m = re.match(s);
        if (m.hasMatch())
            return m.captured(1).toLower();
    }
    return {};
}

QString firstUrl(const QString &text)
{
    static const QRegularExpression url(u"https?://\\S+"_s);
    const auto m = url.match(text);
    if (!m.hasMatch())
        return text.trimmed();
    QString s = m.captured();
    while (!s.isEmpty() && u")]>.,"_s.contains(s.back()))
        s.chop(1);
    return s;
}

bool isShareLink(const QString &url)
{
    static const QRegularExpression re(u"^https?://(www\\.|old\\.|m\\.)?reddit\\.com/r/[^/]+/s/[A-Za-z0-9]+"_s,
                                       QRegularExpression::CaseInsensitiveOption);
    return re.match(url).hasMatch();
}

bool BatchRequest::usesTime() const
{
    return !query.isEmpty() || sortUsesTime(sort);
}

QString BatchRequest::key() const
{
    return QStringList{sub.toLower(), sort, usesTime() ? time : QString(), query.toLower(), QString::number(from),
                       QString::number(to)}.join(u'|');
}

QString BatchRequest::label() const
{
    const QString count = from == 1 ? QString::number(to) : u"posts %1–%2 ·"_s.arg(from).arg(to);
    const QString order = usesTime() ? sort + " ("_L1 + time + u')' : sort;
    return count + u' ' + order + " from r/"_L1 + sub
        + (query.isEmpty() ? QString() : u" · search \"%1\""_s.arg(QString(query)));
}

QJsonObject BatchRequest::toJson() const
{
    return {{u"sub"_s, sub}, {u"sort"_s, sort}, {u"time"_s, time}, {u"query"_s, query}, {u"from"_s, from}, {u"to"_s, to}};
}

QByteArray starredToJson(const QList<BatchRequest> &list)
{
    QJsonArray a;
    for (const BatchRequest &r : list)
        a.append(r.toJson());
    return QJsonDocument(QJsonObject{{u"app"_s, u"reddit-pdf"_s}, {u"version"_s, 1}, {u"starred"_s, a}}).toJson();
}

// One request, cleaned; false if it makes no sense.
static bool readRequest(const QJsonValue &v, BatchRequest *r)
{
    const QJsonObject o = v.toObject();
    const QJsonValue time = o.value("time"_L1), query = o.value("query"_L1);
    if (!o.value("sub"_L1).isString() || !o.value("sort"_L1).isString() || (!time.isUndefined() && !time.isString())
        || (!query.isUndefined() && !query.isString()))
        return false;
    try {
        r->sub = cleanSubreddit(o.value("sub"_L1).toString());
    } catch (const ScrapeError &) {
        return false;
    }
    r->sort = o.value("sort"_L1).toString();
    r->time = timeFilters().contains(time.toString()) ? time.toString() : u"week"_s;
    r->query = query.toString().trimmed();
    r->from = o.value("from"_L1).toInt(0);
    r->to = o.value("to"_L1).toInt(0);
    return r->from >= 1 && r->to >= r->from && r->to <= 1000
        && (browseSorts().contains(r->sort) || searchSorts().contains(r->sort));
}

QList<BatchRequest> starredFromJson(const QByteArray &text, int *skipped, QString *error)
{
    *skipped = 0;
    error->clear();
    QJsonParseError parse;
    const QJsonDocument doc = QJsonDocument::fromJson(text.startsWith("\xEF\xBB\xBF") ? text.mid(3) : text, &parse);
    if (parse.error != QJsonParseError::NoError) {
        *error = u"Not a JSON file: "_s + parse.errorString();
        return {};
    }
    const QJsonValue list = doc.isArray() ? QJsonValue(doc.array()) : doc.object().value("starred"_L1);
    if (!list.isArray()) {
        *error = list.isUndefined() ? u"No \"starred\" list in this file."_s : u"\"starred\" is not a list."_s;
        return {};
    }
    QList<BatchRequest> out;
    for (const QJsonValue &v : list.toArray()) {
        BatchRequest r;
        if (readRequest(v, &r))
            out.append(r);
        else
            ++*skipped;
    }
    return out;
}

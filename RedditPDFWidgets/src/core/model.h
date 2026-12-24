// Constants, data types and pure helpers: subreddit names, links, file names, saved requests.
#pragma once

#include <QImage>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

inline const QString kApiSite = QStringLiteral("reddit-api");

const QStringList &siteList();
const QStringList &browseSorts();
const QStringList &searchSorts();
const QStringList &timeFilters();

// What can go wrong while scraping: something to tell the person, or that they pressed Cancel.
struct ScrapeError
{
    QString message;
    bool cancelled = false;
};

struct Post
{
    int rank = 0; // 1-based position in the listing; 0 = a single post from a link
    QString fullname; // e.g. t3_abc123
    QString title;
    QString author;
    QString score;
    qint64 comments = 0;
    QString url; // comments page on the chosen site
    bool stickied = false;

    QString id() const { return fullname.contains(u'_') ? fullname.section(u'_', 1) : fullname; }
};

struct Comment
{
    int depth = 0;
    QString author;
    QString score;
    QString created;
    QString bodyHtml; // safe HTML (see safeHtml)
    bool note = false; // an "N more replies" placeholder rather than a comment
};

// Everything the PDF needs about one post.
struct PostPage
{
    QString title;
    QString subreddit;
    QString author;
    QString score;
    QString created;
    qint64 numComments = 0;
    QString pageUrl; // shown in the footer
    QString linkUrl; // external link of a link post
    QString mediaHtml; // post images, as <img src="img:N"> placeholders
    QString bodyHtml; // self text
    QList<Comment> comments;
    QStringList imageUrls; // what img:N refers to
    QList<QImage> images; // downloaded imageUrls (null = not loaded)

    // Adds url to imageUrls (once) and returns its index.
    int imageIndex(const QString &url);
    QString imageRef(const QString &url);
};

struct ScraperOptions
{
    QString base = kApiSite;
    double delay = 1.5; // pause between page loads (seconds)
    double readyTimeout = 45; // keep retrying a page this long for its content (seconds)
    QString clientId;
    QString clientSecret;
    QString cookies; // extra "a=1; b=2" for HTML sites
};

struct SaveOptions
{
    QString paper = QStringLiteral("Letter"); // Letter or A4
    bool headerFooter = true;
    bool manyComments = false; // up to 500 comments (old.reddit and API)
    bool images = true;
};

// One batch request, as remembered in History and Starred.
struct BatchRequest
{
    QString sub;
    QString sort;
    QString time = QStringLiteral("week");
    QString query;
    int from = 1;
    int to = 25;

    bool usesTime() const;
    QString key() const; // two requests that would download the same posts have the same key
    QString label() const; // "100 new from r/Android"
    QJsonObject toJson() const;
};

QString cleanSubreddit(const QString &input); // throws ScrapeError
QString safeFileName(const QString &input, int maxLength);
QString siteMode(const QString &base); // "api", "old" or "redlib"
QString normalizeSite(const QString &site);
QString encodeQuery(const QList<QPair<QString, QString>> &items);
bool sortUsesTime(const QString &sort);
QString listingUrl(const QString &base, const QString &mode, const QString &sub, const QString &sort,
                   const QString &time, int limit, const QString &after, const QString &query);
QString runTag(const QString &sort, const QString &time, const QString &query);
QString datedFolder(const QString &base);
QString pdfFileName(int rank, const QString &title, const QString &id);
QString postIdFromLink(const QString &text); // empty for links that need resolving first
QString firstUrl(const QString &text);
bool isShareLink(const QString &url);
QString takeChars(const QString &text, int count); // never cuts an emoji in half

QByteArray starredToJson(const QList<BatchRequest> &list);
// Reads a starred file; see docs/STARRED_FORMAT.md. Sets *error when it isn't one.
QList<BatchRequest> starredFromJson(const QByteArray &text, int *skipped, QString *error);

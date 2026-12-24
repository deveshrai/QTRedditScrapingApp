// Reads Reddit and saves posts as PDFs. Runs on a worker thread, one request at a time.
//
// Three ways to read Reddit:
//   "api"    - Reddit's official OAuth API (redditapi.cpp)
//   "redlib" - a Redlib-style frontend, e.g. a self-hosted Redlib
//   "old"    - old.reddit.com (needs a logged-in session cookie)
#pragma once

#include "html.h"
#include "http.h"
#include "model.h"

#include <QSet>
#include <functional>

struct SavedFile
{
    QString name;
    QString folder;
    QString path;
};

struct RawListing
{
    QList<Post> posts; // url holds the permalink as the page gives it
    QString next;
};

// The HTML sites' pages, separate from the network so they can be tested.
RawListing parseListing(const HtmlNode *doc, const QString &mode, const QString &pageUrl);
bool parseRedlibPost(const HtmlNode *doc, PostPage *page, const QString &base);
bool parseOldPost(const HtmlNode *doc, PostPage *page, const QString &base);
// The API's answer for one post.
bool parseApiPost(const QByteArray &json, const Post &post, PostPage *page);

class RedditScraper
{
public:
    using Log = std::function<void(const QString &)>;
    using Progress = std::function<void(int done, int total)>;

    RedditScraper(const ScraperOptions &options, Log log, const CancelFlag &cancel);

    // All of these throw ScrapeError.
    QList<Post> fetchPosts(const QString &sub, const QString &sort, const QString &time, int count,
                           const Progress &progress, const QString &query);
    // A pasted or shared link (reddit.com, old.reddit, redd.it, Redlib, /s/ share link, post ID).
    Post resolveLink(const QString &link);
    PostPage loadPost(const Post &post, bool manyComments);
    // Writes the post's PDF into folder of outRoot; an empty folder means r_<sub>_posts_<date>.
    SavedFile savePdf(const Post &post, const QString &folder, const QString &outRoot, const SaveOptions &options);

    void sleep(double seconds) const; // ends early when cancelled
    double delay() const { return m_options.delay; }
    const CancelFlag &cancelFlag() const { return m_cancel; }

private:
    struct Loaded
    {
        HttpResponse response;
        std::unique_ptr<HtmlNode> doc;
        QString title;
    };

    HttpResponse getWithRetry(const QString &url, const HttpHeaders &headers = {});
    Loaded loadHtml(const QString &url, const QString &ready);
    void checkBlocked(const Loaded &page) const;
    [[noreturn]] void explainEmpty(const Loaded &page, const QString &what) const;
    QList<Post> fetchPostsHtml(const QString &sub, const QString &sort, const QString &time, int count,
                               const Progress &progress, const QString &query);
    void downloadImages(PostPage *page);

    // redditapi.cpp
    void ensureToken();
    QByteArray apiGet(const QString &path, QList<QPair<QString, QString>> params);
    QList<Post> fetchPostsApi(const QString &sub, const QString &sort, const QString &time, int count,
                              const Progress &progress, const QString &query);

    ScraperOptions m_options;
    QString m_mode;
    CancelFlag m_cancel;
    Log m_log;
    Http m_http;
    QByteArray m_token;
};

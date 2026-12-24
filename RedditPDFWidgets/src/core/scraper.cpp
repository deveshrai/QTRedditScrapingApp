#include "scraper.h"
#include "pdfrenderer.h"

#include <QBuffer>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QRegularExpression>
#include <QSysInfo>
#include <QThread>
#include <QUrl>

#ifdef Q_OS_APPLE
#include <ImageIO/ImageIO.h>
#endif

using namespace Qt::StringLiterals;

// Reddit's API rules ask for a unique, descriptive User-Agent; the HTML sites want a browser's.
static QString userAgent(const QString &mode)
{
    if (mode == "api"_L1)
        return QSysInfo::productType() + ":qtquick-reddit-pdf:"_L1 + QLatin1StringView(APP_VERSION);
    return u"Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7) AppleWebKit/537.36 (KHTML, like Gecko) "
           "Chrome/124.0.0.0 Safari/537.36"_s;
}

RedditScraper::RedditScraper(const ScraperOptions &options, Log log, const CancelFlag &cancel)
    : m_options(options), m_mode(siteMode(normalizeSite(options.base))), m_cancel(cancel), m_log(std::move(log)),
      m_http(userAgent(m_mode), cancel)
{
    m_options.base = normalizeSite(options.base);
    if (m_mode == "api"_L1)
        return;
    // Skips the "are you over 18?" page (old.reddit); light theme and NSFW allowed (Redlib).
    QString cookies = m_mode == "old"_L1 ? u"over18=1"_s : u"theme=light; show_nsfw=on"_s;
    if (!options.cookies.trimmed().isEmpty())
        cookies += "; "_L1 + options.cookies.trimmed();
    m_http.setCookies(cookies, m_options.base);
}

void RedditScraper::sleep(double seconds) const
{
    QElapsedTimer clock;
    clock.start();
    for (;;) {
        m_cancel.check();
        const qint64 left = qint64(seconds * 1000) - clock.elapsed();
        if (left <= 0)
            return;
        QThread::msleep(qMin<qint64>(left, 100));
    }
}

HttpResponse RedditScraper::getWithRetry(const QString &url, const HttpHeaders &headers)
{
    QString last;
    for (int attempt = 0; attempt < 4; ++attempt) {
        m_cancel.check();
        HttpResponse r = m_http.get(url, headers);
        m_cancel.check();
        if (r.status == 429) {
            const int wait = 10 * (attempt + 1);
            m_log(u"  Rate-limited (429). Waiting %1s…"_s.arg(wait));
            sleep(wait);
            last = u"HTTP 429"_s;
        } else if (r.status == 0 || r.status >= 500) {
            last = r.status == 0 ? r.error : u"HTTP %1"_s.arg(r.status);
            if (attempt < 3)
                sleep(2.0 + attempt * 2.0);
        } else {
            return r;
        }
    }
    throw ScrapeError{"Failed to load "_L1 + url + " ("_L1 + last + u')'};
}

RedditScraper::Loaded RedditScraper::loadHtml(const QString &url, const QString &ready)
{
    // There is no JavaScript here to wait for, so re-fetch for a while if the content is missing.
    QElapsedTimer clock;
    clock.start();
    bool announced = false;
    for (;;) {
        Loaded page;
        page.response = getWithRetry(url);
        page.doc = parseHtml(QString::fromUtf8(page.response.body));
        if (const HtmlNode *t = page.doc->first(u"title"_s))
            page.title = t->cleanText();
        checkBlocked(page);
        if (page.response.status >= 400)
            throw ScrapeError{u"HTTP %1 for "_s.arg(page.response.status) + url};
        const double left = m_options.readyTimeout - clock.elapsed() / 1000.0;
        if (page.doc->first(ready) || left <= 0)
            return page;
        if (!announced)
            m_log(u"  The page has no content yet; retrying for up to %1s…"_s.arg(m_options.readyTimeout));
        announced = true;
        sleep(qMin(5.0, left));
    }
}

void RedditScraper::checkBlocked(const Loaded &page) const
{
    const QUrl url(page.response.url);
    if (m_mode == "old"_L1 && (url.path().startsWith("/login"_L1) || page.title.contains("Welcome to Reddit"_L1)))
        throw ScrapeError{url.host() + " sent the request to its login page.\nReddit now wants a logged-in session there. Copy the Cookie "
                                       "header from a logged-in browser into the Cookie field in Settings, or use the Reddit API (site \""_L1
                          + kApiSite + "\")."_L1};
    static const QRegularExpression wall(
        u"verifying your browser|not a bot|just a moment|attention required|ddos-guard|oh noes|please wait for verification|checking your browser"_s,
        QRegularExpression::CaseInsensitiveOption);
    const QByteArray &html = page.response.body;
    if (html.contains("anubis_challenge") || html.contains("/.within.website/") || html.contains("challenge-platform")
        || wall.match(page.title).hasMatch())
        throw ScrapeError{url.host() + " answered with a JavaScript bot check (\""_L1 + page.title + "\", HTTP "_L1
                          + QString::number(page.response.status)
                          + ").\nThis app has no browser engine, so it can't pass that check.\nUse the Reddit API (site \""_L1 + kApiSite
                          + "\"), a self-hosted Redlib, or a mirror without a bot check."_L1};
}

void RedditScraper::explainEmpty(const Loaded &page, const QString &what) const
{
    const HtmlNode *body = page.doc->first(u"body"_s);
    const QString text = takeChars(body ? body->cleanText() : page.doc->cleanText(), 200);
    m_log("  Page URL:   "_L1 + page.response.url);
    m_log("  Page title: "_L1 + page.title);
    m_log("  Page text:  "_L1 + text);
    throw ScrapeError{"No posts found for "_L1 + what + ".\nThe site returned: \""_L1 + page.title + "\" at "_L1 + page.response.url
                      + u'\n' + text};
}

QList<Post> RedditScraper::fetchPosts(const QString &subIn, const QString &sort, const QString &time, int count,
                                      const Progress &progress, const QString &query)
{
    const QString sub = cleanSubreddit(subIn);
    return m_mode == "api"_L1 ? fetchPostsApi(sub, sort, time, count, progress, query)
                              : fetchPostsHtml(sub, sort, time, count, progress, query);
}

QList<Post> RedditScraper::fetchPostsHtml(const QString &sub, const QString &sort, const QString &time, int count,
                                          const Progress &progress, const QString &query)
{
    QList<Post> posts;
    QSet<QString> seen;
    QString url = listingUrl(m_options.base, m_mode, sub, sort, time, qBound(25, count, 100), {}, query);
    const QString ready = m_mode == "old"_L1 ? u"#siteTable"_s : u"div.post, #error, #posts"_s;
    while (!url.isEmpty() && posts.size() < count) {
        m_log("Loading listing: "_L1 + url);
        const Loaded page = loadHtml(url, ready);
        const RawListing listing = parseListing(page.doc.get(), m_mode, page.response.url);
        const qsizetype before = posts.size();
        for (Post p : listing.posts) {
            if (posts.size() >= count)
                break;
            if (p.url.isEmpty() || seen.contains(p.fullname))
                continue;
            seen.insert(p.fullname);
            p.rank = posts.size() + 1;
            if (p.score.isEmpty())
                p.score = u"?"_s;
            if (!p.url.startsWith("http"_L1))
                p.url.prepend(m_options.base);
            posts.append(p);
        }
        if (posts.isEmpty())
            explainEmpty(page, (query.isEmpty() ? QString() : "search \""_L1 + query + "\" in "_L1) + "r/"_L1 + sub + " ("_L1 + sort + u')');
        if (posts.size() == before)
            break;
        progress(posts.size(), count);
        url = listing.next;
        if (!url.isEmpty() && posts.size() < count)
            sleep(m_options.delay);
    }
    return posts;
}

Post RedditScraper::resolveLink(const QString &link)
{
    const QString url = firstUrl(link);
    QString id = postIdFromLink(url);
    if (id.isEmpty() && isShareLink(url)) {
        // Share links (reddit.com/r/<sub>/s/<code>) redirect to the post's full address.
        m_log("Resolving share link: "_L1 + url);
        const HttpResponse r = Http(userAgent(u"old"_s), m_cancel).get(url, {}, 30000);
        m_cancel.check();
        id = postIdFromLink(r.url);
        if (id.isEmpty()) {
            m_log(u"  Reddit answered HTTP %1."_s.arg(r.status));
            throw ScrapeError{u"Reddit didn't redirect the share link to a post.\nOpen it in a browser and paste the full link "
                              "(the one with /comments/ in it) instead."_s};
        }
        m_log(u"  → "_s + r.url);
    }
    if (id.isEmpty())
        throw ScrapeError{u'\'' + takeChars(link.trimmed(), 120)
                          + "' doesn't look like a link to a Reddit post.\nPaste a link such as "
                            u"https://www.reddit.com/r/<sub>/comments/<id>/…, a redd.it link, or a share link."_s};
    Post p;
    p.fullname = "t3_"_L1 + id;
    p.url = (m_mode == "api"_L1 ? u"https://www.reddit.com"_s : m_options.base) + "/comments/"_L1 + id;
    return p;
}

PostPage RedditScraper::loadPost(const Post &post, bool manyComments)
{
    PostPage page;
    if (m_mode == "api"_L1) {
        const QByteArray json = apiGet("/comments/"_L1 + post.id(), {{u"limit"_s, manyComments ? u"500"_s : u"200"_s}, {u"sort"_s, u"confidence"_s}});
        if (!parseApiPost(json, post, &page))
            throw ScrapeError{"Reddit returned no post for "_L1 + post.url};
        return page;
    }
    const bool old = m_mode == "old"_L1;
    QString url = post.url;
    if (manyComments && old)
        url += url.contains(u'?') ? u"&limit=500"_s : u"?limit=500"_s;
    const Loaded loaded = loadHtml(url, old ? u".commentarea"_s : u"div.post, #error"_s);
    page.title = post.title;
    page.author = post.author;
    page.score = post.score;
    page.numComments = post.comments;
    page.pageUrl = loaded.response.url;
    if (!(old ? parseOldPost : parseRedlibPost)(loaded.doc.get(), &page, page.pageUrl))
        throw ScrapeError{"Couldn't find the post on "_L1 + page.pageUrl};
    return page;
}

#ifdef Q_OS_APPLE
// Qt needs an extra plugin for WebP, HEIC and AVIF; Apple's systems read them all.
static QImage decodeWithImageIO(const QByteArray &bytes)
{
    QImage out;
    const CFDataRef data = bytes.toRawCFData();
    if (const CGImageSourceRef source = CGImageSourceCreateWithData(data, nullptr)) {
        if (const CGImageRef image = CGImageSourceCreateImageAtIndex(source, 0, nullptr)) {
            out = QImage(int(CGImageGetWidth(image)), int(CGImageGetHeight(image)), QImage::Format_ARGB32_Premultiplied);
            out.fill(Qt::transparent);
            const CGColorSpaceRef rgb = CGColorSpaceCreateDeviceRGB();
            const CGContextRef context = CGBitmapContextCreate(out.bits(), out.width(), out.height(), 8, out.bytesPerLine(), rgb,
                                                               uint32_t(kCGImageAlphaPremultipliedFirst) | uint32_t(kCGBitmapByteOrder32Little));
            if (context) {
                CGContextDrawImage(context, CGRectMake(0, 0, out.width(), out.height()), image);
                CGContextRelease(context);
            }
            CGColorSpaceRelease(rgb);
            CGImageRelease(image);
        }
        CFRelease(source);
    }
    CFRelease(data);
    return out;
}
#endif

// Decodes a picture, shrinking big ones so the PDF stays small and memory low.
static QImage decodeImage(QByteArray bytes)
{
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer);
    reader.setAutoTransform(true);
    QImage image = reader.read();
#ifdef Q_OS_APPLE
    if (image.isNull())
        image = decodeWithImageIO(bytes);
#endif
    return image.width() > 1400 ? image.scaledToWidth(1400, Qt::SmoothTransformation) : image;
}

void RedditScraper::downloadImages(PostPage *page)
{
    constexpr int maxImages = 40;
    constexpr qint64 maxBytes = 15 * 1024 * 1024;
    int failed = 0;
    for (const QString &url : std::as_const(page->imageUrls)) {
        QImage image;
        if (page->images.size() < maxImages) {
            const HttpResponse r = m_http.get(url, {}, 30000, maxBytes);
            m_cancel.check();
            if (r.status == 200)
                image = decodeImage(r.body);
        }
        failed += image.isNull();
        page->images.append(image);
    }
    if (failed)
        m_log(u"  %1 of %2 image(s) couldn't be embedded; linked instead."_s.arg(failed).arg(page->imageUrls.size()));
}

SavedFile RedditScraper::savePdf(const Post &post, const QString &folder, const QString &outRoot, const SaveOptions &o)
{
    PostPage page = loadPost(post, o.manyComments);
    if (o.images)
        downloadImages(&page);
    m_cancel.check();
    const QString sub = folder.isEmpty()
        ? datedFolder(page.subreddit.isEmpty() ? u"posts"_s : "r_"_L1 + page.subreddit + "_posts"_L1) : folder;
    const QDir dir(outRoot + u'/' + sub);
    if (!dir.mkpath(u"."_s))
        throw ScrapeError{"Can't create the folder "_L1 + QDir::toNativeSeparators(dir.path())};
    QString name = pdfFileName(post.rank, page.title.isEmpty() ? post.title : page.title, post.id());

    QFile file(dir.filePath(name));
    if (!file.open(QIODevice::WriteOnly) && file.exists()) {
        // A copy that is open elsewhere (Windows) or belongs to an earlier installation
        // (Android) can't be replaced; keep it and write next to it.
        name = name.chopped(4) + " (2).pdf"_L1;
        file.setFileName(dir.filePath(name));
        (void)file.open(QIODevice::WriteOnly);
    }
    if (!file.isOpen())
        throw ScrapeError{u"Can't write %1: %2"_s.arg(QDir::toNativeSeparators(file.fileName()), file.errorString())};
    const bool drawn = PdfRenderer(page).write(&file, o.paper, o.headerFooter);
    file.close();
    if (!drawn || file.error() != QFileDevice::NoError) {
        const QString why = file.errorString();
        file.remove();
        throw ScrapeError{u"Can't write %1: %2"_s.arg(QDir::toNativeSeparators(file.fileName()), why)};
    }
    return {name, QDir::toNativeSeparators(dir.path()), QFileInfo(file).absoluteFilePath()};
}

// Redlib and old.reddit pages -------------------------------------------------------------------

static qint64 firstNumber(const QString &text)
{
    static const QRegularExpression re(u"[\\d,]+"_s);
    return re.match(text).captured().remove(u',').toLongLong();
}

static QString commentsId(const QString &href)
{
    static const QRegularExpression re(u"/comments/([a-z0-9]+)"_s, QRegularExpression::CaseInsensitiveOption);
    return re.match(href).captured(1);
}

static QString resolved(const QString &base, const QString &href)
{
    return QUrl(base).resolved(QUrl(href.trimmed())).toString(QUrl::FullyEncoded);
}

static QString textOf(const HtmlNode *n)
{
    return n ? n->cleanText() : QString();
}

// Exact numbers and dates are in the title attribute, the text is a short form.
static QString titleOrText(const HtmlNode *n)
{
    return n ? n->attr(u"title", n->cleanText()).trimmed() : QString();
}

static QString withoutPrefix(QString s, QLatin1StringView prefix)
{
    if (s.startsWith(prefix))
        s.remove(0, prefix.size());
    return s;
}

RawListing parseListing(const HtmlNode *doc, const QString &mode, const QString &pageUrl)
{
    RawListing out;
    if (mode == "old"_L1) {
        const auto things = doc->select(u"#siteTable div.thing[data-fullname^=t3_]"_s);
        for (const HtmlNode *el : things) {
            const HtmlNode *title = el->first(u"a.title"_s);
            if (!title || el->hasClass(u"promoted"_s) || el->attr(u"data-promoted") == "true"_L1)
                continue;
            Post p;
            p.fullname = el->attr(u"data-fullname");
            p.title = title->cleanText();
            p.author = el->attr(u"data-author", u"[deleted]"_s);
            p.score = textOf(el->first(u".score.unvoted, .score.likes, .score.dislikes"_s));
            if (p.score.isEmpty())
                p.score = el->attr(u"data-score");
            p.url = el->attr(u"data-permalink");
            p.comments = el->attr(u"data-comments-count").toLongLong();
            p.stickied = el->hasClass(u"stickied"_s);
            out.posts << p;
        }
        // Search results use different markup than normal listings.
        const auto results = doc->select(u"div.search-result-link"_s);
        for (const HtmlNode *el : results) {
            const HtmlNode *a = el->first(u"a.search-title"_s);
            const QString href = a ? a->attr(u"href") : QString(), id = commentsId(href);
            if (id.isEmpty())
                continue;
            Post p;
            p.fullname = "t3_"_L1 + id;
            p.title = a->cleanText();
            const HtmlNode *author = el->first(u".search-author .author, .search-author a"_s);
            p.author = author ? author->cleanText() : u"[deleted]"_s;
            p.score = textOf(el->first(u".search-score"_s));
            p.url = QUrl(resolved(pageUrl, href)).path();
            p.comments = firstNumber(textOf(el->first(u".search-comments"_s)));
            out.posts << p;
        }
        if (const HtmlNode *a = doc->first(u"span.next-button a"_s))
            out.next = resolved(pageUrl, a->attr(u"href"));
        return out;
    }
    const auto items = doc->select(u"div.post"_s);
    for (const HtmlNode *el : items) {
        if (el->hasClass(u"highlighted"_s))
            continue;
        // The first link in the title can be the flair, so prefer the one to the comments page.
        const HtmlNode *comments = el->first(u"a.post_comments"_s), *title = nullptr;
        const auto links = el->select(u".post_title a, h2 a"_s);
        for (const HtmlNode *a : links)
            if (!title && !commentsId(a->attr(u"href")).isEmpty())
                title = a;
        if (!title && !links.isEmpty())
            title = links.first();
        QString permalink = comments ? comments->attr(u"href") : QString();
        if (commentsId(permalink).isEmpty())
            permalink = title ? title->attr(u"href") : QString();
        if (commentsId(permalink).isEmpty())
            continue;
        Post p;
        p.fullname = "t3_"_L1 + commentsId(permalink);
        p.title = textOf(title);
        const HtmlNode *author = el->first(u".post_author"_s);
        p.author = author ? withoutPrefix(author->cleanText(), "u/"_L1) : u"[deleted]"_s;
        p.score = titleOrText(el->first(u".post_score"_s));
        p.url = permalink;
        p.comments = firstNumber(titleOrText(comments));
        p.stickied = el->hasClass(u"stickied"_s) || el->first(u".stickied"_s);
        out.posts << p;
    }
    const auto links = doc->select(u"a[href*=\"after=\"]"_s);
    for (const HtmlNode *a : links) {
        if (a->cleanText().contains("next"_L1, Qt::CaseInsensitive)) {
            out.next = resolved(pageUrl, a->attr(u"href"));
            break;
        }
    }
    return out;
}

static Comment noteComment(int depth, const QString &text)
{
    Comment c;
    c.depth = depth;
    c.note = true;
    c.bodyHtml = escapeHtml(text);
    return c;
}

static void addRedlibComment(const HtmlNode *n, int depth, PostPage *page, const QString &base)
{
    const QString stop = u"blockquote.replies"_s;
    Comment c;
    c.depth = depth;
    c.author = withoutPrefix(textOf(n->firstOutside(u".comment_author"_s, stop)), "u/"_L1);
    if (c.author.isEmpty())
        c.author = u"[deleted]"_s;
    c.score = titleOrText(n->firstOutside(u".comment_score"_s, stop));
    c.created = titleOrText(n->firstOutside(u".created"_s, stop));
    c.bodyHtml = safeHtml(n->firstOutside(u".comment_body"_s, stop), base, page);
    page->comments << c;
    const HtmlNode *replies = n->first(stop); // its own block is the first one
    if (!replies)
        return;
    for (const auto &child : replies->children) {
        if (child->hasClass(u"comment"_s))
            addRedlibComment(child.get(), depth + 1, page, base);
        else if (child->matches(u"a.deeper_replies"_s) || child->first(u"a.deeper_replies"_s))
            page->comments << noteComment(depth + 1, u"More replies on the site"_s);
    }
}

bool parseRedlibPost(const HtmlNode *doc, PostPage *pg, const QString &base)
{
    const HtmlNode *p = doc->first(u"div.post.highlighted"_s);
    if (!p)
        p = doc->first(u"div.post"_s);
    if (!p)
        return false;
    // A single post from a link has no listing data yet.
    if (pg->title.isEmpty()) {
        if (const HtmlNode *h = p->first(u".post_title"_s)) {
            QStringList parts;
            const std::function<void(const HtmlNode *)> collect = [&](const HtmlNode *n) {
                if (n->hasClass(u"post_flair"_s) || n->tag == "small"_L1)
                    return;
                if (!n->isElement())
                    parts << n->text;
                for (const auto &c : n->children)
                    collect(c.get());
            };
            collect(h);
            pg->title = parts.join(u' ').simplified();
        }
    }
    if (pg->author.isEmpty())
        pg->author = withoutPrefix(textOf(p->first(u".post_author"_s)), "u/"_L1);
    if (pg->score.isEmpty())
        pg->score = titleOrText(p->first(u".post_score"_s));
    if (pg->numComments == 0) {
        const HtmlNode *count = doc->first(u"#comment_count"_s);
        pg->numComments = firstNumber(count ? count->cleanText() : titleOrText(p->first(u".post_comments"_s)));
    }
    pg->subreddit = withoutPrefix(textOf(p->first(u".post_subreddit"_s)), "r/"_L1);
    pg->created = titleOrText(p->first(u".post_header .created"_s));
    if (const HtmlNode *u = doc->first(u"#post_url"_s))
        pg->linkUrl = resolved(base, u->attr(u"href"));

    QSet<QString> seen;
    const auto media = p->select(u".post_media_content img, .post_media_content image, .gallery img, .post_media_content video"_s);
    for (const HtmlNode *m : media) {
        QString src = m->tag == "video"_L1 ? m->attr(u"poster") : m->attr(u"src", m->attr(u"href"));
        if (src.isEmpty())
            continue;
        src = resolved(base, src);
        if (seen.contains(src))
            continue;
        seen.insert(src);
        pg->mediaHtml += pg->imageRef(src) + "<br>"_L1;
    }
    if (pg->linkUrl.isEmpty()) {
        const auto videos = p->select(u".post_media_content video source, .post_media_content video"_s);
        for (const HtmlNode *v : videos)
            if (pg->linkUrl.isEmpty() && !v->attr(u"src").isEmpty())
                pg->linkUrl = resolved(base, v->attr(u"src"));
    }
    pg->bodyHtml = safeHtml(p->first(u".post_body"_s), base, pg);
    const auto threads = doc->select(u"div.thread > div.comment"_s);
    for (const HtmlNode *c : threads)
        addRedlibComment(c, 0, pg, base);
    return true;
}

static const HtmlNode *childWithClass(const HtmlNode *n, const QString &cls)
{
    if (n)
        for (const auto &c : n->children)
            if (c->hasClass(cls))
                return c.get();
    return nullptr;
}

static void addOldComment(const HtmlNode *n, int depth, PostPage *page, const QString &base)
{
    if (n->hasClass(u"morechildren"_s)) {
        const QString t = n->cleanText();
        page->comments << noteComment(depth, t.isEmpty() ? u"More comments on the site"_s : t);
        return;
    }
    if (!n->hasClass(u"comment"_s))
        return;
    Comment c;
    c.depth = depth;
    c.author = n->attr(u"data-author", u"[deleted]"_s);
    if (const HtmlNode *entry = childWithClass(n, u"entry"_s)) {
        if (const HtmlNode *score = entry->first(u".tagline .score.unvoted"_s))
            c.score = titleOrText(score);
        else if (entry->first(u".tagline .score-hidden"_s))
            c.score = u"[score hidden]"_s;
        c.created = titleOrText(entry->first(u".tagline time"_s));
        c.bodyHtml = safeHtml(entry->first(u".usertext-body .md"_s), base, page);
    }
    page->comments << c;
    if (const HtmlNode *list = childWithClass(childWithClass(n, u"child"_s), u"sitetable"_s))
        for (const auto &child : list->children)
            if (child->hasClass(u"thing"_s))
                addOldComment(child.get(), depth + 1, page, base);
}

bool parseOldPost(const HtmlNode *doc, PostPage *pg, const QString &base)
{
    const HtmlNode *t = doc->first(u"#siteTable div.thing.link"_s);
    if (!t)
        return false;
    if (pg->title.isEmpty())
        pg->title = textOf(t->first(u"a.title"_s));
    if (pg->author.isEmpty())
        pg->author = t->attr(u"data-author", u"[deleted]"_s);
    if (pg->score.isEmpty())
        pg->score = t->attr(u"data-score");
    if (pg->numComments == 0)
        pg->numComments = t->attr(u"data-comments-count").toLongLong();
    pg->subreddit = t->attr(u"data-subreddit");
    pg->created = titleOrText(t->first(u"p.tagline time"_s));
    const QString url = t->attr(u"data-url");
    if (!url.isEmpty() && !url.contains("/comments/"_L1)) {
        pg->linkUrl = resolved(base, url);
        static const QRegularExpression image(u"\\.(jpe?g|png|gif|webp)(\\?|$)|//i\\.redd\\.it/"_s, QRegularExpression::CaseInsensitiveOption);
        if (image.match(pg->linkUrl).hasMatch())
            pg->mediaHtml = pg->imageRef(pg->linkUrl);
    }
    pg->bodyHtml = safeHtml(t->first(u".expando .usertext-body .md"_s), base, pg);
    if (const HtmlNode *area = doc->first(u".commentarea > .sitetable"_s))
        for (const auto &c : area->children)
            if (c->hasClass(u"thing"_s))
                addOldComment(c.get(), 0, pg, base);
    return true;
}

#include "tst_core.h"
#include "html.h"
#include "pdfrenderer.h"
#include "scraper.h"
#include "zipwriter.h"

#include <QBuffer>
#include <QDir>
#include <QTemporaryDir>
#include <QTest>
#include <QtEndian>

using namespace Qt::StringLiterals;

static QByteArray render(const PostPage &pg, const QString &paper)
{
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    PdfRenderer(pg).write(&buffer, paper, true);
    return bytes;
}

static PostPage sample()
{
    PostPage pg;
    pg.title = u"A post with a very long title that goes on and on"_s;
    pg.subreddit = u"rust"_s;
    pg.author = u"op"_s;
    pg.score = u"42"_s;
    pg.numComments = 3;
    pg.created = u"2026-01-02 03:04"_s;
    pg.pageUrl = u"https://www.reddit.com/r/rust/comments/abc/x/"_s;
    pg.linkUrl = u"https://example.com/article"_s;
    pg.bodyHtml = u"<p>Hello <b>world</b> and <a href=\"https://example.com/x\">a link</a>.</p><ul><li>one</li><li>two</li></ul>"
                  "<pre>fn main() {\n    println!(\"hi\");\n}</pre><blockquote><p>quoted</p></blockquote>"
                  "<table><tr><th>Name</th><th>Size</th></tr><tr><td>a</td><td>1</td></tr></table>"
                  "<p>Some <i>italic</i>, <b><i>bold italic</i></b>, <del>struck</del>, <code>inline_code()</code>, emoji 😀🎉👍🏽 and accents: café, Ωmega, привет. "
                  "Also 日本語, 한국어, 中文, हिन्दी, বাংলা, தமிழ், ไทย, ქართული, Հայերեն, עברית, አማርኛ and العربية.</p>"
                  "<p>Symbols: → ⇒ ∑ ∞ ≠ √ ♥ ♪ ★ ☆ ✓ ✗ ⌘ ⏎ ½ ™ € ₹ ₿ ( ͡° ͜ʖ ͡°) ¯\\_(ツ)_/¯ ಠ_ಠ 𝓯𝓪𝓷𝓬𝔂 𝕋𝕖𝕩𝕥</p>"
                  "<p>Emoji: 🇫🇷🇯🇵 👨‍👩‍👧‍👦 🏳️‍🌈 ❤️ ☀️ 1️⃣ 🤷🏻‍♀️ 🫠 ✅ ⭐ </p><p>العربية 😀 من اليمين إلى اليسار</p>"_s;
    QImage picture(400, 160, QImage::Format_RGB32);
    for (int y = 0; y < picture.height(); ++y)
        for (int x = 0; x < picture.width(); ++x)
            picture.setPixel(x, y, qRgb(x * 255 / 400, y * 255 / 160, 180));
    pg.imageUrls = QStringList{u"https://i.redd.it/a.png"_s, u"https://i.redd.it/missing.png"_s};
    pg.images = {picture, QImage()};
    pg.mediaHtml = u"<img src=\"img:0\"><br><img src=\"img:1\">"_s;
    for (int d = 0; d < 12; ++d) {
        Comment c;
        c.depth = d % 4;
        c.author = d == 0 ? u"op"_s : u"user%1"_s.arg(d);
        c.score = QString::number(d);
        c.created = u"2026-01-02 04:00"_s;
        c.bodyHtml = u"<p>A comment with enough words to wrap around the line, again and again and again and again, until it does.</p>"_s.repeated(8);
        pg.comments << c;
    }
    Comment more;
    more.depth = 1;
    more.note = true;
    more.bodyHtml = u"3 more replies not loaded"_s;
    pg.comments << more;
    return pg;
}

void TestCore::initTestCase() { PdfRenderer::loadFonts(); }

void TestCore::subredditNames()
{
    QCOMPARE(cleanSubreddit(u"  r/AskFrance/ "_s), u"AskFrance"_s);
    QCOMPARE(cleanSubreddit(u"https://www.reddit.com/r/Android/top"_s), u"Android"_s);
    QVERIFY_THROWS_EXCEPTION(ScrapeError, cleanSubreddit(u"not a sub!"_s));
    QVERIFY_THROWS_EXCEPTION(ScrapeError, cleanSubreddit(QString()));
}

void TestCore::fileNames()
{
    QCOMPARE(safeFileName(u"a/b: c?*"_s, 90), u"ab c"_s);
    QCOMPARE(safeFileName(u"..."_s, 90), u"untitled"_s);
    QCOMPARE(pdfFileName(7, u"Hello"_s, u"abc"_s), u"007 - Hello [abc].pdf"_s);
    QCOMPARE(pdfFileName(0, u"Hello"_s, u"abc"_s), u"Hello [abc].pdf"_s);
    QVERIFY(safeFileName(u"😀"_s.repeated(90), 90).toUtf8().size() <= 200);
    QCOMPARE(takeChars(u"a😀b"_s, 2), u"a😀"_s);
}

void TestCore::links()
{
    QCOMPARE(postIdFromLink(u"https://www.reddit.com/r/x/comments/1AbC2d/title/"_s), u"1abc2d"_s);
    QCOMPARE(postIdFromLink(u"https://redd.it/abc123"_s), u"abc123"_s);
    QCOMPARE(postIdFromLink(u"t3_abc123"_s), u"abc123"_s);
    QCOMPARE(postIdFromLink(u"https://www.reddit.com/r/x/s/AbCdEf"_s), QString());
    QVERIFY(isShareLink(u"https://www.reddit.com/r/x/s/AbCdEf"_s));
    QCOMPARE(firstUrl(u"Title\nhttps://redd.it/abc123)."_s), u"https://redd.it/abc123"_s);
}

void TestCore::sitesAndUrls()
{
    QCOMPARE(normalizeSite(u"old.reddit.com/"_s), u"https://old.reddit.com"_s);
    QCOMPARE(normalizeSite(QString()), kApiSite);
    QCOMPARE(siteMode(u"https://old.reddit.com"_s), u"old"_s);
    QCOMPARE(siteMode(u"https://safereddit.com"_s), u"redlib"_s);
    const QString x = u"https://x.org"_s, sub = u"rust"_s;
    QCOMPARE(listingUrl(x, u"redlib"_s, sub, u"top"_s, u"week"_s, 100, {}, {}), u"https://x.org/r/rust/top?t=week"_s);
    QCOMPARE(listingUrl(x, u"old"_s, sub, u"hot"_s, u"week"_s, 50, u"t3_a"_s, {}), u"https://x.org/r/rust/hot/?limit=50&after=t3_a"_s);
    QCOMPARE(listingUrl(x, u"redlib"_s, sub, u"new"_s, u"all"_s, 25, {}, u"pixel 9"_s),
             u"https://x.org/r/rust/search?q=pixel+9&restrict_sr=on&sort=new"_s);
    QCOMPARE(encodeQuery({{u"q"_s, u"a+b&c=é~"_s}}), u"q=a%2Bb%26c%3D%C3%A9%7E"_s);
}

void TestCore::tagsAndRequests()
{
    QCOMPARE(runTag(u"top"_s, u"month"_s, {}), u"top-month"_s);
    QCOMPARE(runTag(u"hot"_s, u"week"_s, {}), u"hot"_s);
    QCOMPARE(runTag(u"top"_s, u"year"_s, u"visiteur !"_s), u"search-visiteur_top-year"_s);
    const BatchRequest a{u"Android"_s, u"new"_s, u"week"_s, {}, 1, 100}, b{u"AskFrance"_s, u"top"_s, u"week"_s, {}, 26, 50};
    QCOMPARE(a.label(), u"100 new from r/Android"_s);
    QCOMPARE(b.label(), u"posts 26–50 · top (week) from r/AskFrance"_s);
    QVERIFY(a.key() != b.key());
}

void TestCore::starredFiles()
{
    int skipped = 0;
    QString error;
    const BatchRequest r{u"AskFrance"_s, u"top"_s, u"week"_s, {}, 1, 50};
    const auto same = starredFromJson(starredToJson({r}), &skipped, &error);
    QCOMPARE(same.size(), 1);
    QCOMPARE(same[0].key(), r.key());
    const auto mixed = starredFromJson(
        R"([{"sub":"r/rust","sort":"new","from":1,"to":25},{"sub":"","sort":"new","from":1,"to":5},{"sub":"x","sort":"bogus","from":1,"to":5},{"sub":"x","sort":"new","from":9,"to":2},{"nope":1}])",
        &skipped, &error);
    QCOMPARE(mixed.size(), 1);
    QCOMPARE(skipped, 4);
    QCOMPARE(mixed[0].sub, u"rust"_s);
    starredFromJson("[1,", &skipped, &error);
    QVERIFY(!error.isEmpty());
    starredFromJson("{}", &skipped, &error);
    QVERIFY(!error.isEmpty());
}

void TestCore::htmlParsing()
{
    const auto doc = parseHtml(u"<!DOCTYPE html><ul><li>one<li>two &amp; &eacute;&#39;&#x1F600;</ul><p>a<p class='x y'>b<br>c</p><script>if (a<b) \"</p>\"</script>5 < 6"_s);
    QCOMPARE(doc->select(u"ul > li"_s).size(), 2);
    QCOMPARE(doc->select(u"li"_s)[1]->cleanText(), u"two & é'😀"_s);
    QCOMPARE(doc->select(u"p"_s).size(), 2);
    QCOMPARE(doc->first(u"p.x.y"_s)->cleanText(), u"b c"_s);
    QVERIFY(doc->allText().endsWith(u"5 < 6"_s));
    QCOMPARE(parseHtml(u"<table><tr><td>a<td>b<tr><td>c</table>"_s)->select(u"tr"_s).size(), 2);
}

void TestCore::safeHtmlSubset()
{
    PostPage page;
    // moc can't read raw strings inside a macro's arguments.
    const QString in = QString::fromUtf8(R"(<p>Hi <b>there</b><script>alert(1)</script> <a href="/r/x" onclick="x">link</a><img src="https://i.redd.it/a.png"></p>)");
    const QString out = QString::fromUtf8(R"(<p>Hi <b>there</b> <a href="https://www.reddit.com/r/x">link</a><img src="img:0"></p>)");
    QCOMPARE(safeHtml(in, u"https://www.reddit.com"_s, &page), out);
    QCOMPARE(page.imageUrls, QStringList{u"https://i.redd.it/a.png"_s});
    QCOMPARE(safeHtml(u"<a href=\"javascript:alert(1)\">x</a>"_s, u"https://www.reddit.com"_s, &page), u"<a>x</a>"_s);
    // Pictures in comments are links to preview.redd.it.
    const QString url = u"https://preview.redd.it/b.jpeg?width=480&s=1"_s;
    QCOMPARE(safeHtml(u"<a href=\"%1\">%1</a>"_s.arg(url.toHtmlEscaped()), u"https://www.reddit.com"_s, &page), u"<img src=\"img:1\">"_s);
    QCOMPARE(safeHtml(u"<a href=\"%1\">caption</a>"_s.arg(url.toHtmlEscaped()), u"https://www.reddit.com"_s, &page), u"<img src=\"img:1\">caption"_s);
    QCOMPARE(page.imageUrls.last(), url);
}

void TestCore::redlibListing()
{
    const auto doc = parseHtml(QString::fromUtf8(R"(<div class="post" id="1"><h2 class="post_title"><a href="/r/rust/?f=flair">Flair</a> <a href="/r/rust/comments/abc123/hello/">Hello</a></h2>
        <a class="post_author">u/ferris</a><div class="post_score" title="1,234">1.2k</div>
        <a class="post_comments" title="56 comments" href="/r/rust/comments/abc123/hello/">56</a></div>
        <a href="/r/rust/hot?after=t3_abc123">Next</a>)"));
    const RawListing l = parseListing(doc.get(), u"redlib"_s, u"https://safereddit.com/r/rust/hot"_s);
    QCOMPARE(l.posts.size(), 1);
    QCOMPARE(l.posts[0].fullname, u"t3_abc123"_s);
    QCOMPARE(l.posts[0].title, u"Hello"_s);
    QCOMPARE(l.posts[0].author, u"ferris"_s);
    QCOMPARE(l.posts[0].score, u"1,234"_s);
    QCOMPARE(l.posts[0].comments, 56);
    QCOMPARE(l.next, u"https://safereddit.com/r/rust/hot?after=t3_abc123"_s);
}

void TestCore::redlibPost()
{
    const auto doc = parseHtml(QString::fromUtf8(R"(<div class="post highlighted"><h1 class="post_title">Title <small class="post_flair">Flair</small></h1>
        <a class="post_author">u/op</a><div class="post_body"><div class="md"><p>text</p></div></div></div>
        <div class="thread"><div class="comment"><a class="comment_author">u/a</a><p class="comment_score" title="5">5</p><div class="comment_body"><p>top</p></div>
        <blockquote class="replies"><div class="comment"><a class="comment_author">u/b</a><div class="comment_body"><p>reply</p></div></div>
        <a class="deeper_replies">more</a></blockquote></div></div>)"));
    PostPage pg;
    QVERIFY(parseRedlibPost(doc.get(), &pg, u"https://redlib.example/r/x/comments/1/"_s));
    QCOMPARE(pg.title, u"Title"_s);
    QCOMPARE(pg.comments.size(), 3);
    QCOMPARE(pg.comments[0].author, u"a"_s);
    QCOMPARE(pg.comments[1].depth, 1);
    QCOMPARE(pg.comments[1].score, QString());
    QVERIFY(pg.comments[2].note);
}

void TestCore::oldRedditPost()
{
    const auto doc = parseHtml(QString::fromUtf8(R"(<div id="siteTable"><div class="thing link" data-author="op" data-score="10" data-subreddit="rust" data-comments-count="2">
          <a class="title">T</a></div></div>
        <div class="commentarea"><div class="sitetable">
          <div class="thing comment" data-author="a"><div class="entry"><div class="tagline"><span class="score unvoted" title="5">5 points</span></div>
            <div class="usertext-body"><div class="md"><p>top</p></div></div></div>
            <div class="child"><div class="sitetable"><div class="thing comment" data-author="b"><div class="entry">
              <div class="usertext-body"><div class="md"><p>reply</p></div></div></div></div></div></div></div>
        </div></div>)"));
    PostPage pg;
    QVERIFY(parseOldPost(doc.get(), &pg, u"https://old.reddit.com/comments/x"_s));
    QCOMPARE(pg.title, u"T"_s);
    QCOMPARE(pg.comments.size(), 2);
    QCOMPARE(pg.comments[0].score, u"5"_s);
    QCOMPARE(pg.comments[1].depth, 1);
    QCOMPARE(pg.comments[1].author, u"b"_s);
    QVERIFY(pg.comments[1].bodyHtml.contains(u"reply"_s));
}

void TestCore::apiPost()
{
    const QByteArray json = R"([{"data":{"children":[{"kind":"t3","data":{"title":"Pics","author":"op","score":7,"num_comments":2,"subreddit":"x",
        "permalink":"/r/x/comments/1/","is_self":false,"is_gallery":true,"url":"https://www.reddit.com/gallery/1",
        "media_metadata":{"m1":{"s":{"u":"https://preview.redd.it/1.jpg"}},"m2":{"s":{"gif":"https://i.redd.it/2.gif"}}},
        "gallery_data":{"items":[{"media_id":"m2"},{"media_id":"m1"}]}}}]}},
        {"data":{"children":[{"kind":"t1","data":{"author":"a","score":3,"body_html":"<p>hi</p>","replies":{"data":{"children":[{"kind":"more","data":{"count":1}}]}}}},
        {"kind":"t1","data":{"author":"b","score_hidden":true,"body_html":"<p>yo</p>","replies":""}}]}}])";
    PostPage pg;
    QVERIFY(parseApiPost(json, {}, &pg));
    QCOMPARE(pg.imageUrls, (QStringList{u"https://i.redd.it/2.gif"_s, u"https://preview.redd.it/1.jpg"_s}));
    QCOMPARE(pg.comments.size(), 3);
    QCOMPARE(pg.comments[1].bodyHtml, u"1 more reply not loaded"_s);
    QCOMPARE(pg.comments[1].depth, 1);
    QCOMPARE(pg.comments[2].score, u"[score hidden]"_s);
    QVERIFY(!parseApiPost("[]", {}, &pg));
}

void TestCore::pdfs()
{
    PostPage pg = sample();
    const QString text = PdfRenderer(pg).plainText();
    QVERIFY(text.contains(u"a link (https://example.com/x)"_s));
    QVERIFY(text.contains(u"•  one"_s));
    QVERIFY(text.contains(u"accents: café, Ωmega, привет."_s));
    QVERIFY(text.contains(u"😀"_s));
    QVERIFY(text.contains(u"[image: https://i.redd.it/missing.png]"_s));
    const QByteArray letter = render(pg, u"Letter"_s), a4 = render(pg, u"A4"_s);
    QVERIFY(letter.startsWith("%PDF-"));
    QVERIFY(letter.contains("612"));
    QVERIFY(a4.contains("595"));
    // PDF_SAMPLE_DIR=… keeps the file, for looking at.
    if (const QString dir = qEnvironmentVariable("PDF_SAMPLE_DIR"); !dir.isEmpty()) {
        QFile f(dir + "/sample.pdf"_L1);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(letter);
    }
}

void TestCore::zips()
{
    QTemporaryDir dir;
    QStringList files;
    for (const QString &name : {u"é 1.pdf"_s, u"empty.pdf"_s}) {
        QFile f(dir.filePath(name));
        QVERIFY(f.open(QIODevice::WriteOnly));
        if (files.isEmpty())
            f.write(QByteArray(10000, 'x'));
        files << f.fileName();
    }
    const QString path = dir.filePath(u"out.zip"_s);
    QCOMPARE(writeZip(path, u"folder"_s, files), QString());
    QFile zip(path);
    QVERIFY(zip.open(QIODevice::ReadOnly));
    const QByteArray data = zip.readAll();
    QVERIFY(data.startsWith("PK\x03\x04") && data.size() < 1000);
    // Unpack the first entry again.
    const int nameLength = qFromLittleEndian<quint16>(data.constData() + 26);
    const int packed = qFromLittleEndian<quint32>(data.constData() + 18);
    QCOMPARE(QString::fromUtf8(data.mid(30, nameLength)), u"folder/é 1.pdf"_s);
    QVERIFY(packed > 0 && packed < 200);
    if (const QString keep = qEnvironmentVariable("PDF_SAMPLE_DIR"); !keep.isEmpty())
        QFile::copy(path, keep + "/sample.zip"_L1);
}

QTEST_MAIN(TestCore)

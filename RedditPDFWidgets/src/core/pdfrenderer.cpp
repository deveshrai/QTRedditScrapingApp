#include "pdfrenderer.h"
#include "html.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFontDatabase>
#include <QFontMetricsF>
#include <QLocale>
#include <QPainter>
#include <QPdfWriter>
#include <QRegularExpression>
#include <QSet>
#include <QTextBoundaryFinder>
#include <QTextLayout>
#include <algorithm>
#include <cmath>
#include <memory>
#include <optional>

using namespace Qt::StringLiterals;

namespace {

// Sizes are in points (1/72 in); the PDF is drawn in dots of 1/1200 in.
constexpr int kDpi = 1200;
constexpr double kDot = kDpi / 72.0;
constexpr double kMargin = 0.4 * 72;
constexpr double kIndent = 10;
constexpr int kMaxIndentLevels = 10;
constexpr double kBarWidth = 1.2;
constexpr double kBarGap = 6;
constexpr double kLineHeight = 1.32;

constexpr QRgb kText = 0xff1a1a1b, kGrey = 0xff666666, kNote = 0xff888888, kLink = 0xff0b57d0;
constexpr QRgb kQuote = 0xff4a4a4a, kCodeBg = 0xfff3f3f3, kRule = 0xffd0d0d0;
constexpr QRgb kThreads[] = {0xffcc3300, 0xff0079d3, 0xff46a508, 0xffff8b60, 0xff7193ff, 0xffcc8b00, 0xff9a5ac9};

// How a stretch of text looks.
struct Style
{
    bool bold = false, italic = false, mono = false, emoji = false, strike = false, code = false;
    QRgb color = 0; // 0 = the block's
    double scale = 1;
    QString href;
};

struct Run
{
    QString text;
    Style style;
};

// What a block of text is set in.
struct Face
{
    double size;
    bool bold, italic, mono;
    QRgb color;
};

constexpr Face kBody{9.75, false, false, false, kText};
constexpr Face kH1{15, true, false, false, kText};
constexpr Face kH2{12.75, true, false, false, kText};
constexpr Face kH3{11.25, true, false, false, kText};
constexpr Face kH4{9.75, true, false, false, kText};
constexpr Face kMeta{8.25, false, false, false, kGrey};
constexpr Face kLinkFace{9, false, false, false, kLink};
constexpr Face kNoteFace{8.25, false, true, false, kNote};
constexpr Face kMono{8.25, false, false, true, kText};

struct Bar // the coloured line beside a comment
{
    double x;
    QRgb color;
};

struct Block
{
    enum Kind { Text, Image, Rule } kind = Text;
    QList<Run> runs;
    Face face = kBody;
    bool codeBox = false;
    QImage image;
    double indent = 0;
    std::optional<Bar> bar;
    double spaceBefore = 0, spaceAfter = 4;
    double keepWithNext = 0; // a heading moves to the next page unless this much fits below it
};

QFont fontFor(const Face &face, const Style &style)
{
    QFont f;
    if (style.emoji) { // the outline font, for emoji that no colour font has
        f.setFamilies({u"Noto Emoji"_s});
        f.setStyleStrategy(QFont::NoFontMerging);
    } else { // for characters these don't have, Qt looks through the system's fonts
        f.setFamilies({face.mono || style.mono ? u"Noto Sans Mono"_s : u"Noto Sans"_s});
        f.setBold(face.bold || style.bold);
        f.setItalic((face.italic || style.italic) && !(face.mono || style.mono));
    }
    f.setHintingPreference(QFont::PreferNoHinting);
    f.setPixelSize(qMax(1, qRound(face.size * style.scale * kDot)));
    return f;
}

// Whether a character (as a person sees it: one grapheme) should show as a colour picture.
bool isEmoji(const QString &grapheme)
{
    // The symbols before U+1F000 that are emoji without asking for it with U+FE0F.
    static const QSet<uint> symbols{
        0x231a, 0x231b, 0x23e9, 0x23ea, 0x23eb, 0x23ec, 0x23f0, 0x23f3, 0x25fd, 0x25fe, 0x2614, 0x2615, 0x2648, 0x2649, 0x264a,
        0x264b, 0x264c, 0x264d, 0x264e, 0x264f, 0x2650, 0x2651, 0x2652, 0x2653, 0x267f, 0x2693, 0x26a1, 0x26aa, 0x26ab, 0x26bd,
        0x26be, 0x26c4, 0x26c5, 0x26ce, 0x26d4, 0x26ea, 0x26f2, 0x26f3, 0x26f5, 0x26fa, 0x26fd, 0x2705, 0x270a, 0x270b, 0x2728,
        0x274c, 0x274e, 0x2753, 0x2754, 0x2755, 0x2757, 0x2795, 0x2796, 0x2797, 0x27b0, 0x27bf, 0x2b1b, 0x2b1c, 0x2b50, 0x2b55};
    const uint c = grapheme.size() > 1 && grapheme[0].isHighSurrogate() ? QChar::surrogateToUcs4(grapheme[0], grapheme[1])
                                                                       : grapheme[0].unicode();
    if (c < 0x80 && !grapheme.contains(QChar(0x20e3))) // digits, # and * only as keycaps
        return false;
    if (grapheme.contains(QChar(0xfe0e)))
        return false;
    return grapheme.contains(QChar(0xfe0f)) || symbols.contains(c) || (c >= 0x1f1e6 && c <= 0x1f1ff) || (c >= 0x1f300 && c <= 0x1faff)
        || c == 0x1f004 || c == 0x1f0cf || c == 0x1f18e || (c >= 0x1f191 && c <= 0x1f19a) || c == 0x1f201 || c == 0x1f21a
        || c == 0x1f22f || (c >= 0x1f232 && c <= 0x1f23a && c != 0x1f237) || c == 0x1f250 || c == 0x1f251;
}

// A PDF can't embed colour fonts, so emoji go in as small pictures, drawn with the system's
// (or a bundled) colour emoji font.
struct EmojiPicture
{
    QImage image; // null if no colour font has it
    double advance = 0, ascent = 0; // in pixels, at kEmojiPixels
};
constexpr int kEmojiPixels = 96;

const EmojiPicture &emojiPicture(const QString &grapheme)
{
    static thread_local QHash<QString, EmojiPicture> cache;
    auto it = cache.find(grapheme);
    if (it != cache.end())
        return *it;
    EmojiPicture e;
    QFont font;
#if defined(Q_OS_APPLE)
    font.setFamilies({u"Apple Color Emoji"_s});
#elif defined(Q_OS_WIN)
    font.setFamilies({u"Segoe UI Emoji"_s});
#else
    font.setFamilies({u"Noto Color Emoji"_s});
#endif
    font.setPixelSize(kEmojiPixels);
    const QFontMetricsF metrics(font);
    e.advance = metrics.horizontalAdvance(grapheme);
    e.ascent = std::ceil(metrics.ascent());
    if (e.advance > 0 && e.advance < 4 * kEmojiPixels) {
        QImage image(int(std::ceil(e.advance)), int(e.ascent + std::ceil(metrics.descent())), QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        QPainter p(&image);
        p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing | QPainter::SmoothPixmapTransform);
        p.setFont(font);
        p.drawText(QPointF(0, e.ascent), grapheme);
        p.end();
        // All in one grey means that no colour font drew it.
        bool colour = false;
        for (int y = 0; y < image.height() && !colour; ++y)
            for (int x = 0; x < image.width() && !colour; ++x) {
                const QRgb c = image.pixel(x, y);
                colour = qAlpha(c) > 0 && (qRed(c) != 0 || qGreen(c) != 0 || qBlue(c) != 0);
            }
        if (colour)
            e.image = image;
    }
    return *cache.insert(grapheme, e);
}

// Splits text so that each emoji is in a run of its own.
class EmojiSplitter
{
public:
    void append(const QString &text, const Style &style, QList<Run> *out) const
    {
        QTextBoundaryFinder finder(QTextBoundaryFinder::Grapheme, text);
        Run plain{QString(), style};
        const auto flush = [&] {
            if (!plain.text.isEmpty())
                out->append(plain);
            plain.text.clear();
        };
        for (qsizetype from = 0, to = finder.toNextBoundary(); to > from; from = to, to = finder.toNextBoundary()) {
            const QString grapheme = text.mid(from, to - from);
            if (!isEmoji(grapheme)) {
                plain.text += grapheme;
                continue;
            }
            flush();
            Run r{grapheme, style};
            r.style.emoji = true;
            out->append(r);
        }
        flush();
    }
};

QString points(const QString &score)
{
    bool ok = false;
    score.toLongLong(&ok);
    return ok ? score + (score == "1"_L1 ? " point"_L1 : " points"_L1) : score;
}

QString pageTitle(const PostPage &page)
{
    return page.subreddit.isEmpty() ? page.title : page.title + " : r/"_L1 + page.subreddit;
}

bool sameLink(const QString &text, const QString &href)
{
    const auto norm = [](QString s) {
        static const QRegularExpression scheme(u"^(https?://)?(www\\.)?"_s);
        s.remove(scheme);
        while (s.endsWith(u'/'))
            s.chop(1);
        return s;
    };
    const QString h = norm(href);
    return norm(text) == h || (text.endsWith(u'…') && h.startsWith(norm(text.chopped(1))));
}

// HTML -> blocks ----------------------------------------------------------------------------------

class Builder
{
public:
    explicit Builder(const PostPage &page) : m_page(page) { }

    QList<Block> build()
    {
        Block title = text(m_page.title, kH1);
        title.spaceAfter = 3;
        add(title);

        QStringList meta;
        if (!m_page.subreddit.isEmpty())
            meta << "r/"_L1 + m_page.subreddit;
        if (!m_page.author.isEmpty())
            meta << "u/"_L1 + m_page.author;
        if (!m_page.score.isEmpty() && m_page.score != "?"_L1)
            meta << points(m_page.score);
        meta << u"%1 comment%2"_s.arg(m_page.numComments).arg(m_page.numComments == 1 ? QString() : u"s"_s);
        if (!m_page.created.isEmpty())
            meta << m_page.created;
        Block m = text(meta.join(u"  ·  "_s), kMeta);
        m.spaceAfter = 6;
        add(m);

        if (!m_page.linkUrl.isEmpty()) {
            Block link = text(m_page.linkUrl, kLinkFace, m_page.linkUrl);
            link.spaceAfter = 6;
            add(link);
        }
        addHtml(m_page.mediaHtml, 0);
        addHtml(m_page.bodyHtml, 0);
        addRule(0);

        const auto real = std::count_if(m_page.comments.begin(), m_page.comments.end(), [](const Comment &c) { return !c.note; });
        Block heading = real > 0 ? text(u"Comments (%1 shown)"_s.arg(real), kH3) : text(u"No comments."_s, kNoteFace);
        heading.keepWithNext = real > 0 ? 40 : 0;
        add(heading);
        for (const Comment &c : m_page.comments)
            addComment(c);
        return std::move(m_out);
    }

private:
    struct Context
    {
        double indent = 0;
        bool quote = false;
    };

    Block text(const QString &s, const Face &face, const QString &href = {}) const
    {
        Block b;
        b.face = face;
        Style style;
        style.href = href;
        m_split.append(s, style, &b.runs);
        return b;
    }

    void add(Block b)
    {
        b.spaceBefore += m_gap;
        m_gap = 0;
        m_out.append(std::move(b));
    }

    void addRule(double indent)
    {
        Block b;
        b.kind = Block::Rule;
        b.indent = indent;
        b.spaceBefore = 4;
        b.spaceAfter = 6;
        add(b);
    }

    void addComment(const Comment &c)
    {
        const double x = qMin(c.depth, kMaxIndentLevels) * kIndent;
        const double indent = x + kBarWidth + kBarGap;
        m_bar = Bar{x, kThreads[c.depth % std::size(kThreads)]};
        m_gap = 5;
        const auto addText = [&](Block b, double after) {
            b.indent = indent;
            b.bar = m_bar;
            b.spaceAfter = after;
            add(b);
        };
        if (c.note) {
            addText(text(parseHtml(c.bodyHtml)->allText().trimmed(), kNoteFace), 2);
        } else {
            Block head;
            head.face = kMeta;
            Style name;
            name.bold = true;
            name.color = kText;
            m_split.append("u/"_L1 + c.author, name, &head.runs);
            if (c.author == m_page.author && !c.author.isEmpty() && c.author != "[deleted]"_L1) {
                name.color = kLink;
                head.runs.append({u"  OP"_s, name});
            }
            QString tail;
            if (!c.score.isEmpty())
                tail += u"  ·  "_s + points(c.score);
            if (!c.created.isEmpty())
                tail += u"  ·  "_s + c.created;
            head.runs.append({tail, {}});
            head.keepWithNext = 16;
            addText(head, 2);
            if (c.bodyHtml.trimmed().isEmpty())
                addText(text(u"[no text]"_s, kNoteFace), 4);
            else
                addHtml(c.bodyHtml, indent);
        }
        m_bar.reset();
    }

    void addHtml(const QString &html, double indent)
    {
        if (html.trimmed().isEmpty())
            return;
        const Context ctx{indent, false};
        walkChildren(parseHtml(html).get(), ctx);
        flush(ctx);
    }

    void walkChildren(const HtmlNode *n, const Context &ctx)
    {
        for (const auto &c : n->children)
            walk(c.get(), ctx);
    }

    void walk(const HtmlNode *n, const Context &ctx)
    {
        static const QStringList inlineTags{u"a"_s, u"b"_s, u"strong"_s, u"i"_s, u"em"_s, u"code"_s, u"span"_s, u"del"_s,
                                            u"s"_s, u"strike"_s, u"sup"_s, u"sub"_s, u"u"_s, u"small"_s, u"abbr"_s,
                                            u"cite"_s, u"q"_s, u"mark"_s};
        const QString &tag = n->tag;
        if (!n->isElement()) {
            appendText(n->text, {});
        } else if (tag == "br"_L1) {
            m_runs.append({u"\n"_s, {}});
        } else if (tag == "img"_L1) {
            flush(ctx);
            addImage(n->attr(u"src"), ctx);
        } else if (inlineTags.contains(tag)) {
            if (n->first(u"img"_s)) // e.g. <a><img></a>
                walkChildren(n, ctx);
            else
                appendInline(n, {});
        } else if (tag == "hr"_L1) {
            flush(ctx);
            addRule(ctx.indent);
        } else if (tag.size() == 2 && tag[0] == u'h' && tag[1].isDigit()) {
            flush(ctx);
            appendInlineChildren(n, {});
            flush(ctx, tag == "h1"_L1 ? kH2 : tag == "h2"_L1 ? kH3 : kH4, 3);
        } else if (tag == "pre"_L1) {
            flush(ctx);
            QString code = n->allText();
            while (code.endsWith(u'\n') || code.endsWith(u' '))
                code.chop(1);
            m_split.append(code.replace(u'\t', u"    "_s), {}, &m_runs);
            flush(ctx, kMono, 0, 4, true);
        } else if (tag == "blockquote"_L1) {
            flush(ctx);
            const Context inner{ctx.indent + 10, true};
            walkChildren(n, inner);
            flush(inner);
        } else if (tag == "ul"_L1 || tag == "ol"_L1) {
            flush(ctx);
            const Context inner{ctx.indent + 12, ctx.quote};
            int number = n->attr(u"start", u"1"_s).toInt();
            for (const auto &li : n->children) {
                if (!li->isElement())
                    continue;
                m_prefix = tag == "ol"_L1 ? QString::number(number++) + ". "_L1 : u"•  "_s;
                if (li->tag == "li"_L1)
                    walkChildren(li.get(), inner);
                else
                    walk(li.get(), inner);
                flush(inner, kBody, 0, 2);
                m_prefix.clear();
            }
        } else if (tag == "table"_L1) {
            flush(ctx);
            const auto rows = n->select(u"tr"_s);
            for (const HtmlNode *row : rows) {
                bool first = true;
                for (const auto &cell : row->children) {
                    if (cell->tag != "td"_L1 && cell->tag != "th"_L1)
                        continue;
                    if (!first) {
                        Style separator;
                        separator.color = kNote;
                        m_runs.append({u"  |  "_s, separator});
                    }
                    first = false;
                    Style style;
                    style.bold = cell->tag == "th"_L1;
                    appendInlineChildren(cell.get(), style);
                }
                flush(ctx, kBody, 0, 1.5);
            }
        } else { // p, div, li, figure, …
            flush(ctx);
            walkChildren(n, ctx);
            flush(ctx);
        }
    }

    void appendInlineChildren(const HtmlNode *n, const Style &style)
    {
        for (const auto &c : n->children) {
            if (c->isElement())
                appendInline(c.get(), style);
            else
                appendText(c->text, style);
        }
    }

    void appendInline(const HtmlNode *n, Style style)
    {
        const QString &tag = n->tag;
        if (tag == "br"_L1)
            m_runs.append({u"\n"_s, style});
        if (tag == "br"_L1 || tag == "img"_L1)
            return;
        QString href;
        if (tag == "b"_L1 || tag == "strong"_L1) {
            style.bold = true;
        } else if (tag == "i"_L1 || tag == "em"_L1 || tag == "cite"_L1) {
            style.italic = true;
        } else if (tag == "code"_L1) {
            style.code = style.mono = true;
            style.scale *= 0.9;
        } else if (tag == "del"_L1 || tag == "s"_L1 || tag == "strike"_L1) {
            style.strike = true;
        } else if (tag == "sup"_L1 || tag == "sub"_L1) {
            style.scale *= 0.75;
        } else if (tag == "small"_L1) {
            style.scale *= 0.85;
        } else if (tag == "a"_L1) {
            href = n->attr(u"href");
            style.color = kLink;
            style.href = href;
        }
        const qsizetype start = m_runs.size();
        appendInlineChildren(n, style);
        if (href.isEmpty() || m_runs.size() == start)
            return;
        // Links are clickable, but on paper they aren't: spell out the target when the text
        // doesn't already show it.
        QString shown;
        for (qsizetype i = start; i < m_runs.size(); ++i)
            shown += m_runs.at(i).text;
        shown = shown.trimmed();
        static const QRegularExpression internal(u"^/?[ur]/[\\w-]+/?$"_s);
        if (!internal.match(shown).hasMatch() && !sameLink(shown, href)) {
            Style note;
            note.color = kNote;
            note.scale = 0.8;
            note.href = href;
            m_runs.append({" ("_L1 + href + u')', note});
        }
    }

    void appendText(const QString &raw, const Style &style)
    {
        QString s = raw.simplified();
        if (!raw.isEmpty() && raw.front().isSpace())
            s.prepend(u' ');
        if (!s.trimmed().isEmpty() && raw.back().isSpace())
            s.append(u' ');
        // No space at the start of a line, or after another one.
        const bool atStart = m_runs.isEmpty() || m_runs.last().text.endsWith(u'\n') || m_runs.last().text.endsWith(u' ');
        if (atStart && s.startsWith(u' '))
            s.remove(0, 1);
        if (s.isEmpty())
            return;
        if (!m_prefix.isEmpty() && !s.trimmed().isEmpty()) {
            m_runs.append({m_prefix, {}});
            m_prefix.clear();
        }
        m_split.append(s, style, &m_runs);
    }

    void flush(const Context &ctx, const Face &face = kBody, double before = 0, double after = 4, bool codeBox = false)
    {
        Block b;
        b.runs.swap(m_runs);
        while (!codeBox && !b.runs.isEmpty()) {
            QString &last = b.runs.last().text;
            while (!last.isEmpty() && last.back().isSpace())
                last.chop(1);
            if (!last.isEmpty())
                break;
            b.runs.removeLast();
        }
        if (std::all_of(b.runs.cbegin(), b.runs.cend(), [](const Run &r) { return r.text.trimmed().isEmpty(); }))
            return;
        if (ctx.quote)
            for (Run &r : b.runs)
                if (!r.style.color)
                    r.style.color = kQuote;
        b.face = face;
        b.codeBox = codeBox;
        b.indent = ctx.indent;
        b.bar = m_bar;
        b.spaceBefore = before;
        b.spaceAfter = after;
        add(b);
    }

    void addImage(const QString &src, const Context &ctx)
    {
        bool ok = false;
        const int i = src.startsWith("img:"_L1) ? src.mid(4).toInt(&ok) : -1;
        if (!ok || i < 0 || i >= m_page.imageUrls.size())
            return;
        const QImage image = m_page.images.value(i);
        Block b;
        if (image.isNull()) {
            const QString url = m_page.imageUrls.at(i);
            b = text("[image: "_L1 + takeChars(url, 100) + u']', kLinkFace, url);
        } else {
            b.kind = Block::Image;
            b.image = image;
            b.spaceBefore = 2;
        }
        b.indent = ctx.indent;
        b.bar = m_bar;
        add(b);
    }

    const PostPage &m_page;
    EmojiSplitter m_split;
    QList<Block> m_out;
    QList<Run> m_runs;
    QString m_prefix; // the bullet or number waiting for its text
    std::optional<Bar> m_bar;
    double m_gap = 0; // extra space above the next block
};

// Blocks -> pages ---------------------------------------------------------------------------------

struct PlacedEmoji
{
    int position; // in the layout's text
    double height, ascent, width; // in dots
    QImage image;
};

struct TextBlock
{
    QTextLayout layout;
    QList<PlacedEmoji> emoji;
};

struct Op
{
    enum Kind { Fill, Line, Picture } kind;
    QRectF rect; // Line: where its text starts and its baseline
    QRgb color = 0;
    std::shared_ptr<TextBlock> text = {};
    int line = 0;
    QImage image = {};
};

class Paginator
{
public:
    Paginator(double width, double height) : m_width(width), m_height(height) { }

    void place(const Block &b)
    {
        if (m_y > 0)
            m_y += b.spaceBefore;
        if (b.kind == Block::Text) {
            placeText(b);
        } else if (b.kind == Block::Image) {
            placeImage(b);
        } else {
            if (m_y + 6 > m_height)
                newPage();
            add({Op::Fill, QRectF(b.indent, m_y + 2, m_width - b.indent, 0.75), kRule});
            m_y += 3;
        }
        m_y += b.spaceAfter;
        if (m_y > m_height)
            newPage();
    }

    QList<QList<Op>> pages() const
    {
        QList<QList<Op>> out = m_pages;
        if (out.size() > 1 && out.last().isEmpty())
            out.removeLast();
        return out;
    }

private:
    void newPage()
    {
        m_pages.append(QList<Op>());
        m_y = 0;
    }

    void add(const Op &op) { m_pages.last().append(op); }

    void addBar(const Block &b, double top, double bottom)
    {
        if (b.bar)
            add({Op::Fill, QRectF(b.bar->x, top, kBarWidth, qMin(bottom, m_height) - top), b.bar->color});
    }

    static std::shared_ptr<TextBlock> layOut(const Block &b, double width)
    {
        auto block = std::make_shared<TextBlock>();
        QString text;
        QList<QTextLayout::FormatRange> formats;
        for (const Run &r : b.runs) {
            QTextCharFormat f;
            f.setFont(fontFor(b.face, r.style));
            f.setForeground(QColor(r.style.color ? r.style.color : b.face.color));
            f.setFontStrikeOut(r.style.strike);
            if (r.style.code)
                f.setBackground(QColor(kCodeBg));
            if (!r.style.href.isEmpty()) {
                f.setAnchor(true);
                f.setAnchorHref(r.style.href);
            }
            QString shown = r.text;
            if (const EmojiPicture *e = r.style.emoji ? &emojiPicture(r.text) : nullptr; e && !e->image.isNull()) {
                // A blank as wide as the picture keeps its place in the line.
                Style blank = r.style;
                blank.emoji = false;
                QFont font = fontFor(b.face, blank);
                const double scale = double(font.pixelSize()) / kEmojiPixels, width = e->advance * scale;
                shown = QChar(QChar::Nbsp);
                font.setLetterSpacing(QFont::AbsoluteSpacing, width - QFontMetricsF(font).horizontalAdvance(shown));
                f.setFont(font);
                block->emoji.append({int(text.size()), e->image.height() * scale, e->ascent * scale, e->image.width() * scale, e->image});
            }
            formats.append({int(text.size()), int(shown.size()), f});
            text += shown;
        }
        text.replace(u'\n', QChar::LineSeparator);
        QTextLayout *layout = &block->layout;
        layout->setText(text);
        layout->setFont(fontFor(b.face, {}));
        layout->setFormats(formats);
        QTextOption option;
        option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
        option.setUseDesignMetrics(true);
        layout->setTextOption(option);
        layout->beginLayout();
        for (QTextLine line = layout->createLine(); line.isValid(); line = layout->createLine())
            line.setLineWidth(width * kDot);
        layout->endLayout();
        return block;
    }

    void placeText(const Block &b)
    {
        const double lineHeight = b.face.size * kLineHeight;
        const auto text = layOut(b, qMax(40.0, m_width - b.indent));
        const int count = text->layout.lineCount();
        if (b.keepWithNext > 0 && m_y > 0 && m_y + count * lineHeight + b.spaceAfter + b.keepWithNext > m_height)
            newPage();
        for (int line = 0; line < count;) {
            int take = qMin(int((m_height - m_y) / lineHeight), count - line);
            if (take <= 0) {
                if (m_y > 0) {
                    newPage();
                    continue;
                }
                take = 1;
            }
            const double height = take * lineHeight;
            const bool last = line + take >= count;
            addBar(b, m_y, m_y + height + (last ? b.spaceAfter : 0));
            if (b.codeBox)
                add({Op::Fill, QRectF(b.indent - 2, m_y - 1, m_width - b.indent + 2, height + 2), kCodeBg});
            for (int i = 0; i < take; ++i)
                add({Op::Line, QRectF(b.indent, m_y + i * lineHeight + b.face.size * 1.02, 0, 0), 0, text, line + i});
            m_y += height;
            line += take;
            if (!last)
                newPage();
        }
    }

    void placeImage(const Block &b)
    {
        // Like a browser, 96 pixels to the inch.
        const QSizeF natural = b.image.deviceIndependentSize() * 0.75;
        const double maxWidth = b.bar ? qMin(270.0, m_width - b.indent) : m_width - b.indent;
        const double maxHeight = b.bar ? 270 : m_height * 0.85; // pictures in comments stay small
        const double scale = qMin(1.0, qMin(maxWidth / natural.width(), maxHeight / natural.height()));
        const QSizeF size = natural * scale;
        if (m_y > 0 && m_y + size.height() > m_height)
            newPage();
        addBar(b, m_y, m_y + size.height() + b.spaceAfter);
        Op op{Op::Picture, QRectF(QPointF(b.indent, m_y), size)};
        op.image = b.image;
        add(op);
        m_y += size.height();
    }

    const double m_width, m_height;
    QList<QList<Op>> m_pages{QList<Op>()};
    double m_y = 0;
};

QRectF dots(const QRectF &r)
{
    return QRectF(r.topLeft() * kDot, r.size() * kDot);
}

void draw(QPainter *p, const QList<Op> &ops)
{
    for (const Op &op : ops) {
        if (op.kind == Op::Fill) {
            p->fillRect(dots(op.rect), QColor(op.color));
        } else if (op.kind == Op::Picture) {
            p->drawImage(dots(op.rect), op.image);
        } else {
            const QTextLine line = op.text->layout.lineAt(op.line);
            const double x = op.rect.x() * kDot, baseline = op.rect.y() * kDot;
            line.draw(p, QPointF(x, baseline - line.y() - line.ascent()));
            for (const PlacedEmoji &e : op.text->emoji)
                if (e.position >= line.textStart() && e.position < line.textStart() + line.textLength())
                    p->drawImage(QRectF(x + qMin(line.cursorToX(e.position), line.cursorToX(e.position + 1)), baseline - e.ascent, e.width, e.height),
                                 e.image);
        }
    }
}

} // namespace

void PdfRenderer::loadFonts()
{
    for (const auto name : {"NotoSans-Regular"_L1, "NotoSans-Bold"_L1, "NotoSans-Italic"_L1, "NotoSans-BoldItalic"_L1,
                            "NotoSansMono-Regular"_L1, "NotoEmoji"_L1}) {
        if (QFontDatabase::addApplicationFont(":/assets/fonts/"_L1 + name + ".ttf"_L1) < 0)
            qWarning("Couldn't load the font %s", name.data());
    }
    // The Linux packages bring fonts for the world's scripts and colour emoji, in case the
    // system has none.
    const QDir extra(QCoreApplication::applicationDirPath() + "/../share/fonts"_L1);
    const QStringList files = extra.entryList({u"*.ttf"_s, u"*.otf"_s, u"*.ttc"_s}, QDir::Files);
    for (const QString &file : files)
        QFontDatabase::addApplicationFont(extra.filePath(file));
}

QString PdfRenderer::plainText() const
{
    QString out;
    const QList<Block> blocks = Builder(m_page).build();
    for (const Block &b : blocks) {
        for (const Run &r : b.runs)
            out += r.text;
        out += u'\n';
    }
    return out;
}

bool PdfRenderer::write(QIODevice *out, const QString &paper, bool headerFooter) const
{
    QPdfWriter pdf(out);
    pdf.setResolution(kDpi);
    pdf.setPageSize(QPageSize(paper.compare("A4"_L1, Qt::CaseInsensitive) == 0 ? QPageSize::A4 : QPageSize::Letter));
    pdf.setPageMargins(QMarginsF(0, 0, 0, 0));
    pdf.setTitle(pageTitle(m_page));
    pdf.setCreator(u"Reddit → PDF"_s);
#if QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
    pdf.setAuthor(m_page.author.isEmpty() ? u"Reddit"_s : m_page.author);
#endif
    const QSizeF size = pdf.pageLayout().pageSize().size(QPageSize::Point);

    Paginator paginator(size.width() - 2 * kMargin, size.height() - 2 * kMargin);
    const QList<Block> blocks = Builder(m_page).build();
    for (const Block &b : blocks)
        paginator.place(b);
    const QList<QList<Op>> pages = paginator.pages();

    QPainter p;
    if (!p.begin(&pdf))
        return false;
    const QFont small = fontFor({6.5, false, false, false, 0xff000000}, {});
    const QFontMetricsF metrics(small);
    const QDateTime now = QDateTime::currentDateTime();
    const QString date = QLocale::c().toString(now, u"M/d/yy, h:mm AP"_s);
    const double left = kMargin * kDot, right = (size.width() - kMargin) * kDot;
    for (int i = 0; i < pages.size(); ++i) {
        if (i > 0 && !pdf.newPage())
            return false;
        p.save();
        p.translate(left, left);
        draw(&p, pages.at(i));
        p.restore();
        if (!headerFooter)
            continue;
        const double gap = 24 * kDot;
        const double top = (kMargin / 2 + 6.5 * 0.35) * kDot, bottom = (size.height() - kMargin / 2 + 6.5 * 0.35) * kDot;
        p.setFont(small);
        p.setPen(Qt::black);
        p.drawText(QPointF(left, top), date);
        const QString title = metrics.elidedText(pageTitle(m_page), Qt::ElideRight, right - left - metrics.horizontalAdvance(date) - gap);
        p.drawText(QPointF(right - metrics.horizontalAdvance(title), top), title);
        const QString number = u"%1/%2"_s.arg(i + 1).arg(pages.size());
        p.drawText(QPointF(right - metrics.horizontalAdvance(number), bottom), number);
        p.drawText(QPointF(left, bottom),
                   metrics.elidedText(m_page.pageUrl, Qt::ElideMiddle, right - left - metrics.horizontalAdvance(number) - gap));
    }
    return p.end();
}

#include "html.h"
#include "model.h"

#include <QHash>
#include <QRegularExpression>
#include <QSet>
#include <QTextDocumentFragment>
#include <QUrl>
#include <functional>

using namespace Qt::StringLiterals;

// Nodes ------------------------------------------------------------------------------------

bool HtmlNode::hasAttr(QStringView name) const
{
    for (const auto &a : m_attrs)
        if (a.first == name)
            return true;
    return false;
}

QString HtmlNode::attr(QStringView name, const QString &fallback) const
{
    for (const auto &a : m_attrs)
        if (a.first == name)
            return a.second;
    return fallback;
}

void HtmlNode::addAttr(const QString &name, const QString &value)
{
    if (hasAttr(name))
        return;
    m_attrs.append({name, value});
    if (name == "class"_L1)
        m_classes = value.simplified().split(u' ', Qt::SkipEmptyParts);
}

static void collectText(const HtmlNode *n, QStringList *out)
{
    if (!n->isElement())
        out->append(n->text);
    for (const auto &c : n->children)
        collectText(c.get(), out);
}

QString HtmlNode::allText() const
{
    QStringList parts;
    collectText(this, &parts);
    return parts.join(QString());
}

QString HtmlNode::cleanText() const
{
    QStringList parts;
    collectText(this, &parts);
    return parts.join(u' ').simplified();
}

// Selectors: tag, #id, .class, [attr], [attr=v], [attr^=v], [attr*=v], descendant, ">", ",". ---

namespace {

struct Compound
{
    QString tag, id;
    QStringList classes;
    struct Attr
    {
        QString name, value;
        char op; // 0 (has), '=', '^', '*'
    };
    QList<Attr> attrs;
    bool child = false; // must be a direct child of what the previous part matches

    bool matches(const HtmlNode *n) const
    {
        if (!n->isElement() || (!tag.isEmpty() && n->tag != tag) || (!id.isEmpty() && n->attr(u"id") != id))
            return false;
        for (const QString &c : classes)
            if (!n->hasClass(c))
                return false;
        for (const Attr &a : attrs) {
            if (!n->hasAttr(a.name))
                return false;
            const QString v = n->attr(a.name);
            if ((a.op == '=' && v != a.value) || (a.op == '^' && !v.startsWith(a.value))
                || (a.op == '*' && !v.contains(a.value)))
                return false;
        }
        return true;
    }
};

using Selector = QList<QList<Compound>>;

Selector parseSelector(const QString &css)
{
    Selector out;
    const QStringList alternatives = css.split(u',');
    for (const QString &alternative : alternatives) {
        QList<Compound> parts;
        bool child = false;
        const QStringList words = alternative.simplified().split(u' ', Qt::SkipEmptyParts);
        for (const QString &word : words) {
            if (word == ">"_L1) {
                child = true;
                continue;
            }
            Compound c;
            c.child = child;
            child = false;
            int i = 0;
            const auto name = [&] {
                const int start = i;
                while (i < word.size() && (word[i].isLetterOrNumber() || word[i] == u'-' || word[i] == u'_'))
                    ++i;
                return word.mid(start, i - start);
            };
            c.tag = name();
            while (i < word.size()) {
                const QChar ch = word[i++];
                if (ch == u'#') {
                    c.id = name();
                } else if (ch == u'.') {
                    c.classes << name();
                } else if (ch == u'[') {
                    Compound::Attr a{name(), {}, 0};
                    if (i < word.size() && (word[i] == u'^' || word[i] == u'*'))
                        a.op = word[i++].toLatin1();
                    else if (i < word.size() && word[i] == u'=')
                        a.op = '=';
                    const int end = word.indexOf(u']', i);
                    a.value = word.mid(i + 1, end - i - 1).remove(u'"');
                    c.attrs << a;
                    i = end + 1;
                }
            }
            parts << c;
        }
        out << parts;
    }
    return out;
}

const Selector &selector(const QString &css)
{
    static thread_local QHash<QString, Selector> cache;
    auto it = cache.find(css);
    if (it == cache.end())
        it = cache.insert(css, parseSelector(css));
    return *it;
}

bool matchesFrom(const HtmlNode *n, const QList<Compound> &parts, int i)
{
    if (!parts[i].matches(n))
        return false;
    if (i == 0)
        return true;
    for (const HtmlNode *p = n->parent; p; p = p->parent) {
        if (matchesFrom(p, parts, i - 1))
            return true;
        if (parts[i].child)
            return false;
    }
    return false;
}

bool matchesSelector(const HtmlNode *n, const Selector &s)
{
    for (const auto &parts : s)
        if (!parts.isEmpty() && matchesFrom(n, parts, parts.size() - 1))
            return true;
    return false;
}

// Visits the descendants in document order until visit() returns true.
bool walk(const HtmlNode *n, const std::function<bool(const HtmlNode *)> &visit)
{
    for (const auto &c : n->children)
        if (visit(c.get()) || walk(c.get(), visit))
            return true;
    return false;
}

} // namespace

QList<const HtmlNode *> HtmlNode::select(const QString &css) const
{
    const Selector s = selector(css);
    QList<const HtmlNode *> out;
    walk(this, [&](const HtmlNode *n) {
        if (matchesSelector(n, s))
            out << n;
        return false;
    });
    return out;
}

const HtmlNode *HtmlNode::first(const QString &css) const
{
    const Selector s = selector(css);
    const HtmlNode *found = nullptr;
    walk(this, [&](const HtmlNode *n) {
        if (matchesSelector(n, s))
            found = n;
        return found != nullptr;
    });
    return found;
}

const HtmlNode *HtmlNode::firstOutside(const QString &css, const QString &stop) const
{
    const QList<const HtmlNode *> all = select(css);
    for (const HtmlNode *n : all) {
        const HtmlNode *p = n->parent;
        while (p && p != this && !p->matches(stop))
            p = p->parent;
        if (p == this)
            return n;
    }
    return nullptr;
}

bool HtmlNode::matches(const QString &css) const
{
    return matchesSelector(this, selector(css));
}

// Parser -----------------------------------------------------------------------------------------

static QString decodeEntities(const QString &s)
{
    if (!s.contains(u'&'))
        return s;
    static const QHash<QString, QString> common{{u"amp"_s, u"&"_s}, {u"lt"_s, u"<"_s}, {u"gt"_s, u">"_s},
                                                {u"quot"_s, u"\""_s}, {u"apos"_s, u"'"_s}, {u"nbsp"_s, u"\u00a0"_s}};
    QString out;
    out.reserve(s.size());
    for (int i = 0; i < s.size(); ++i) {
        const int end = s[i] == u'&' ? s.indexOf(u';', i) : -1;
        if (end < 0 || end - i > 12 || end == i + 1) {
            out += s[i];
            continue;
        }
        const QString name = s.mid(i + 1, end - i - 1);
        QString value;
        if (name.startsWith(u'#')) {
            bool ok = false;
            const uint code = name.size() > 1 && name[1].toLower() == u'x' ? name.mid(2).toUInt(&ok, 16) : name.mid(1).toUInt(&ok);
            if (ok && code > 0 && code <= 0x10ffff && !QChar::isSurrogate(code)) {
                const char32_t c = code;
                value = QString::fromUcs4(&c, 1);
            }
        } else if (const auto it = common.find(name); it != common.end()) {
            value = *it;
        } else {
            // The rarer names (&eacute; …) are Qt's to know.
            const QString text = QTextDocumentFragment::fromHtml(u'&' + name + u';').toPlainText();
            if (!text.contains(name))
                value = text;
        }
        if (value.isEmpty()) {
            out += s[i];
        } else {
            out += value;
            i = end;
        }
    }
    return out;
}

namespace {

const QSet<QString> &voidTags()
{
    static const QSet<QString> s{u"area"_s, u"base"_s, u"br"_s, u"col"_s, u"embed"_s, u"hr"_s, u"img"_s, u"input"_s,
                                 u"link"_s, u"meta"_s, u"param"_s, u"source"_s, u"track"_s, u"wbr"_s};
    return s;
}

// A start tag of one of these ends an open <p>.
const QSet<QString> &blockTags()
{
    static const QSet<QString> s{u"address"_s, u"article"_s, u"aside"_s, u"blockquote"_s, u"details"_s, u"div"_s, u"dl"_s,
                                 u"fieldset"_s, u"figcaption"_s, u"figure"_s, u"footer"_s, u"form"_s, u"h1"_s, u"h2"_s,
                                 u"h3"_s, u"h4"_s, u"h5"_s, u"h6"_s, u"header"_s, u"hr"_s, u"main"_s, u"nav"_s, u"ol"_s,
                                 u"p"_s, u"pre"_s, u"section"_s, u"table"_s, u"ul"_s};
    return s;
}

class Parser
{
public:
    explicit Parser(const QString &html) : m_html(html), m_root(std::make_unique<HtmlNode>())
    {
        m_root->tag = u"#root"_s;
        m_open = m_root.get();
    }

    std::unique_ptr<HtmlNode> run()
    {
        while (m_pos < m_html.size()) {
            const int lt = m_html.indexOf(u'<', m_pos);
            if (lt < 0) {
                addText(m_html.mid(m_pos));
                break;
            }
            const QChar next = lt + 1 < m_html.size() ? m_html[lt + 1] : QChar();
            if (!next.isLetter() && next != u'/' && next != u'!' && next != u'?') {
                addText(m_html.mid(m_pos, lt + 1 - m_pos)); // a lone "<"
                m_pos = lt + 1;
                continue;
            }
            addText(m_html.mid(m_pos, lt - m_pos));
            m_pos = lt + 1;
            if (next == u'!' || next == u'?')
                skipMarkup();
            else if (next == u'/')
                endTag();
            else
                startTag();
        }
        return std::move(m_root);
    }

private:
    void addText(const QString &raw, bool decode = true)
    {
        if (raw.isEmpty())
            return;
        auto n = std::make_unique<HtmlNode>();
        n->text = decode ? decodeEntities(raw) : raw;
        n->parent = m_open;
        m_open->children.push_back(std::move(n));
    }

    void skipMarkup()
    {
        const bool comment = QStringView(m_html).mid(m_pos).startsWith("!--"_L1);
        const int end = comment ? m_html.indexOf("-->"_L1, m_pos + 3) : m_html.indexOf(u'>', m_pos);
        m_pos = end < 0 ? m_html.size() : end + (comment ? 3 : 1);
    }

    QString tagName()
    {
        const int start = m_pos;
        while (m_pos < m_html.size() && !m_html[m_pos].isSpace() && m_html[m_pos] != u'>' && m_html[m_pos] != u'/')
            ++m_pos;
        return m_html.mid(start, m_pos - start).toLower();
    }

    // Closes the nearest open `names` element, unless a `limits` element is in between.
    void close(const QSet<QString> &names, const QSet<QString> &limits)
    {
        for (HtmlNode *n = m_open; n->parent; n = n->parent) {
            if (names.contains(n->tag)) {
                m_open = n->parent;
                return;
            }
            if (limits.contains(n->tag))
                return;
        }
    }

    void endTag()
    {
        ++m_pos;
        const QString name = tagName();
        const int gt = m_html.indexOf(u'>', m_pos);
        m_pos = gt < 0 ? m_html.size() : gt + 1;
        static const QSet<QString> table{u"table"_s, u"thead"_s, u"tbody"_s, u"tfoot"_s, u"tr"_s, u"td"_s, u"th"_s};
        close({name}, table.contains(name) ? QSet<QString>{} : QSet<QString>{u"td"_s, u"th"_s, u"table"_s});
    }

    void startTag()
    {
        auto node = std::make_unique<HtmlNode>();
        node->tag = tagName();
        bool selfClosed = false;
        while (m_pos < m_html.size()) {
            const QChar c = m_html[m_pos];
            if (c == u'>') {
                ++m_pos;
                break;
            }
            if (c.isSpace() || c == u'/') {
                selfClosed = c == u'/';
                ++m_pos;
                continue;
            }
            selfClosed = false;
            attribute(node.get());
        }

        const QString &tag = node->tag;
        if (blockTags().contains(tag))
            close({u"p"_s}, {u"td"_s, u"th"_s, u"table"_s, u"button"_s, u"caption"_s});
        if (tag == "li"_L1)
            close({tag}, {u"ul"_s, u"ol"_s});
        else if (tag == "dt"_L1 || tag == "dd"_L1)
            close({u"dt"_s, u"dd"_s}, {u"dl"_s});
        else if (tag == "option"_L1)
            close({tag}, {u"select"_s});
        else if (tag == "td"_L1 || tag == "th"_L1)
            close({u"td"_s, u"th"_s}, {u"tr"_s, u"table"_s});
        else if (tag == "tr"_L1)
            close({tag}, {u"table"_s});
        else if (tag == "tbody"_L1 || tag == "thead"_L1 || tag == "tfoot"_L1)
            close({u"tbody"_s, u"thead"_s, u"tfoot"_s}, {u"table"_s});

        HtmlNode *n = node.get();
        n->parent = m_open;
        m_open->children.push_back(std::move(node));
        if (voidTags().contains(n->tag) || selfClosed)
            return;
        m_open = n;
        const bool raw = n->tag == "script"_L1 || n->tag == "style"_L1;
        if (raw || n->tag == "title"_L1 || n->tag == "textarea"_L1) {
            int end = m_html.indexOf("</"_L1 + n->tag, m_pos, Qt::CaseInsensitive);
            if (end < 0)
                end = m_html.size();
            addText(m_html.mid(m_pos, end - m_pos), !raw);
            m_pos = end;
        }
    }

    void attribute(HtmlNode *node)
    {
        const int start = m_pos++;
        while (m_pos < m_html.size() && !m_html[m_pos].isSpace() && !u"=>/"_s.contains(m_html[m_pos]))
            ++m_pos;
        const QString name = m_html.mid(start, m_pos - start).toLower();
        int p = m_pos;
        while (p < m_html.size() && m_html[p].isSpace())
            ++p;
        if (p >= m_html.size() || m_html[p] != u'=') {
            node->addAttr(name, {});
            return;
        }
        ++p;
        while (p < m_html.size() && m_html[p].isSpace())
            ++p;
        QString value;
        if (p < m_html.size() && (m_html[p] == u'"' || m_html[p] == u'\'')) {
            int end = m_html.indexOf(m_html[p], p + 1);
            if (end < 0)
                end = m_html.size();
            value = m_html.mid(p + 1, end - p - 1);
            m_pos = qMin(end + 1, int(m_html.size()));
        } else {
            m_pos = p;
            while (m_pos < m_html.size() && !m_html[m_pos].isSpace() && m_html[m_pos] != u'>')
                ++m_pos;
            value = m_html.mid(p, m_pos - p);
        }
        node->addAttr(name, decodeEntities(value));
    }

    const QString m_html;
    int m_pos = 0;
    std::unique_ptr<HtmlNode> m_root;
    HtmlNode *m_open;
};

} // namespace

std::unique_ptr<HtmlNode> parseHtml(const QString &html)
{
    return Parser(html).run();
}

// Safe HTML ----------------------------------------------------------------------------------------

QString escapeHtml(const QString &text)
{
    return text.toHtmlEscaped();
}

QString absoluteUrl(const QString &base, const QString &href)
{
    const QUrl url = QUrl(base).resolved(QUrl(href.trimmed()));
    if (href.trimmed().isEmpty() || !url.isValid() || (url.scheme() != "http"_L1 && url.scheme() != "https"_L1))
        return {};
    return url.toString(QUrl::FullyEncoded);
}

static bool isRedditPicture(const QString &href)
{
    static const QRegularExpression re(u"^https://(i|preview|external-preview)\\.redd\\.it/[^?]+\\.(jpe?g|png|gif|webp)(\\?|$)"_s,
                                       QRegularExpression::CaseInsensitiveOption);
    return re.match(href).hasMatch();
}

static void clean(const HtmlNode *n, const QString &base, PostPage *page, QString *out)
{
    static const QSet<QString> allowed{
        u"a"_s, u"b"_s, u"strong"_s, u"i"_s, u"em"_s, u"code"_s, u"pre"_s, u"p"_s, u"br"_s, u"blockquote"_s, u"ul"_s, u"ol"_s,
        u"li"_s, u"h1"_s, u"h2"_s, u"h3"_s, u"h4"_s, u"h5"_s, u"h6"_s, u"hr"_s, u"del"_s, u"s"_s, u"strike"_s, u"sup"_s,
        u"sub"_s, u"u"_s, u"small"_s, u"span"_s, u"div"_s, u"table"_s, u"thead"_s, u"tbody"_s, u"tfoot"_s, u"tr"_s, u"td"_s,
        u"th"_s, u"caption"_s, u"figure"_s, u"figcaption"_s, u"img"_s, u"cite"_s, u"q"_s, u"mark"_s, u"abbr"_s};
    static const QSet<QString> dropped{u"script"_s, u"style"_s, u"iframe"_s, u"object"_s, u"embed"_s, u"noscript"_s,
                                       u"template"_s, u"svg"_s, u"video"_s, u"audio"_s};
    if (!n->isElement()) {
        *out += escapeHtml(n->text);
        return;
    }
    if (dropped.contains(n->tag))
        return;
    const auto children = [&] {
        for (const auto &c : n->children)
            clean(c.get(), base, page, out);
    };
    if (!allowed.contains(n->tag)) {
        children();
    } else if (n->tag == "img"_L1) {
        const QString src = absoluteUrl(base, n->attr(u"src"));
        if (!src.isEmpty())
            *out += page->imageRef(src);
    } else if (const QString href = n->tag == "a"_L1 ? absoluteUrl(base, n->attr(u"href")) : QString(); isRedditPicture(href)) {
        // Pictures in comments and posts arrive as links: show them, over their caption if any.
        *out += page->imageRef(href);
        if (!n->first(u"img"_s) && !n->cleanText().startsWith("http"_L1))
            children();
    } else if (n->tag == "br"_L1 || n->tag == "hr"_L1) {
        *out += u'<' + n->tag + u'>';
    } else {
        *out += u'<' + n->tag;
        if (!href.isEmpty())
            *out += " href=\""_L1 + escapeHtml(href) + u'"';
        *out += u'>';
        children();
        *out += "</"_L1 + n->tag + u'>';
    }
}

QString safeHtml(const HtmlNode *element, const QString &baseUrl, PostPage *page)
{
    QString out;
    if (element)
        for (const auto &c : element->children)
            clean(c.get(), baseUrl, page, &out);
    return out;
}

QString safeHtml(const QString &html, const QString &baseUrl, PostPage *page)
{
    return html.trimmed().isEmpty() ? QString() : safeHtml(parseHtml(html).get(), baseUrl, page);
}

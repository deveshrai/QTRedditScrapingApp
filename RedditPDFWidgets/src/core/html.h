// A small, forgiving HTML parser with CSS selectors: just what Reddit's and Redlib's pages need.
#pragma once

#include <QList>
#include <QString>
#include <QStringList>
#include <memory>
#include <vector>

struct PostPage;

class HtmlNode
{
public:
    QString tag; // lower case; empty for text
    QString text; // for text nodes
    HtmlNode *parent = nullptr;
    std::vector<std::unique_ptr<HtmlNode>> children;

    bool isElement() const { return !tag.isEmpty(); }
    bool hasAttr(QStringView name) const;
    QString attr(QStringView name, const QString &fallback = {}) const;
    bool hasClass(const QString &c) const { return m_classes.contains(c); }
    void addAttr(const QString &name, const QString &value);

    // All matching descendants in document order, or just the first one (or null).
    QList<const HtmlNode *> select(const QString &css) const;
    const HtmlNode *first(const QString &css) const;
    // The first match that isn't inside a `stop` element below this one (a comment's own
    // parts, not its replies').
    const HtmlNode *firstOutside(const QString &css, const QString &stop) const;
    bool matches(const QString &css) const;

    QString allText() const; // as written
    QString cleanText() const; // white space collapsed

private:
    QList<QPair<QString, QString>> m_attrs;
    QStringList m_classes;
};

std::unique_ptr<HtmlNode> parseHtml(const QString &html);

QString escapeHtml(const QString &text);
// href resolved against base, or "" if it isn't an http(s) address.
QString absoluteUrl(const QString &base, const QString &href);

// Post and comment bodies as a small, safe HTML subset for the PDF writer. Links and images
// become absolute; every <img> becomes <img src="img:N">, where N indexes page->imageUrls.
QString safeHtml(const QString &html, const QString &baseUrl, PostPage *page);
QString safeHtml(const HtmlNode *element, const QString &baseUrl, PostPage *page);

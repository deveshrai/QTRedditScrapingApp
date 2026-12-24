// Lays out one post as a PDF.
//
// The post's safe HTML becomes simple blocks (text, image, rule), which are paginated and
// drawn: title, metadata, link, images, post text (with code, tables, quotes and lists), then
// the comment tree with coloured thread lines and an OP tag, and a header and footer (date,
// title, address, n/N).
#pragma once

#include "model.h"

class QIODevice;

class PdfRenderer
{
public:
    explicit PdfRenderer(const PostPage &page) : m_page(page) { }

    // Makes the bundled PDF fonts available. Call once, from the main thread.
    static void loadFonts();

    bool write(QIODevice *out, const QString &paper, bool headerFooter) const;
    QString plainText() const; // the document's text, one block per line (for tests)

private:
    const PostPage &m_page;
};

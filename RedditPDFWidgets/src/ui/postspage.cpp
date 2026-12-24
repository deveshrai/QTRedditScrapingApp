#include "appcontroller.h"
#include "pages.h"
#include "sourceform.h"

#include <QHBoxLayout>
#include <QPainter>
#include <QResizeEvent>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;

// What a ticked or hovered row looks like, here and on the Starred and History pages.
void drawRowBackground(QPainter *p, const QRect &rect, bool picked, bool hovered, bool focused)
{
    const Theme &t = theme();
    p->setRenderHint(QPainter::Antialiasing);
    QColor fill = picked ? t.accent : t.hover;
    if (picked)
        fill.setAlphaF(0.10f);
    p->setPen(focused ? QPen(t.accent, 2) : QPen(Qt::NoPen));
    p->setBrush(picked || hovered ? QBrush(fill) : QBrush(Qt::NoBrush));
    if (picked || hovered || focused)
        p->drawRoundedRect(QRectF(rect).adjusted(1, 1, -1, -1), 8, 8);
    p->fillRect(QRect(rect.left(), rect.bottom(), rect.width(), 1), t.border);
}

// PostRow ----------------------------------------------------------------------------------------

PostRow::PostRow(bool heading, QWidget *parent) : QCheckBox(parent), m_heading(heading)
{
    QSizePolicy policy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    policy.setHeightForWidth(true);
    setSizePolicy(policy);
    if (heading) {
        m_rank = u"#"_s;
        m_title = tr("Title");
        m_score = tr("Score");
        m_comments = tr("Comments");
        m_author = tr("Author");
        m_table = true;
        setEnabled(false);
        setAccessibleName(tr("Column titles"));
    } else {
        setCursor(Qt::PointingHandCursor);
    }
}

void PostRow::setPost(const RowModel::Row &post)
{
    const QString title = (post.at(5).toBool() ? u"📌 "_s : QString()) + post.at(1).toString();
    const QString rank = post.at(0).toString(), score = post.at(2).toString(), comments = post.at(3).toString(), author = post.at(4).toString();
    setChecked(post.at(6).toBool());
    if (title == m_title && rank == m_rank && score == m_score && comments == m_comments && author == m_author)
        return;
    m_title = title;
    m_rank = rank;
    m_score = score;
    m_comments = comments;
    m_author = author;
    setAccessibleName(post.at(1).toString());
    updateGeometry();
    update();
}

void PostRow::setTable(bool table)
{
    if (table == m_table)
        return;
    m_table = table;
    updateGeometry();
    update();
}

constexpr int kCardText = 40; // where a card's text starts

QStringList PostRow::cardLines(int width) const
{
    return wrapText(m_title, font(), width - kCardText - 6, 3);
}

int PostRow::heightForWidth(int width) const
{
    if (m_heading)
        return 32;
    return m_table ? 48 : qMax(kCheckHeight, wrappedHeight(cardLines(width).size(), font()) + 4 + wrappedHeight(1, appFont(kSmallFont)) + 20);
}

void PostRow::paintEvent(QPaintEvent *)
{
    const Theme &t = theme();
    QPainter p(this);
    drawRowBackground(&p, rect(), isChecked(), !m_heading && (isHovered(this) || isDown()), showsFocus(this));

    if (!m_table) {
        const QFont small = appFont(kSmallFont);
        const QStringList lines = cardLines(width());
        const int title = wrappedHeight(lines.size(), font()), room = width() - kCardText - 6;
        const int top = (height() - title - 4 - wrappedHeight(1, small)) / 2;
        drawTick(&p, QRectF(8, top + (wrappedHeight(1, font()) - 20) / 2.0, 20, 20), isChecked() ? Tick::On : Tick::Off, false);
        p.setPen(t.text);
        drawLines(&p, {kCardText, top, room, title}, lines);
        p.setFont(small);
        p.setPen(t.muted);
        const QString meta = tr("#%1 · %2 %3 · %4 %5 · u/%6")
                                 .arg(m_rank, m_score, m_score == u"1" ? tr("point") : tr("points"), m_comments,
                                      m_comments == u"1" ? tr("comment") : tr("comments"), m_author);
        drawLines(&p, {kCardText, top + title + 4, room, 20}, {p.fontMetrics().elidedText(meta, Qt::ElideRight, room)});
        return;
    }

    if (!m_heading)
        drawTick(&p, QRectF(8, (height() - 20) / 2.0, 20, 20), isChecked() ? Tick::On : Tick::Off, false);
    p.setFont(m_heading ? appFont(kSmallFont, QFont::DemiBold) : font());
    const auto cell = [&](int x, int cellWidth, const QString &text, Qt::Alignment alignment, const QColor &ink) {
        p.setPen(ink);
        p.drawText(QRect(x, 0, cellWidth, height()), int(alignment | Qt::AlignVCenter) | Qt::TextSingleLine,
                   p.fontMetrics().elidedText(text, Qt::ElideRight, cellWidth));
    };
    // From the right: author, comments, score; the title gets the rest.
    int right = width() - 8;
    cell(right - 126, 126, m_author, Qt::AlignLeft, t.muted);
    right -= 126 + 12;
    cell(right - 78, 78, m_comments, Qt::AlignRight, t.muted);
    right -= 78 + 12;
    cell(right - 64, 64, m_score, Qt::AlignRight, t.muted);
    right -= 64 + 12;
    cell(48, 30, m_rank, Qt::AlignRight, t.muted);
    cell(90, right - 90, m_title, Qt::AlignLeft, m_heading ? t.muted : t.text);
}

// ActionBar --------------------------------------------------------------------------------------

ActionBar::ActionBar(QWidget *parent) : Panel(parent), m_row(new QHBoxLayout(this))
{
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    m_row->setSpacing(6);
    m_row->setContentsMargins(12, 7, 12, 7);
}

void ActionBar::resizeEvent(QResizeEvent *event)
{
    const int margin = ScrollPage::marginFor(event->size().width());
    m_row->setContentsMargins(margin, 7, margin, 7);
    Panel::resizeEvent(event);
}

// PostsPage --------------------------------------------------------------------------------------

PostsPage::PostsPage(AppController *app, QWidget *parent)
    : QWidget(parent), m_app(app), m_page(new ScrollPage(0)), m_count(new ComboBox({u"25"_s, u"50"_s, u"100"_s, u"200"_s})),
      m_load(new Button(tr("Load posts"), nullptr, true)), m_invert(new Button(tr("Invert"))),
      m_save(new Button({}, Icons::pdf, true)),
      m_empty(new EmptyState(Icons::posts, tr("No posts loaded"),
                             tr("Enter a subreddit and press Load posts, then tick the ones to save as PDFs."))),
      m_heading(new PostRow(true)), m_list(new QVBoxLayout), m_actions(new ActionBar), m_all(new CheckBox)
{
    auto column = new QVBoxLayout(this);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(0);
    column->addWidget(m_page, 1);
    column->addWidget(m_actions);

    auto form = new SourceForm(app);
    form->addField(new Labeled(tr("How many"), m_count), 90);
    m_load->setObjectName("loadButton"_L1);
    m_load->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_load->setMinimumWidth(m_load->sizeHint().width());
    form->addField(m_load, 110);
    m_page->column()->addWidget(form);
    m_page->column()->addWidget(m_empty);
    m_page->column()->addLayout(m_list);
    m_list->setSpacing(0);
    m_list->addWidget(m_heading);

    m_actions->row()->addWidget(m_all);
    m_actions->row()->addWidget(m_invert);
    m_actions->row()->addStretch();
    m_actions->row()->addWidget(m_save);

    connect(form, &SourceForm::submitted, app, &AppController::loadPosts);
    connect(m_load, &Button::clicked, app, &AppController::loadPosts);
    connect(m_count, &ComboBox::picked, app, [app](const QString &count) { app->form()->setProperty("loadCount", count.toInt()); });
    connect(m_all, &CheckBox::clicked, app, [app] { app->selectAll(app->selectedCount() != app->posts()->count()); });
    connect(m_invert, &Button::clicked, app, &AppController::invertSelection);
    connect(m_save, &Button::clicked, app, &AppController::downloadSelected);
    connect(app->posts(), &RowModel::dataChanged, this, &PostsPage::syncPosts);
    connect(app->posts(), &RowModel::modelReset, this, [this] {
        syncPosts();
        m_page->scrollToTop();
    });
    connect(app, &AppController::stateChanged, this, &PostsPage::syncState);
    connect(app, &AppController::formChanged, this, &PostsPage::syncState);
    syncPosts();
    syncState();
}

void PostsPage::syncPosts()
{
    const QList<RowModel::Row> &posts = m_app->posts()->rows();
    if (posts.size() != m_rows.size())
        setUpdatesEnabled(false);
    while (m_rows.size() > posts.size())
        m_rows.takeLast()->deleteLater();
    while (m_rows.size() < posts.size()) {
        auto row = new PostRow;
        row->setTable(m_table);
        connect(row, &PostRow::clicked, m_app, [this, index = int(m_rows.size())] { m_app->togglePost(index); });
        m_list->addWidget(row);
        m_rows.append(row);
    }
    for (int i = 0; i < posts.size(); ++i)
        m_rows.at(i)->setPost(posts.at(i));
    m_empty->setVisible(posts.isEmpty());
    m_heading->setVisible(m_table && !posts.isEmpty());
    m_actions->setVisible(!posts.isEmpty());
    setUpdatesEnabled(true);
}

void PostsPage::syncState()
{
    const int selected = m_app->selectedCount(), count = m_app->posts()->count();
    m_count->setValue(QString::number(m_app->form()->loadCount));
    m_load->setEnabled(!m_app->busy());
    m_empty->setTitle(m_app->busy() ? tr("Loading…") : tr("No posts loaded"));
    m_all->setText(tr("%1 of %2").arg(selected).arg(count));
    m_all->setChecked(count > 0 && selected == count);
    m_all->setPartly(selected > 0);
    m_save->setText((width() < 640 ? tr("Save %1") : tr("Save %1 as PDF")).arg(selected));
    m_save->setEnabled(!m_app->busy() && selected > 0);
}

void PostsPage::resizeEvent(QResizeEvent *event)
{
    const int width = event->size().width();
    if (const bool table = width >= 760; table != m_table) { // a table needs room
        m_table = table;
        for (PostRow *row : std::as_const(m_rows))
            row->setTable(table);
        m_heading->setVisible(table && !m_rows.isEmpty());
    }
    m_invert->setVisible(width >= 340);
    syncState();
    QWidget::resizeEvent(event);
}

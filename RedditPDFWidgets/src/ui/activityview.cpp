#include "activityview.h"
#include "appcontroller.h"

#include <QEvent>
#include <QHelpEvent>
#include <QListView>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPlainTextEdit>
#include <QScrollBar>
#include <QStyledItemDelegate>
#include <QToolTip>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;

constexpr int kFileHeight = 56;

static QString pathAt(const QModelIndex &index) { return index.data(Qt::UserRole + 2).toString(); }
static QString revealText(const AppController *app) { return app->mobile() ? ActivityView::tr("Share") : ActivityView::tr("Show in folder"); }
// The round button at the end of a file's row.
static QRect revealRect(const QRect &row)
{
    return QRect(row.right() - kIconButton + 1, row.top() + (row.height() - kIconButton) / 2, kIconButton, kIconButton);
}

class FileDelegate : public QStyledItemDelegate
{
public:
    FileDelegate(const AppController *app, QListView *view) : QStyledItemDelegate(view), m_app(app), m_view(view) { }

    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const override { return {100, kFileHeight}; }

    void paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        const Theme &t = theme();
        const QRect row = option.rect, reveal = revealRect(row);
        const bool hover = !kTouch && option.state & QStyle::State_MouseOver;
        const bool focus = option.state & QStyle::State_HasFocus && showsFocus(m_view);
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        if (hover || focus) {
            p->setPen(focus ? QPen(t.accent, 2) : QPen(Qt::NoPen));
            p->setBrush(hover ? QBrush(t.hover) : QBrush(Qt::NoBrush));
            p->drawRoundedRect(QRectF(row).adjusted(1, 1, -1, -1), kRadius, kRadius);
        }
        drawIcon(p, Icons::pdf, QRectF(row.left() + 6, row.center().y() - 10, 22, 22), t.accent);
        if (hover && reveal.contains(m_view->viewport()->mapFromGlobal(QCursor::pos()))) {
            p->setPen(Qt::NoPen);
            p->setBrush(t.hover);
            p->drawEllipse(reveal);
        }
        drawIcon(p, m_app->mobile() ? Icons::share : Icons::folder, QRectF(reveal).marginsRemoved(QMarginsF(1, 1, 1, 1) * ((kIconButton - 21) / 2.0)), t.muted);

        const int left = row.left() + 38, room = reveal.left() - 10 - left;
        p->setFont(appFont(kFontSize));
        p->setPen(t.text);
        p->drawText(QRect(left, row.top() + 7, room, 21), Qt::AlignVCenter | Qt::TextSingleLine,
                    p->fontMetrics().elidedText(index.data(Qt::UserRole).toString(), Qt::ElideMiddle, room));
        p->setFont(appFont(kSmallFont));
        p->setPen(t.muted);
        p->drawText(QRect(left, row.top() + 29, room, 18), Qt::AlignVCenter | Qt::TextSingleLine,
                    p->fontMetrics().elidedText(index.data(Qt::UserRole + 1).toString(), Qt::ElideMiddle, room));
        p->restore();
    }

    bool helpEvent(QHelpEvent *event, QAbstractItemView *view, const QStyleOptionViewItem &option, const QModelIndex &index) override
    {
        if (event->type() != QEvent::ToolTip || !index.isValid())
            return false;
        QToolTip::showText(event->globalPos(), revealRect(option.rect).contains(event->pos()) ? revealText(m_app) : index.data(Qt::UserRole).toString(), view);
        return true;
    }

private:
    const AppController *m_app;
    QListView *m_view;
};

// The log's box.
class LogFrame : public QWidget
{
protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(theme().border);
        p.setBrush(theme().background);
        p.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), kRadius, kRadius);
    }
};

ActivityView::ActivityView(AppController *app, QWidget *parent)
    : QWidget(parent), m_app(app), m_nothing(muted(new WrapLabel)), m_files(new QListView), m_log(new QPlainTextEdit)
{
    auto column = new QVBoxLayout(this);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(10);
    column->addWidget(styled(new QLabel(tr("Saved files")), kFontSize, QFont::DemiBold));
    column->addWidget(m_nothing);
    column->addWidget(m_files, 3);
    column->addSpacing(4);
    column->addWidget(styled(new QLabel(tr("Log")), kFontSize, QFont::DemiBold));
    auto frame = new LogFrame;
    auto inside = new QVBoxLayout(frame);
    inside->setContentsMargins(6, 6, 6, 6);
    inside->addWidget(m_log);
    column->addWidget(frame, 2);

    m_files->setModel(app->saved());
    m_files->setItemDelegate(new FileDelegate(app, m_files));
    m_files->setUniformItemSizes(true);
    m_files->setMouseTracking(true);
    m_files->setSelectionMode(QAbstractItemView::NoSelection);
    m_files->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_files->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_files->setAccessibleName(tr("Saved files"));
    m_files->setContextMenuPolicy(Qt::CustomContextMenu);
    m_files->installEventFilter(this);
    connect(m_files, &QListView::clicked, this, [this](const QModelIndex &index) {
        if (revealRect(m_files->visualRect(index)).contains(m_files->viewport()->mapFromGlobal(QCursor::pos())))
            m_app->revealFile(pathAt(index));
        else
            m_app->openFile(pathAt(index));
    });
    connect(m_files, &QWidget::customContextMenuRequested, this, &ActivityView::openMenu);

    m_log->setReadOnly(true);
    m_log->setFont(appFont(12));
    m_log->setPlaceholderText(tr("The log appears here."));
    m_log->setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    m_log->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_log->setAccessibleName(tr("Log"));
    m_log->setTabChangesFocus(true);
    if (kTouch)
        m_log->setTextInteractionFlags(Qt::NoTextInteraction);

    for (QAbstractScrollArea *area : std::initializer_list<QAbstractScrollArea *>{m_files, m_log}) {
        area->setFrameShape(QFrame::NoFrame);
        area->setMinimumHeight(40);
        area->viewport()->setAutoFillBackground(false); // the surface under it shows
        QPalette clear;
        clear.setColor(QPalette::Base, Qt::transparent);
        area->setPalette(clear);
        enableFingerScroll(area);
    }

    connect(app->log(), &RowModel::rowsInserted, this, [this](const QModelIndex &, int first, int last) { addLines(first, last); });
    connect(app->log(), &RowModel::modelReset, this, &ActivityView::refillLog);
    connect(app, &AppController::stateChanged, this, &ActivityView::sync);
    connect(app, &AppController::formChanged, this, &ActivityView::sync);
    m_log->setMaximumBlockCount(2000);
    refillLog();
    sync();
}

void ActivityView::sync()
{
    const bool any = m_app->saved()->count() > 0;
    m_nothing->setText(tr("Nothing saved yet. PDFs go to %1.").arg(m_app->outLabel()));
    m_nothing->setVisible(!any);
    m_files->setVisible(any);
}

// Follows the newest line, unless someone scrolled up to read: appendPlainText does that by itself.
void ActivityView::addLines(int first, int last)
{
    for (int i = first; i <= last; ++i) {
        const QString line = m_app->log()->rows().at(i).first().toString();
        QTextCharFormat format;
        format.setForeground(line.startsWith("ERROR"_L1) || line.startsWith(u'✘') ? theme().danger : theme().muted);
        m_log->setCurrentCharFormat(format);
        m_log->appendPlainText(line);
    }
}

void ActivityView::refillLog()
{
    m_log->clear();
    addLines(0, m_app->log()->count() - 1);
}

void ActivityView::changeEvent(QEvent *event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::PaletteChange) // the lines have their own colours
        refillLog();
}

// Enter opens the file the keyboard is on.
bool ActivityView::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::KeyPress && m_files->currentIndex().isValid()) {
        const int key = static_cast<QKeyEvent *>(event)->key();
        if (key == Qt::Key_Return || key == Qt::Key_Enter || key == Qt::Key_Space) {
            m_app->openFile(pathAt(m_files->currentIndex()));
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void ActivityView::openMenu(const QPoint &pos)
{
    QModelIndex index = m_files->indexAt(pos);
    if (!index.isValid())
        index = m_files->currentIndex(); // the keyboard's menu key
    if (!index.isValid())
        return;
    const QString path = pathAt(index);
    auto menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->addAction(tr("Open"), m_app, [this, path] { m_app->openFile(path); });
    menu->addAction(revealText(m_app), m_app, [this, path] { m_app->revealFile(path); });
    menu->popup(m_files->viewport()->mapToGlobal(pos));
}

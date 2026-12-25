#include "appcontroller.h"
#include "pages.h"

#include <QFileDialog>
#include <QHBoxLayout>
#include <QMouseEvent>
#include <QPainter>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;

void drawRowBackground(QPainter *p, const QRect &rect, bool picked, bool hovered, bool focused); // postspage.cpp

// One request. A click anywhere but on its buttons ticks it.
class RequestRow : public QWidget
{
public:
    RequestRow(AppController *app, bool starredPage, int index, const std::function<void()> &edited)
        : m_tick(new CheckBox), m_label(new WrapLabel), m_star(new IconButton)
    {
        setAttribute(Qt::WA_Hover);
        setCursor(Qt::PointingHandCursor);
        auto row = new QHBoxLayout(this);
        row->setContentsMargins(0, 8, 0, 8);
        row->setSpacing(0);
        auto edit = new IconButton(Icons::edit, RequestsPage::tr("Edit on the Batch page"));
        row->addWidget(m_tick);
        row->addSpacing(4);
        row->addWidget(m_label, 1);
        row->addWidget(m_star);
        row->addWidget(edit);
        m_label->setAttribute(Qt::WA_TransparentForMouseEvents);
        connect(m_tick, &CheckBox::clicked, app, [=] { app->toggleRequest(starredPage, index); });
        connect(m_star, &IconButton::clicked, app, [=] { app->toggleStar(starredPage, index); });
        connect(edit, &IconButton::clicked, app, [=] {
            app->editRequest(starredPage, index);
            edited();
        });
        if (!starredPage) {
            auto remove = new IconButton(Icons::close, RequestsPage::tr("Remove"));
            row->addWidget(remove);
            connect(remove, &IconButton::clicked, app, [=] { app->forgetRequest(index); });
        }
    }

    void setRequest(const RowModel::Row &request)
    {
        m_label->setText(request.at(0).toString());
        m_tick->setAccessibleName(request.at(0).toString());
        m_tick->setChecked(request.at(1).toBool());
        const bool starred = request.at(2).toBool();
        m_star->setLook(starred ? Icons::star : Icons::starOutline, starred ? RequestsPage::tr("Remove star") : RequestsPage::tr("Star"));
        m_star->setAccented(starred);
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        drawRowBackground(&p, rect(), m_tick->isChecked(), isHovered(this), false);
    }
    void mousePressEvent(QMouseEvent *event) override { event->accept(); }
    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton && rect().contains(event->position().toPoint()))
            m_tick->click();
    }

private:
    CheckBox *m_tick;
    WrapLabel *m_label;
    IconButton *m_star;
};

RequestsPage::RequestsPage(AppController *app, bool starred, QWidget *parent)
    : QWidget(parent), m_app(app), m_starred(starred),
      m_empty(starred ? new EmptyState(Icons::star, tr("Nothing starred yet"), tr("Press the star on a request in History, or Star on the Batch page."))
                      : new EmptyState(Icons::history, tr("No history yet"), tr("Batch downloads you run appear here."))),
      m_list(new QVBoxLayout), m_actions(new ActionBar), m_run(new Button({}, Icons::play, true))
{
    auto page = new ScrollPage(0);
    auto column = new QVBoxLayout(this);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(0);
    column->addWidget(page, 1);
    column->addWidget(m_actions);

    // The hint, with the buttons beside it or, on a phone, under it.
    auto top = new QBoxLayout(QBoxLayout::LeftToRight);
    top->setSpacing(8);
    auto hint = muted(new WrapLabel(starred ? tr("Requests you keep. Tick any, here or in History, and run them together.")
                                               : tr("Your last 20 batch requests, newest first.")), kFontSize);
    hint->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    top->addWidget(hint);
    auto buttons = new QHBoxLayout;
    buttons->setSpacing(8);
    if (starred) {
        m_import = new Button(tr("Import"));
        m_export = new Button(tr("Export"));
        buttons->addWidget(m_import);
        buttons->addWidget(m_export);
        connect(m_import, &Button::clicked, this, &RequestsPage::importStarred);
        connect(m_export, &Button::clicked, this, &RequestsPage::exportStarred);
    } else {
        m_clear = new Button(tr("Clear history"));
        buttons->addWidget(m_clear);
        connect(m_clear, &Button::clicked, app, &AppController::clearHistory);
    }
    top->addLayout(buttons);
    connect(page, &ScrollPage::columnResized, this, [top, buttons](int width) {
        const bool phone = width < 616;
        top->setDirection(phone ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
        top->setAlignment(buttons, phone ? Qt::AlignLeft : Qt::AlignVCenter);
    });
    page->column()->addLayout(top);
    page->column()->addWidget(m_empty);
    page->column()->addLayout(m_list);
    m_list->setSpacing(0);

    auto untick = new Button(tr("Untick all"));
    m_actions->row()->addWidget(untick);
    m_actions->row()->addStretch();
    m_actions->row()->addWidget(m_run);
    connect(untick, &Button::clicked, app, &AppController::clearPicked);
    connect(m_run, &Button::clicked, app, &AppController::runPicked);

    connect(app, &AppController::stateChanged, this, &RequestsPage::sync); // also sent after the lists change
    sync();
}

void RequestsPage::sync()
{
    const QList<RowModel::Row> &requests = (m_starred ? m_app->starred() : m_app->history())->rows();
    while (m_rows.size() > requests.size()) {
        RequestRow *row = m_rows.takeLast();
        row->hide();
        row->deleteLater(); // it may be the one whose button got us here
    }
    while (m_rows.size() < requests.size()) {
        auto row = new RequestRow(m_app, m_starred, int(m_rows.size()), [this] { emit editing(); });
        m_list->addWidget(row);
        m_rows.append(row);
    }
    for (int i = 0; i < requests.size(); ++i)
        m_rows.at(i)->setRequest(requests.at(i));

    m_empty->setVisible(requests.isEmpty());
    if (m_export)
        m_export->setEnabled(!requests.isEmpty());
    if (m_clear)
        m_clear->setVisible(!requests.isEmpty());
    const int picked = m_app->pickedCount();
    m_actions->setVisible(picked > 0);
    m_run->setText(picked == 1 ? tr("Run 1 request") : tr("Run %1 requests").arg(picked));
    m_run->setEnabled(!m_app->busy());
}

void RequestsPage::importStarred()
{
    auto dialog = new QFileDialog(window(), tr("Import starred"));
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setFileMode(QFileDialog::ExistingFile);
    if (!m_app->mobile())
        dialog->setNameFilter(tr("JSON files (*.json)"));
    // Once: on Android the dialog sends this twice, and the second time nothing is new.
    connect(dialog, &QFileDialog::urlSelected, m_app, &AppController::importStarred, Qt::SingleShotConnection);
    dialog->open();
}

void RequestsPage::exportStarred()
{
    if (m_app->mobile()) {
        m_app->shareStarred();
        return;
    }
    auto dialog = new QFileDialog(window(), tr("Export starred"));
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setAcceptMode(QFileDialog::AcceptSave);
    dialog->setNameFilter(tr("JSON files (*.json)"));
    dialog->setDefaultSuffix("json"_L1);
    dialog->selectFile("reddit-pdf-starred.json"_L1);
    connect(dialog, &QFileDialog::urlSelected, m_app, &AppController::exportStarred, Qt::SingleShotConnection);
    dialog->open();
}

#include "mainwindow.h"
#include "ui_mainwindow.h"

#include "activityview.h"
#include "appcontroller.h"
#include "overlays.h"
#include "pages.h"
#include "settingspage.h"
#include "statusstrip.h"

#include <QGuiApplication>
#include <QInputMethod>
#include <QKeyEvent>
#include <QPainter>
#include <QScreen>
#include <QStyleHints>
#include <QTimer>
#include <QWindow>

using namespace Qt::StringLiterals;

MainWindow::MainWindow(AppController *app, QWidget *parent)
    : QMainWindow(parent)
    , ui(new Ui::MainWindow)
    , m_app(app)
    , m_recent(new QTimer(this))
{
    ui->setupUi(this);
    // A layout keeps its window as wide as what's in it now. A phone that is folded or turned goes
    // from a wide window to a narrow one at once, so here the window's size decides.
    layout()->setSizeConstraint(QLayout::SetNoConstraint);
    if (kTouch)
        // On phones and tablets the app draws behind the system bars and keeps clear of them itself.
        setWindowFlags(windowFlags() | Qt::ExpandedClientAreaHint | Qt::NoTitleBarBackgroundHint);
    else
        setMinimumSize(320, 420);

    ui->rail->setLine(Qt::RightEdge);
    ui->topBar->setLine(Qt::BottomEdge);
    ui->activityPane->setLine(Qt::LeftEdge);
    ui->topBar->setFixedHeight(56);
    ui->bottomBar->setFixedHeight(64);
    ui->activityPane->setFixedWidth(340);
    ui->railScroll->viewport()->setAutoFillBackground(false);
    ui->railContent->setAutoFillBackground(false);
    ui->railScroll->setFocusPolicy(Qt::NoFocus);
    enableFingerScroll(ui->railScroll);
    const QIcon icon(u":/assets/images/app-icon.png"_s);
    ui->railIcon->setPixmap(icon.pixmap(QSize(38, 38), devicePixelRatio()));
    ui->railIcon->setFixedSize(38, 38);
    ui->topIcon->setPixmap(icon.pixmap(QSize(32, 32), devicePixelRatio()));
    ui->topIcon->setFixedSize(32, 32);
    styled(ui->appTitle, kTitleFont, QFont::Bold);
    styled(ui->pageTitle, 19, QFont::Bold);
    muted(ui->appSubtitle);

    // The pages, in the order of the enum. Settings has its place in the title bar on a phone.
    auto starred = new RequestsPage(app, true), history = new RequestsPage(app, false);
    const struct { const char *icon; QString name; QWidget *page; } pages[] = {
        {Icons::posts, tr("Posts"), new PostsPage(app)}, {Icons::batch, tr("Batch"), new BatchPage(app)},
        {Icons::link, tr("Link"), new LinkPage(app)},    {Icons::star, tr("Starred"), starred},
        {Icons::history, tr("History"), history},        {Icons::settings, tr("Settings"), new SettingsPage(app)},
    };
    for (const auto &[pageIcon, name, page] : pages) {
        const int index = int(m_railItems.size());
        page->setAccessibleName(name);
        auto item = new NavItem(pageIcon, name);
        ui->railItems->addWidget(item);
        m_railItems.append(item);
        connect(item, &NavItem::clicked, this, [this, index] { showPage(index); });
        if (index == Settings)
            break;
        item = new NavItem(pageIcon, name);
        ui->bottomRow->addWidget(item, 1);
        m_barItems.append(item);
        connect(item, &NavItem::clicked, this, [this, index] { showPage(index); });
    }
    // After the buttons, so that Tab goes from the pages' buttons to the page, then to what's around it.
    for (const auto &entry : pages)
        ui->pages->addWidget(entry.page);
    m_status = new StatusStrip(app);
    ui->grid->addWidget(m_status, 2, 1);
    ui->activityColumn->addWidget(new ActivityView(app));
    for (RequestsPage *page : {starred, history})
        connect(page, &RequestsPage::editing, this, [this] { showPage(Batch); });
    ui->activityButton->setLook(Icons::activity, tr("Activity"));
    ui->settingsButton->setLook(Icons::settings, tr("Settings"));
    connect(ui->settingsButton, &IconButton::clicked, this, [this] { showPage(Settings); });

    // The log and the saved files where there's no room beside the page: the whole window on a phone.
    m_activity = new Sheet(this, [this](const QRect &area, const QWidget *) {
        const QMargins bars = contentsMargins();
        m_activity->panel()->layout()->setContentsMargins(QMargins(16, 8, 16, 16) + (m_compact ? bars : QMargins()));
        if (m_compact)
            return area;
        const QRect inside = area.marginsRemoved(bars);
        const QSize size(qMin(720, inside.width() - 48), qMin(680, inside.height() - 48));
        return QRect(inside.center() - QPoint(size.width() / 2, size.height() / 2), size);
    });
    m_activity->setObjectName("activity"_L1);
    auto sheetColumn = new QVBoxLayout(m_activity->panel());
    sheetColumn->setSpacing(6);
    auto sheetTop = new QHBoxLayout;
    auto closeButton = new IconButton(Icons::close, tr("Close"));
    sheetTop->addWidget(styled(new ElideLabel(tr("Activity")), 19, QFont::Bold), 1);
    sheetTop->addWidget(closeButton);
    sheetColumn->addLayout(sheetTop);
    sheetColumn->addWidget(new ActivityView(app));
    connect(closeButton, &IconButton::clicked, m_activity, &Sheet::close);
    connect(ui->activityButton, &IconButton::clicked, m_activity, &Sheet::open);
    connect(m_status, &StatusStrip::activityRequested, m_activity, &Sheet::open);

    m_error = new ErrorSheet(this);
    connect(app, &AppController::errorOccurred, m_error, &ErrorSheet::show);
    m_toast = new Toast(this);
    connect(app, &AppController::notice, m_toast, &Toast::show);
    ui->pages->installEventFilter(this); // the confirmation shows over the page

    m_recent->setSingleShot(true);
    m_recent->setInterval(6000);
    connect(m_recent, &QTimer::timeout, this, &MainWindow::syncStatus);
    connect(app, &AppController::stateChanged, this, [this, wasBusy = false]() mutable {
        if (wasBusy && !m_app->busy())
            m_recent->start();
        wasBusy = m_app->busy();
        syncStatus();
    });

    const auto look = [app] { applyTheme(app->form()->theme); };
    connect(app, &AppController::formChanged, this, look);
    connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, this, look);
    if (kTouch)
        connect(QGuiApplication::inputMethod(), &QInputMethod::visibleChanged, this, &MainWindow::syncKeyboard);
#ifdef Q_OS_ANDROID
    connect(screen(), &QScreen::availableGeometryChanged, this, &MainWindow::fitWindow);
#endif

    ui->centralwidget->setFocusPolicy(Qt::ClickFocus);
    showPage(Posts);
    arrange();
    ui->centralwidget->setFocus(); // no field at the start: it would bring up a phone's keyboard
}

MainWindow::~MainWindow()
{
    delete ui;
}

int MainWindow::page() const { return ui->pages->currentIndex(); }

void MainWindow::showPage(int page)
{
    // The stack would put the focus into the new page's first field, and a phone would bring up its
    // keyboard for it.
    QWidget *focus = focusWidget();
    const bool inPage = !focus || ui->pages->isAncestorOf(focus);
    ui->pages->setCurrentIndex(page);
    (inPage ? ui->centralwidget : focus)->setFocus(Qt::OtherFocusReason);
    for (int i = 0; i < m_railItems.size(); ++i)
        m_railItems.at(i)->setChecked(i == page);
    for (int i = 0; i < m_barItems.size(); ++i)
        m_barItems.at(i)->setChecked(i == page);
    ui->settingsButton->setAccented(page == Settings);
    ui->pageTitle->setText(page == Posts ? u"Reddit → PDF"_s : m_railItems.at(page)->text());
}

void MainWindow::arrange()
{
    m_compact = width() < 600;
    const bool sidebar = width() >= 1000, beside = width() >= 1280 && height() >= 560;
    ui->topBar->setVisible(m_compact);
    ui->bottomBar->setVisible(m_compact && !m_keyboard);
    ui->rail->setVisible(!m_compact);
    ui->rail->setFixedWidth(sidebar ? 216 : 84);
    ui->railTitles->setVisible(sidebar);
    const int margin = sidebar ? 16 : 12, side = sidebar ? 10 : 6;
    ui->railColumn->setContentsMargins(0, 0, 0, 8);
    ui->railHeaderRow->setContentsMargins(sidebar ? margin : 0, margin, sidebar ? margin : 0, margin);
    ui->railItems->setContentsMargins(side, 0, side, 0);
    for (NavItem *item : std::as_const(m_railItems))
        item->setWide(sidebar);
    ui->activityPane->setVisible(beside);
    m_status->setActivityButton(!beside && !m_compact);
    if (beside)
        m_activity->close();
    syncStatus();
}

// On a phone only while working and shortly after.
void MainWindow::syncStatus()
{
    m_status->setVisible(!m_keyboard && (!m_compact || m_app->busy() || m_recent->isActive()));
}

// The on-screen keyboard is part of the window's safe area, so the page ends above it by itself.
// The bars at the bottom make room for the page then.
void MainWindow::syncKeyboard()
{
    const bool shown = QGuiApplication::inputMethod()->isVisible();
    if (shown == m_keyboard)
        return;
    m_keyboard = shown;
    arrange();
}

// In a window with a title bar (DeX, desktop windows), Android puts the app below that bar. Qt makes a
// window that draws behind the system bars as high as the two together, so its lower end was cut off.
// The screen's available geometry is the part the app really has.
void MainWindow::fitWindow()
{
    // Later: Qt is still busy with the new size, and sets its own after telling about the screen's.
    QTimer::singleShot(0, this, [this] {
        const QRect room = screen()->availableGeometry();
        if (windowHandle() && !room.isEmpty() && windowHandle()->geometry() != room)
            windowHandle()->setGeometry(room);
    });
}

void MainWindow::resizeEvent(QResizeEvent *event)
{
    arrange();
#ifdef Q_OS_ANDROID
    fitWindow();
#endif
    QMainWindow::resizeEvent(event);
}

// The bars' colour goes on under the system's own bars.
void MainWindow::paintEvent(QPaintEvent *event)
{
    QMainWindow::paintEvent(event);
    if (!kTouch)
        return;
    QPainter p(this);
    const QColor surface = theme().surface;
    const auto placeOf = [this](const QWidget *widget) { return QRect(widget->mapTo(this, QPoint()), widget->size()); };
    if (m_compact)
        p.fillRect(0, 0, width(), placeOf(ui->topBar).top(), surface);
    const QRect pages = placeOf(ui->pages);
    if (const int bottom = placeOf(ui->centralwidget).bottom() + 1 - ui->centralwidget->contentsMargins().bottom(); bottom < height())
        p.fillRect(0, bottom, width(), height() - bottom, surface);
    if (!ui->rail->isHidden()) {
        p.fillRect(0, 0, pages.left(), height(), surface);
        p.fillRect(pages.left() - 1, 0, 1, height(), theme().border);
    }
    if (!ui->activityPane->isHidden())
        p.fillRect(pages.right() + 1, 0, width() - pages.right() - 1, height(), surface);
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == ui->pages && (event->type() == QEvent::Resize || event->type() == QEvent::Move))
        QTimer::singleShot(0, this, [this] { m_toast->setArea(QRect(ui->pages->mapTo(this, QPoint()), ui->pages->size())); });
    return QMainWindow::eventFilter(watched, event);
}

// Android's back button: from any page to the first one, then out of the app. Sheets close
// themselves.
void MainWindow::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Back && page() != Posts)
        showPage(Posts);
    else
        QMainWindow::keyPressEvent(event);
}

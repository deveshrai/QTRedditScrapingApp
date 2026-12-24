#include "overlays.h"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QTimer>
#include <QVBoxLayout>
#include <QVariantAnimation>

using namespace Qt::StringLiterals;

// Sheet ------------------------------------------------------------------------------------------

class SheetPanel : public QWidget
{
public:
    using QWidget::QWidget;

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        if (width() == parentWidget()->width()) { // the whole window, on a phone
            p.fillRect(rect(), theme().surface);
            return;
        }
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(theme().border);
        p.setBrush(theme().surface);
        p.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 18, 18);
    }
};

Sheet::Sheet(QWidget *window, const std::function<QRect(const QRect &, const QWidget *)> &place)
    : QWidget(window), m_place(place), m_panel(new SheetPanel(this))
{
    hide();
    setFocusPolicy(Qt::StrongFocus);
    window->installEventFilter(this);
    // place() decides about the system's bars, not the layout.
    m_panel->setAttribute(Qt::WA_ContentsMarginsRespectsSafeArea, false);
}

void Sheet::open()
{
    if (m_open)
        return;
    m_open = true;
    m_focusBefore = window()->focusWidget();
    setGeometry(parentWidget()->rect());
    raise();
    QWidget::show();
    arrange();
    setFocus(Qt::PopupFocusReason);
}

void Sheet::close()
{
    if (!m_open)
        return;
    m_open = false;
    hide();
    // Back to where the keyboard was, but not into a field: that would bring up a phone's keyboard.
    if (!kTouch && m_focusBefore && parentWidget()->isAncestorOf(m_focusBefore) && m_focusBefore->isVisible())
        m_focusBefore->setFocus(Qt::PopupFocusReason);
}

void Sheet::arrange()
{
    m_panel->setGeometry(m_place(rect(), m_panel));
}

bool Sheet::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == parentWidget() && event->type() == QEvent::Resize)
        setGeometry(parentWidget()->rect());
    else if (watched == parentWidget() && event->type() == QEvent::ContentsRectChange && m_open)
        arrange();
    return QWidget::eventFilter(watched, event);
}

void Sheet::resizeEvent(QResizeEvent *) { arrange(); }
void Sheet::showEvent(QShowEvent *) { arrange(); }

// Tab stays inside.
bool Sheet::focusNextPrevChild(bool next)
{
    QList<QWidget *> stops;
    const QList<QWidget *> children = m_panel->findChildren<QWidget *>();
    for (QWidget *child : children)
        if (child->isVisible() && child->isEnabled() && (child->focusPolicy() & Qt::TabFocus))
            stops.append(child);
    if (stops.isEmpty())
        return false;
    const qsizetype at = stops.indexOf(focusWidget()), count = stops.size();
    const qsizetype to = at < 0 ? (next ? 0 : count - 1) : (at + (next ? 1 : count - 1)) % count;
    stops.at(to)->setFocus(next ? Qt::TabFocusReason : Qt::BacktabFocusReason);
    return true;
}

void Sheet::paintEvent(QPaintEvent *)
{
    QPainter(this).fillRect(rect(), QColor(0, 0, 0, 128));
}

void Sheet::mousePressEvent(QMouseEvent *event) { event->accept(); }

void Sheet::mouseReleaseEvent(QMouseEvent *event)
{
    if (!m_panel->geometry().contains(event->position().toPoint()))
        close();
}

void Sheet::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Escape || event->key() == Qt::Key_Back)
        close();
    event->accept(); // the window under it gets no keys
}

// ErrorSheet -------------------------------------------------------------------------------------

static QRect placeError(const QRect &window, const QWidget *panel)
{
    const QRect area = window.marginsRemoved(panel->window()->contentsMargins());
    const int width = qMin(480, area.width() - 32);
    const auto page = panel->findChild<QScrollArea *>();
    const int text = page->widget()->heightForWidth(width - 40);
    const int height = qMin(text + 142 + kControlHeight - 40, area.height() - 48);
    return {area.x() + (area.width() - width) / 2, area.y() + (area.height() - height) / 2, width, height};
}

ErrorSheet::ErrorSheet(QWidget *window)
    : Sheet(window, placeError), m_message(new WrapLabel), m_ok(new Button(tr("OK"), nullptr, true))
{
    auto column = new QVBoxLayout(panel());
    column->setContentsMargins(20, 20, 16, 16);
    column->setSpacing(12);
    column->addWidget(styled(new ElideLabel(tr("That didn't work")), 18, QFont::Bold));
    auto scroll = new QScrollArea;
    scroll->setWidget(m_message);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setFocusPolicy(Qt::NoFocus);
    scroll->viewport()->setAutoFillBackground(false);
    m_message->setAutoFillBackground(false);
    enableFingerScroll(scroll);
    column->addWidget(scroll, 1);
    column->addWidget(m_ok, 0, Qt::AlignRight);
    connect(m_ok, &Button::clicked, this, &Sheet::close);
}

void ErrorSheet::show(const QString &message)
{
    m_message->setText(message);
    if (isOpen())
        close();
    open();
    m_ok->setFocus(Qt::PopupFocusReason);
    m_ok->setDefault(true);
}

// Toast ------------------------------------------------------------------------------------------

Toast::Toast(QWidget *window) : QWidget(window), m_timer(new QTimer(this)), m_fade(new QVariantAnimation(this))
{
    hide();
    setAttribute(Qt::WA_TransparentForMouseEvents);
    m_timer->setSingleShot(true);
    m_timer->setInterval(3500);
    m_fade->setDuration(kAnimation);
    connect(m_fade, &QVariantAnimation::valueChanged, this, [this](const QVariant &opacity) {
        m_opacity = opacity.toReal();
        update();
    });
    connect(m_fade, &QVariantAnimation::finished, this, [this] { setVisible(m_opacity > 0); });
    connect(m_timer, &QTimer::timeout, this, [this] {
        m_fade->setStartValue(m_opacity);
        m_fade->setEndValue(0.0);
        m_fade->start();
    });
}

void Toast::show(const QString &text)
{
    m_text = text;
    setAccessibleName(text);
    arrange();
    raise();
    QWidget::show();
    m_fade->stop();
    m_fade->setStartValue(m_opacity);
    m_fade->setEndValue(1.0);
    m_fade->start();
    m_timer->start();
}

void Toast::setArea(const QRect &area)
{
    m_area = area;
    if (isVisible())
        arrange();
}

void Toast::arrange()
{
    const int natural = fontMetrics().horizontalAdvance(m_text) + 2, room = m_area.width() - 68;
    const int width = qMin(natural, room);
    const int height = wrappedHeight(wrapText(m_text, font(), width).size(), font());
    setGeometry(m_area.x() + (m_area.width() - width - 36) / 2, m_area.bottom() - 72 - height - 22, width + 36, height + 22);
}

void Toast::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setOpacity(m_opacity);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(theme().dark ? 0xe6e9ef : 0x252b36));
    p.drawRoundedRect(rect(), 12, 12);
    p.setPen(QColor(theme().dark ? 0x161a21 : 0xffffff));
    drawLines(&p, rect().adjusted(18, 11, -18, -11), wrapText(m_text, font(), width() - 36), Qt::AlignHCenter);
}

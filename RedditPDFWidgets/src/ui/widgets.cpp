#include "widgets.h"

#include <QAbstractItemView>
#include <QEvent>
#include <QLineEdit>
#include <QPainter>
#include <QScrollBar>
#include <QStyleOption>
#include <QStyledItemDelegate>
#include <QTextLayout>
#include <QTimer>
#include <QVBoxLayout>
#include <QVariantAnimation>
#include <QWheelEvent>

using namespace Qt::StringLiterals;

static void roundedRect(QPainter *p, const QRectF &rect, qreal radius, const QBrush &fill, const QColor &line = {}, qreal width = 0)
{
    p->setRenderHint(QPainter::Antialiasing);
    p->setPen(width > 0 ? QPen(line, width) : QPen(Qt::NoPen));
    p->setBrush(fill);
    const qreal in = width / 2;
    p->drawRoundedRect(rect.adjusted(in, in, -in, -in), radius - in, radius - in);
}

// Text -------------------------------------------------------------------------------------------

QStringList wrapText(const QString &text, const QFont &font, int width, int maxLines)
{
    QStringList lines;
    QTextOption option;
    option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    const QStringList paragraphs = text.split(u'\n');
    for (const QString &paragraph : paragraphs) {
        QTextLayout layout(paragraph, font);
        layout.setTextOption(option);
        layout.beginLayout();
        for (QTextLine line = layout.createLine(); line.isValid(); line = layout.createLine()) {
            line.setLineWidth(qMax(1, width));
            if (maxLines && lines.size() == maxLines - 1) {
                lines << QFontMetrics(font).elidedText(paragraph.mid(line.textStart()), Qt::ElideRight, width);
                layout.endLayout();
                return lines;
            }
            lines << paragraph.mid(line.textStart(), line.textLength()).trimmed();
        }
        layout.endLayout();
    }
    return lines;
}

static int lineStep(const QFont &font) { return qRound(QFontMetricsF(font).height() * 1.12); }

int wrappedHeight(qsizetype lines, const QFont &font)
{
    return int(lines) * lineStep(font);
}

void drawLines(QPainter *p, const QRect &rect, const QStringList &lines, Qt::Alignment alignment)
{
    const int step = lineStep(p->font());
    QRect r(rect.x(), rect.y(), rect.width(), step);
    for (const QString &line : lines) {
        p->drawText(r, int(alignment | Qt::AlignVCenter) | Qt::TextSingleLine | Qt::TextDontClip, line);
        r.translate(0, step);
    }
}

QSize ElideLabel::minimumSizeHint() const
{
    return {fontMetrics().averageCharWidth() * 3, QLabel::minimumSizeHint().height()};
}

void ElideLabel::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setPen(palette().color(foregroundRole()));
    const QRect r = contentsRect();
    p.drawText(r, int(alignment()) | Qt::TextSingleLine, fontMetrics().elidedText(text(), Qt::ElideRight, r.width()));
}

WrapLabel::WrapLabel(const QString &text, QWidget *parent) : QLabel(text, parent)
{
    setTextFormat(Qt::PlainText);
    setWordWrap(true); // this also tells layouts that the height follows the width
}

int WrapLabel::heightForWidth(int width) const
{
    return wrappedHeight(wrapText(text(), font(), width).size(), font());
}

QSize WrapLabel::sizeHint() const
{
    const int width = qMin(QFontMetrics(font()).size(0, text()).width() + 2, 420);
    return {width, heightForWidth(width)};
}

QSize WrapLabel::minimumSizeHint() const { return {60, wrappedHeight(1, font())}; }

void WrapLabel::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setPen(palette().color(foregroundRole()));
    const QStringList lines = wrapText(text(), font(), width());
    const int height = wrappedHeight(lines.size(), font());
    drawLines(&p, {0, (this->height() - height) / 2, width(), height}, lines, alignment() & Qt::AlignHorizontal_Mask);
}

// Buttons ----------------------------------------------------------------------------------------

Button::Button(const QString &text, const char *icon, bool primary, QWidget *parent)
    : QPushButton(text, parent), m_icon(icon), m_primary(primary)
{
    setFont(appFont(kFontSize, QFont::Medium));
    setCursor(Qt::PointingHandCursor);
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    setAttribute(Qt::WA_Hover);
    setAutoDefault(false);
}

QSize Button::sizeHint() const
{
    const int width = fontMetrics().horizontalAdvance(text()) + 1 + (m_icon ? 14 + 19 + 8 : 18) + 18;
    return {qMax(64, width), kControlHeight};
}

QSize Button::minimumSizeHint() const { return {qMin(64, sizeHint().width()), kControlHeight}; }

void Button::paintEvent(QPaintEvent *)
{
    const Theme &t = theme();
    QPainter p(this);
    const bool active = isDown() || isHovered(this), focus = showsFocus(this);
    const qreal border = focus ? 2 : m_primary ? 0 : 1;
    const QBrush fill = !m_primary ? (active ? QBrush(t.hover) : QBrush(Qt::NoBrush))
                                   : QBrush(!isEnabled() ? t.border : active ? t.accentPressed : t.accent);
    roundedRect(&p, rect(), height() / 2.0, fill, focus ? (m_primary ? t.text : t.accent) : t.fieldBorder, border);

    const QColor ink = !isEnabled() ? t.disabled : m_primary ? t.accentInk : t.accent;
    const int icon = m_icon ? 19 + 8 : 0;
    const int room = width() - (m_icon ? 28 : 24) - icon;
    const QString shown = fontMetrics().elidedText(text(), Qt::ElideRight, room);
    const int textWidth = fontMetrics().horizontalAdvance(shown);
    int x = (width() - icon - textWidth) / 2;
    if (m_icon) {
        drawIcon(&p, m_icon, QRectF(x, (height() - 19) / 2.0, 19, 19), ink);
        x += icon;
    }
    p.setPen(ink);
    p.drawText(QRect(x, 0, textWidth + 2, height()), Qt::AlignVCenter | Qt::AlignLeft | Qt::TextSingleLine, shown);
}

IconButton::IconButton(QWidget *parent) : QToolButton(parent)
{
    setCursor(Qt::PointingHandCursor);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    setFocusPolicy(Qt::StrongFocus);
}

IconButton::IconButton(const char *icon, const QString &text, QWidget *parent) : IconButton(parent)
{
    setLook(icon, text);
}

void IconButton::setLook(const char *icon, const QString &text)
{
    m_icon = icon;
    setText(text);
    setAccessibleName(text);
    setToolTip(kTouch ? QString() : text);
    update();
}

void IconButton::setAccented(bool accented)
{
    m_accented = accented;
    update();
}

void IconButton::paintEvent(QPaintEvent *)
{
    const Theme &t = theme();
    QPainter p(this);
    const bool focus = showsFocus(this);
    if (isDown() || isHovered(this) || focus)
        roundedRect(&p, rect(), width() / 2.0, isDown() || isHovered(this) ? QBrush(t.hover) : QBrush(Qt::NoBrush), t.accent, focus ? 2 : 0);
    if (m_icon)
        drawIcon(&p, m_icon, QRectF((width() - 21) / 2.0, (height() - 21) / 2.0, 21, 21),
                 !isEnabled() ? t.disabled : m_accented ? t.accent : t.muted);
}

NavItem::NavItem(const char *icon, const QString &text, QWidget *parent) : QToolButton(parent), m_icon(icon)
{
    setText(text);
    setAccessibleName(text);
    setToolTip({});
    setCheckable(true);
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::StrongFocus);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

void NavItem::setWide(bool wide)
{
    m_wide = wide;
    updateGeometry();
    update();
}

QSize NavItem::sizeHint() const { return m_wide ? QSize(160, 44) : QSize(64, 58); }

void NavItem::paintEvent(QPaintEvent *)
{
    const Theme &t = theme();
    QPainter p(this);
    const bool current = isChecked(), hover = isHovered(this) || isDown(), focus = showsFocus(this);
    if (m_wide) {
        roundedRect(&p, rect(), kRadius, current ? QBrush(t.soft) : hover ? QBrush(t.hover) : QBrush(Qt::NoBrush), t.accent, focus ? 2 : 0);
        drawIcon(&p, m_icon, QRectF(14, (height() - 22) / 2.0, 22, 22), current ? t.softInk : t.muted);
        p.setFont(appFont(kFontSize, current ? QFont::DemiBold : QFont::Medium));
        p.setPen(current ? t.softInk : t.text);
        const QRect r(48, 0, width() - 56, height());
        p.drawText(r, Qt::AlignVCenter | Qt::TextSingleLine, p.fontMetrics().elidedText(text(), Qt::ElideRight, r.width()));
        return;
    }
    if (focus)
        roundedRect(&p, rect(), kRadius, Qt::NoBrush, t.accent, 2);
    const QRectF pill((width() - 54) / 2.0, 5, 54, 30);
    if (current || hover)
        roundedRect(&p, pill, 15, current ? t.soft : t.hover);
    drawIcon(&p, m_icon, QRectF(pill.center() - QPointF(11, 11), QSizeF(22, 22)), current ? t.accent : t.muted);
    p.setFont(appFont(11, current ? QFont::DemiBold : QFont::Medium));
    p.setPen(current ? t.accent : t.muted);
    p.drawText(QRect(0, 38, width(), 16), Qt::AlignCenter | Qt::TextSingleLine, p.fontMetrics().elidedText(text(), Qt::ElideRight, width() - 2));
}

// Choices ----------------------------------------------------------------------------------------

void drawTick(QPainter *p, const QRectF &box, Tick tick, bool focus)
{
    const Theme &t = theme();
    const bool on = tick != Tick::Off;
    roundedRect(p, box, 5, on ? QBrush(t.accent) : QBrush(Qt::NoBrush), on || focus ? t.accent : t.fieldBorder, 2);
    if (on)
        drawIcon(p, tick == Tick::On ? Icons::check : Icons::dash, box.adjusted(2, 2, -2, -2), t.accentInk);
}

static QSize choiceSize(const QAbstractButton *button)
{
    const QString text = button->text();
    return {36 + (text.isEmpty() ? 0 : 11 + button->fontMetrics().horizontalAdvance(text)), kCheckHeight};
}

static void drawChoiceText(QPainter *p, const QAbstractButton *button)
{
    p->setPen(theme().text);
    p->drawText(button->rect().adjusted(38, 0, 0, 0), Qt::AlignVCenter | Qt::TextSingleLine, button->text());
}

CheckBox::CheckBox(const QString &text, QWidget *parent) : QCheckBox(text, parent)
{
    setCursor(Qt::PointingHandCursor);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
}

void CheckBox::setPartly(bool partly)
{
    m_partly = partly;
    update();
}

QSize CheckBox::sizeHint() const { return choiceSize(this); }

void CheckBox::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    drawTick(&p, QRectF(8, (height() - 20) / 2.0, 20, 20), isChecked() ? Tick::On : m_partly ? Tick::Partly : Tick::Off, showsFocus(this));
    drawChoiceText(&p, this);
}

RadioButton::RadioButton(const QString &text, QWidget *parent) : QRadioButton(text, parent)
{
    setCursor(Qt::PointingHandCursor);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
}

QSize RadioButton::sizeHint() const { return choiceSize(this); }

void RadioButton::paintEvent(QPaintEvent *)
{
    const Theme &t = theme();
    QPainter p(this);
    const QRectF box(8, (height() - 20) / 2.0, 20, 20);
    roundedRect(&p, box, 10, Qt::NoBrush, isChecked() || showsFocus(this) ? t.accent : t.fieldBorder, 2);
    if (isChecked())
        roundedRect(&p, box.adjusted(5, 5, -5, -5), 5, t.accent);
    drawChoiceText(&p, this);
}

constexpr int kSwitchWidth = 46;

SwitchRow::SwitchRow(const QString &text, const QString &hint, QWidget *parent)
    : QCheckBox(text, parent), m_hint(hint), m_slide(new QVariantAnimation(this))
{
    setCursor(Qt::PointingHandCursor);
    setAccessibleDescription(hint);
    QSizePolicy policy(QSizePolicy::Preferred, QSizePolicy::Preferred);
    policy.setHeightForWidth(true);
    setSizePolicy(policy);
    m_slide->setDuration(kAnimation);
    m_slide->setEasingCurve(QEasingCurve::OutCubic);
    connect(m_slide, &QVariantAnimation::valueChanged, this, [this](const QVariant &at) {
        m_at = at.toReal();
        update();
    });
    connect(this, &QCheckBox::toggled, this, &SwitchRow::slide);
}

void SwitchRow::checkStateSet() // also when signals are blocked
{
    QCheckBox::checkStateSet();
    slide();
}

void SwitchRow::slide()
{
    const qreal to = isChecked() ? 1 : 0;
    m_slide->stop();
    if (isVisible() && m_at != to) {
        m_slide->setStartValue(m_at);
        m_slide->setEndValue(to);
        m_slide->start();
    } else {
        m_at = to;
        update();
    }
}

int SwitchRow::heightForWidth(int width) const
{
    const int room = width - kSwitchWidth - 16;
    const QFont small = appFont(kSmallFont);
    return qMax(kTouch ? 48 : 40, wrappedHeight(wrapText(text(), font(), room).size(), font())
                    + (m_hint.isEmpty() ? 0 : 1 + wrappedHeight(wrapText(m_hint, small, room).size(), small)));
}

QSize SwitchRow::sizeHint() const { return {360, heightForWidth(360)}; }
QSize SwitchRow::minimumSizeHint() const { return {160, 40}; }

void SwitchRow::paintEvent(QPaintEvent *)
{
    const Theme &t = theme();
    QPainter p(this);
    const int room = width() - kSwitchWidth - 16;
    const QFont small = appFont(kSmallFont);
    const QStringList caption = wrapText(text(), font(), room);
    const QStringList hint = m_hint.isEmpty() ? QStringList() : wrapText(m_hint, small, room);
    const int captionHeight = wrappedHeight(caption.size(), font()), hintHeight = wrappedHeight(hint.size(), small);
    const int top = (height() - captionHeight - hintHeight) / 2;
    p.setPen(t.text);
    drawLines(&p, {0, top, room, captionHeight}, caption);
    p.setFont(small);
    p.setPen(t.muted);
    drawLines(&p, {0, top + captionHeight + 1, room, hintHeight}, hint);

    const QRectF track(width() - kSwitchWidth, (height() - 26) / 2.0, kSwitchWidth, 26);
    const bool focus = showsFocus(this), on = isChecked();
    roundedRect(&p, track, 13, on ? t.accent : t.border, focus ? t.text : on ? t.accent : t.fieldBorder, focus ? 2 : 1);
    roundedRect(&p, QRectF(track.x() + 4 + m_at * (kSwitchWidth - 26), track.y() + 4, 18, 18), 9, on ? t.accentInk : t.muted);
}

// The rows of an open drop-down: as high as the field, with the current choice in the accent colour.
class ChoiceDelegate : public QStyledItemDelegate
{
public:
    explicit ChoiceDelegate(ComboBox *box) : QStyledItemDelegate(box), m_box(box) { }
    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const override { return {80, kControlHeight}; }
    void paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        const Theme &t = theme();
        const QString text = index.data().toString();
        const bool current = text == m_box->value();
        p->save();
        p->fillRect(option.rect, t.surface);
        if (option.state & (QStyle::State_Selected | QStyle::State_MouseOver))
            roundedRect(p, option.rect, 7, t.hover);
        p->setFont(appFont(m_box->font().pixelSize(), current ? QFont::DemiBold : QFont::Normal));
        p->setPen(current ? t.accent : t.text);
        const QRect r = option.rect.adjusted(12, 0, -8, 0);
        p->drawText(r, Qt::AlignVCenter | Qt::TextSingleLine, p->fontMetrics().elidedText(text, Qt::ElideRight, r.width()));
        p->restore();
    }

private:
    ComboBox *m_box;
};

ComboBox::ComboBox(const QStringList &choices, QWidget *parent) : QComboBox(parent)
{
    setFont(appFont(kTouch ? 16 : kFontSize));
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setMaxVisibleItems(8);
    setItemDelegate(new ChoiceDelegate(this));
    // Round corners for the list. Now, because changing a window's flags while it opens hides it.
    QWidget *popup = view()->parentWidget();
    popup->setWindowFlags(popup->windowFlags() | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint);
    popup->setAttribute(Qt::WA_TranslucentBackground);
    view()->installEventFilter(this);
    setChoices(choices);
    connect(this, &QComboBox::activated, this, [this](int index) { emit picked(itemText(index)); });
}

void ComboBox::setChoices(const QStringList &choices)
{
    if (choices == m_choices)
        return;
    m_choices = choices;
    clear();
    addItems(choices);
    setCurrentIndex(int(choices.indexOf(m_value)));
}

void ComboBox::setValue(const QString &value)
{
    m_value = value;
    setCurrentIndex(int(m_choices.indexOf(value)));
    update();
}

void ComboBox::initStyleOption(QStyleOptionComboBox *option) const
{
    QComboBox::initStyleOption(option);
    option->currentText = m_value;
}

void ComboBox::wheelEvent(QWheelEvent *event) { event->ignore(); }

// A finger opens the list when it lets go: pressing may be the start of scrolling the page, and the
// release of the same tap could close a list that is only just opening.
void ComboBox::mousePressEvent(QMouseEvent *event)
{
    if (!kTouch)
        QComboBox::mousePressEvent(event);
}

void ComboBox::mouseReleaseEvent(QMouseEvent *event)
{
    if (!kTouch)
        QComboBox::mouseReleaseEvent(event);
    else if (event->button() == Qt::LeftButton && rect().contains(event->position().toPoint()))
        showPopup();
}

// Android's back button closes an open list, not the app.
bool ComboBox::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::KeyPress && static_cast<QKeyEvent *>(event)->key() == Qt::Key_Back) {
        event->accept();
        hidePopup();
        return true;
    }
    return QComboBox::eventFilter(watched, event);
}

void showValue(QLineEdit *field, const QString &value)
{
    if (field->text() != value)
        field->setText(value);
}

// Containers -------------------------------------------------------------------------------------

void Panel::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), theme().surface);
    const QRect line = m_edge == Qt::TopEdge ? QRect(0, 0, width(), 1)
        : m_edge == Qt::BottomEdge           ? QRect(0, height() - 1, width(), 1)
        : m_edge == Qt::LeftEdge             ? QRect(0, 0, 1, height())
                                             : QRect(width() - 1, 0, 1, height());
    p.fillRect(line, theme().border);
}

Card::Card(const QString &title, QWidget *parent) : QWidget(parent), m_column(new QVBoxLayout(this))
{
    m_column->setContentsMargins(16, 16, 16, 16);
    m_column->setSpacing(14);
    if (!title.isEmpty())
        m_column->addWidget(styled(new WrapLabel(title), kTitleFont, QFont::DemiBold));
}

void Card::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    roundedRect(&p, rect(), 14, theme().surface, theme().border, 1);
}

Labeled::Labeled(const QString &label, QWidget *field, QWidget *parent) : QWidget(parent)
{
    auto column = new QVBoxLayout(this);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(5);
    auto caption = muted(new ElideLabel(label));
    caption->setFont(appFont(kSmallFont, QFont::Medium));
    column->addWidget(caption);
    column->addWidget(field);
    field->setAccessibleName(label);
}

void FlowLayout::add(std::initializer_list<QWidget *> widgets)
{
    for (QWidget *widget : widgets)
        addWidget(widget);
}

int FlowLayout::arrange(const QRect &rect, bool apply) const
{
    // Lines first, so that what is less high than its line sits in the middle of it.
    int y = rect.y();
    for (qsizetype i = 0; i < m_items.size();) {
        int x = 0, height = 0;
        QList<std::pair<QLayoutItem *, QRect>> line;
        for (; i < m_items.size(); ++i) {
            QLayoutItem *item = m_items.at(i);
            if (item->isEmpty()) // hidden
                continue;
            const QSize size(qMin(item->sizeHint().width(), rect.width()), item->sizeHint().height());
            if (x > 0 && x + size.width() > rect.width())
                break;
            line.append({item, QRect(QPoint(rect.x() + x, y), size)});
            x += size.width() + spacing();
            height = qMax(height, size.height());
        }
        if (line.isEmpty())
            break;
        if (apply)
            for (const auto &[item, place] : std::as_const(line))
                item->setGeometry(place.translated(0, (height - place.height()) / 2));
        y += height + spacing();
    }
    return qMax(0, y - rect.y() - spacing());
}

QSize FlowLayout::sizeHint() const
{
    int width = 0, height = 0;
    for (const QLayoutItem *item : m_items) {
        if (item->isEmpty())
            continue;
        width += item->sizeHint().width() + (width ? spacing() : 0);
        height = qMax(height, item->sizeHint().height());
    }
    return {width, height};
}

QSize FlowLayout::minimumSize() const
{
    QSize size;
    for (const QLayoutItem *item : m_items)
        size = size.expandedTo(item->minimumSize());
    return size;
}

void FlowLayout::setGeometry(const QRect &rect)
{
    QLayout::setGeometry(rect);
    arrange(rect, true);
}

EmptyState::EmptyState(const char *icon, const QString &title, const QString &text, QWidget *parent)
    : QWidget(parent), m_icon(icon), m_title(new WrapLabel(title))
{
    auto column = new QVBoxLayout(this);
    column->setContentsMargins(0, 68, 0, 0); // the icon is drawn there
    column->setSpacing(6);
    m_title->setAlignment(Qt::AlignCenter);
    column->addWidget(styled(m_title, kTitleFont, QFont::DemiBold));
    auto body = muted(new WrapLabel(text), kFontSize);
    body->setAlignment(Qt::AlignCenter);
    body->setMaximumWidth(420);
    auto row = new QHBoxLayout;
    row->addStretch();
    row->addWidget(body, 1000);
    row->addStretch();
    column->addLayout(row);
}

void EmptyState::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    const QRectF circle((width() - 56) / 2.0, 0, 56, 56);
    roundedRect(&p, circle, 28, theme().soft);
    drawIcon(&p, m_icon, circle.adjusted(15, 15, -15, -15), theme().softInk);
}

ScrollPage::ScrollPage(int maximumWidth, QWidget *parent)
    : QScrollArea(parent), m_column(new QVBoxLayout), m_maximumWidth(maximumWidth)
{
    auto content = new QWidget;
    m_margins = new QVBoxLayout(content);
    m_margins->addLayout(m_column);
    m_margins->addStretch(); // a short page stays at the top
    m_margins->setSpacing(0);
    m_column->setSpacing(14);
    setWidget(content);
    setWidgetResizable(true);
    setFrameShape(QFrame::NoFrame);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setFocusPolicy(Qt::NoFocus);
    verticalScrollBar()->setSingleStep(24);
    enableFingerScroll(this);
}

void ScrollPage::scrollToTop() { verticalScrollBar()->setValue(0); }

void ScrollPage::resizeEvent(QResizeEvent *event)
{
    const int margin = marginFor(width()), room = width() - 2 * margin;
    const int column = m_maximumWidth ? qMin(room, m_maximumWidth) : room;
    const int side = (width() - column) / 2; // the scroll bar lies in the right margin
    m_margins->setContentsMargins(side, margin, qMax(0, viewport()->width() - column - side), margin);
    emit columnResized(column);
    QScrollArea::resizeEvent(event);
    // Keeps the field being typed in above the on-screen keyboard.
    if (event->size().height() < event->oldSize().height())
        QTimer::singleShot(0, this, [this] {
            if (QWidget *focus = focusWidget(); focus && widget()->isAncestorOf(focus) && focus->hasFocus())
                ensureWidgetVisible(focus, 0, 28);
        });
}

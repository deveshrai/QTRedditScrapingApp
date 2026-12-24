#include "theme.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QComboBox>
#include <QFontDatabase>
#include <QHash>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QProxyStyle>
#include <QScroller>
#include <QStyleHints>
#include <QStyleOption>

using namespace Qt::StringLiterals;

// Colours ----------------------------------------------------------------------------------------

static const Theme kLight{
    false,
    0x2f6beb, 0x2358d8, 0xffffff, 0xdce8ff, 0x12306e, 0xba1a1a,
    0xf5f7fb, 0xffffff, 0xffffff, QColor(16, 24, 40, 13), 0xdfe4ec, 0xb8c0cc,
    0x161a21, 0x5a6473, 0x9aa3b0,
};
static const Theme kDark{
    true,
    0x8ab4ff, 0xa9c7ff, 0x0a2672, 0x1e3a78, 0xdce8ff, 0xffb4ab,
    0x0e1116, 0x171b22, 0x1d222b, QColor(255, 255, 255, 20), 0x2b323d, 0x4a5361,
    0xe6e9ef, 0x9ba5b4, 0x626b79,
};
static const Theme *current = &kLight;

const Theme &theme() { return *current; }

void applyTheme(const QString &choice)
{
    // The system then draws its own parts (title bar, status bar, file dialogs) to match.
    QStyleHints *hints = QGuiApplication::styleHints();
    const Qt::ColorScheme wanted = choice == "Dark"_L1 ? Qt::ColorScheme::Dark
        : choice == "Light"_L1                         ? Qt::ColorScheme::Light
                                                       : Qt::ColorScheme::Unknown;
    static Qt::ColorScheme asked = Qt::ColorScheme::Unknown;
    if (wanted != asked) {
        asked = wanted; // first: setting it calls back here
        hints->setColorScheme(wanted);
    }
    const bool dark = wanted == Qt::ColorScheme::Unknown ? hints->colorScheme() == Qt::ColorScheme::Dark
                                                         : wanted == Qt::ColorScheme::Dark;
    current = dark ? &kDark : &kLight;

    const Theme &t = *current;
    QPalette p;
    const std::pair<QPalette::ColorRole, QColor> roles[] = {
        {QPalette::Window, t.background},      {QPalette::WindowText, t.text},
        {QPalette::Base, t.field},             {QPalette::AlternateBase, t.background},
        {QPalette::Text, t.text},              {QPalette::Button, t.surface},
        {QPalette::ButtonText, t.text},        {QPalette::Highlight, t.accent},
        {QPalette::HighlightedText, t.accentInk}, {QPalette::Accent, t.accent},
        {QPalette::Link, t.accent},            {QPalette::PlaceholderText, t.disabled},
        {QPalette::BrightText, t.danger},      {QPalette::Light, t.surface},
        {QPalette::Midlight, t.border},        {QPalette::Mid, t.fieldBorder},
        {QPalette::Dark, t.muted},             {QPalette::Shadow, t.dark ? QColor(Qt::black) : t.fieldBorder},
        {QPalette::ToolTipBase, t.surface},    {QPalette::ToolTipText, t.text},
    };
    for (const auto &[role, color] : roles)
        p.setColor(role, color);
    for (const auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText})
        p.setColor(QPalette::Disabled, role, t.disabled);
    if (p != QApplication::palette())
        QApplication::setPalette(p);
}

// Fonts ------------------------------------------------------------------------------------------

QFont appFont(int pixelSize, QFont::Weight weight)
{
    QFont font(u"Inter"_s);
    font.setPixelSize(pixelSize);
    font.setWeight(weight);
    return font;
}

// Icons ------------------------------------------------------------------------------------------

// Reads the SVG path commands the icons use: M L H V C S Z, absolute and relative.
static QPainterPath parsePath(const char *s)
{
    QPainterPath path;
    path.setFillRule(Qt::WindingFill);
    QPointF at, control;
    char command = 0;
    const auto number = [&s] {
        while (*s == ' ' || *s == ',')
            ++s;
        const char *start = s;
        if (*s == '-')
            ++s;
        for (bool dot = false; (*s >= '0' && *s <= '9') || (*s == '.' && !dot); ++s)
            dot = dot || *s == '.';
        return QByteArray(start, s - start).toDouble();
    };
    while (*s) {
        if (*s == ' ' || *s == ',') {
            ++s;
            continue;
        }
        if ((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z'))
            command = *s++;
        const bool relative = command >= 'a';
        const QPointF base = relative ? at : QPointF();
        const auto point = [&] {
            const double x = number();
            return base + QPointF(x, number());
        };
        QPointF next = at, nextControl;
        bool curve = false;
        switch (command & ~0x20) {
        case 'M':
            path.moveTo(next = point());
            command = relative ? 'l' : 'L'; // more pairs are lines
            break;
        case 'L':
            path.lineTo(next = point());
            break;
        case 'H':
            next.setX(base.x() + number());
            path.lineTo(next);
            break;
        case 'V':
            next.setY(base.y() + number());
            path.lineTo(next);
            break;
        case 'C':
        case 'S': {
            const QPointF first = (command & ~0x20) == 'C' ? point() : control;
            const QPointF second = point();
            next = point();
            path.cubicTo(first, second, next);
            nextControl = 2 * next - second;
            curve = true;
            break;
        }
        case 'Z':
            path.closeSubpath();
            next = path.currentPosition();
            break;
        default:
            return path;
        }
        at = next;
        control = curve ? nextControl : at;
    }
    return path;
}

void drawIcon(QPainter *painter, const char *icon, const QRectF &rect, const QColor &color)
{
    static QHash<const char *, QPainterPath> paths;
    auto path = paths.constFind(icon);
    if (path == paths.cend())
        path = paths.insert(icon, parsePath(icon));
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    painter->translate(rect.topLeft());
    painter->scale(rect.width() / 24, rect.height() / 24);
    painter->fillPath(*path, color);
    painter->restore();
}

// State ------------------------------------------------------------------------------------------

bool showsFocus(const QWidget *widget)
{
    return widget->hasFocus() && widget->window()->testAttribute(Qt::WA_KeyboardFocusChange);
}

bool isHovered(const QWidget *widget)
{
    return !kTouch && widget->isEnabled() && widget->underMouse();
}

// Finger scrolling ---------------------------------------------------------------------------------

// QScroller scrolls by finger, but its gesture would take a mouse's drags for a finger's as well:
// it is on only while a finger is what presses. A window hears of a press before its widgets.
class FingerScroll : public QObject
{
public:
    FingerScroll() : QObject(qApp) { qApp->installEventFilter(this); }

    void add(QAbstractScrollArea *area)
    {
        QScroller *scroller = QScroller::scroller(area->viewport());
        QScrollerProperties p = scroller->scrollerProperties();
        // Qt draws the space past the ends as an empty strip: stop there instead.
        p.setScrollMetric(QScrollerProperties::VerticalOvershootPolicy, QScrollerProperties::OvershootAlwaysOff);
        p.setScrollMetric(QScrollerProperties::HorizontalOvershootPolicy, QScrollerProperties::OvershootAlwaysOff);
        scroller->setScrollerProperties(p);
        m_areas.append(area);
        connect(area, &QObject::destroyed, this, [this, area] { m_areas.removeOne(area); });
        apply(area);
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (event->type() == QEvent::MouseButtonPress && watched->isWindowType()) {
            const bool finger = static_cast<QMouseEvent *>(event)->source() != Qt::MouseEventNotSynthesized;
            if (finger != m_finger) {
                m_finger = finger;
                for (QAbstractScrollArea *area : std::as_const(m_areas))
                    apply(area);
            }
        }
        return false;
    }

private:
    void apply(QAbstractScrollArea *area) const
    {
        if (m_finger)
            QScroller::grabGesture(area->viewport(), QScroller::LeftMouseButtonGesture);
        else
            QScroller::ungrabGesture(area->viewport());
    }

    QList<QAbstractScrollArea *> m_areas;
    bool m_finger = false;
};

void enableFingerScroll(QAbstractScrollArea *area)
{
    static auto scroll = new FingerScroll;
    scroll->add(area);
}

// Style ------------------------------------------------------------------------------------------

// Fusion, with the app's text fields, drop-downs and scroll bars.
class AppStyle : public QProxyStyle
{
public:
    AppStyle() : QProxyStyle(u"Fusion"_s) { }

    void polish(QWidget *widget) override
    {
        QProxyStyle::polish(widget);
        if (auto field = qobject_cast<QLineEdit *>(widget); field && !qobject_cast<QComboBox *>(field->parentWidget())) {
            field->setTextMargins(9, 0, 9, 0);
            field->setAttribute(Qt::WA_Hover);
        } else if (qobject_cast<QComboBox *>(widget)) {
            widget->setAttribute(Qt::WA_Hover);
        } else if (widget->inherits("QComboBoxPrivateContainer")) { // round corners for the list
            widget->setWindowFlag(Qt::FramelessWindowHint);
            widget->setWindowFlag(Qt::NoDropShadowWindowHint);
            widget->setAttribute(Qt::WA_TranslucentBackground);
        }
    }
    using QProxyStyle::polish;

    int styleHint(StyleHint hint, const QStyleOption *option, const QWidget *widget, QStyleHintReturn *data) const override
    {
        switch (hint) {
        case SH_ComboBox_Popup: // a list under the field, not a menu over it
            return 0;
        case SH_ComboBox_PopupFrameStyle:
            return QFrame::StyledPanel | QFrame::Plain;
        case SH_ScrollBar_Transient:
            return 0;
        default:
            return QProxyStyle::styleHint(hint, option, widget, data);
        }
    }

    int pixelMetric(PixelMetric metric, const QStyleOption *option, const QWidget *widget) const override
    {
        switch (metric) {
        case PM_ScrollBarExtent:
            return kTouch ? 5 : 10;
        case PM_ScrollBarSliderMin:
            return 32;
        case PM_ScrollView_ScrollBarSpacing:
            return 0;
        case PM_DefaultFrameWidth:
            if (widget && widget->inherits("QComboBoxPrivateContainer"))
                return 5;
            break;
        case PM_ToolTipLabelFrameWidth:
            return 5;
        default:
            break;
        }
        return QProxyStyle::pixelMetric(metric, option, widget);
    }

    QSize sizeFromContents(ContentsType type, const QStyleOption *option, const QSize &size, const QWidget *widget) const override
    {
        QSize s = QProxyStyle::sizeFromContents(type, option, size, widget);
        if (type == CT_LineEdit || type == CT_ComboBox)
            s.setHeight(kControlHeight);
        return s;
    }

    QRect subControlRect(ComplexControl control, const QStyleOptionComplex *option, SubControl part, const QWidget *widget) const override
    {
        if (control == CC_ScrollBar) { // no arrow buttons
            const auto bar = qstyleoption_cast<const QStyleOptionSlider *>(option);
            const bool flat = bar->orientation == Qt::Horizontal;
            const int length = flat ? bar->rect.width() : bar->rect.height();
            const int range = bar->maximum - bar->minimum;
            const int handle = range > 0
                ? qBound(qMin(32, length), int(qint64(length) * bar->pageStep / (range + bar->pageStep)), length) : length;
            const int start = sliderPositionFromValue(bar->minimum, bar->maximum, bar->sliderPosition, length - handle, bar->upsideDown);
            const auto span = [&](int from, int size) {
                return flat ? QRect(bar->rect.x() + from, bar->rect.y(), size, bar->rect.height())
                            : QRect(bar->rect.x(), bar->rect.y() + from, bar->rect.width(), size);
            };
            switch (part) {
            case SC_ScrollBarSlider: return span(start, handle);
            case SC_ScrollBarGroove: return bar->rect;
            case SC_ScrollBarSubPage: return span(0, start);
            case SC_ScrollBarAddPage: return span(start + handle, length - start - handle);
            default: return {};
            }
        }
        if (control == CC_ComboBox && part == SC_ComboBoxListBoxPopup)
            return QRect(0, 4, qMax(option->rect.width(), 140), option->rect.height());
        return QProxyStyle::subControlRect(control, option, part, widget);
    }

    void drawComplexControl(ComplexControl control, const QStyleOptionComplex *option, QPainter *p, const QWidget *widget) const override
    {
        const Theme &t = theme();
        if (control == CC_ScrollBar) {
            const auto bar = qstyleoption_cast<const QStyleOptionSlider *>(option);
            if (bar->maximum <= bar->minimum)
                return;
            const bool active = option->activeSubControls & SC_ScrollBarSlider && option->state & (State_MouseOver | State_Sunken);
            p->save();
            p->setRenderHint(QPainter::Antialiasing);
            p->setPen(Qt::NoPen);
            p->setBrush(active ? t.muted : t.fieldBorder);
            const QRectF r = QRectF(subControlRect(control, option, SC_ScrollBarSlider, widget)).adjusted(1, 2, -2, -2);
            p->drawRoundedRect(r, qMin(r.width(), r.height()) / 2, qMin(r.width(), r.height()) / 2);
            p->restore();
        } else if (const auto combo = qstyleoption_cast<const QStyleOptionComboBox *>(option); control == CC_ComboBox && combo && !combo->editable) {
            const bool open = option->state & State_On;
            drawField(p, option->rect, option->state | (open ? State_HasFocus : State_None));
            const bool enabled = option->state & State_Enabled;
            const QRectF arrow(option->rect.right() - 29, option->rect.center().y() - 10, 22, 22);
            p->save();
            if (open) { // the arrow points up
                p->translate(arrow.center());
                p->rotate(180);
                p->translate(-arrow.center());
            }
            drawIcon(p, Icons::chevron, arrow, enabled ? t.muted : t.disabled);
            p->restore();
        } else {
            QProxyStyle::drawComplexControl(control, option, p, widget);
        }
    }

    void drawControl(ControlElement element, const QStyleOption *option, QPainter *p, const QWidget *widget) const override
    {
        if (const auto combo = qstyleoption_cast<const QStyleOptionComboBox *>(option); element == CE_ComboBoxLabel && combo && !combo->editable) {
            const QRect r = option->rect.adjusted(12, 0, -34, 0);
            p->setPen(option->state & State_Enabled ? theme().text : theme().disabled);
            p->drawText(r, Qt::AlignVCenter | Qt::AlignLeft | Qt::TextSingleLine,
                        combo->fontMetrics.elidedText(combo->currentText, Qt::ElideRight, r.width()));
            return;
        }
        QProxyStyle::drawControl(element, option, p, widget);
    }

    void drawPrimitive(PrimitiveElement element, const QStyleOption *option, QPainter *p, const QWidget *widget) const override
    {
        if (element == PE_PanelLineEdit && qobject_cast<const QLineEdit *>(widget)) {
            drawField(p, option->rect, option->state);
        } else if ((element == PE_Frame || element == PE_FrameMenu) && widget && widget->inherits("QComboBoxPrivateContainer")) {
            p->save();
            p->setRenderHint(QPainter::Antialiasing);
            p->setPen(theme().border);
            p->setBrush(theme().surface);
            p->drawRoundedRect(QRectF(option->rect).adjusted(0.5, 0.5, -0.5, -0.5), kRadius, kRadius);
            p->restore();
        } else {
            QProxyStyle::drawPrimitive(element, option, p, widget);
        }
    }

private:
    static void drawField(QPainter *p, const QRect &rect, State state)
    {
        const Theme &t = theme();
        const bool enabled = state & State_Enabled, focus = state & State_HasFocus;
        const bool hover = !kTouch && state & State_MouseOver;
        const qreal pen = focus ? 2 : 1;
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        p->setPen(QPen(focus ? t.accent : !enabled ? t.border : hover ? t.muted : t.fieldBorder, pen));
        p->setBrush(enabled ? QBrush(t.field) : QBrush(Qt::NoBrush));
        p->drawRoundedRect(QRectF(rect).adjusted(pen / 2, pen / 2, -pen / 2, -pen / 2), kRadius - pen / 2, kRadius - pen / 2);
        p->restore();
    }
};

void setupLook()
{
    for (const auto weight : {"Regular"_L1, "Medium"_L1, "SemiBold"_L1, "Bold"_L1})
        QFontDatabase::addApplicationFont(":/assets/fonts/Inter-"_L1 + weight + ".ttf"_L1);
    QApplication::setStyle(new AppStyle);
    QApplication::setFont(appFont(kFontSize)); // for other scripts and emoji Qt adds the system's fonts
}

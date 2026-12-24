// The app's colours and sizes, light and dark, its icons, and the style that draws the standard
// widgets. Change the look here.
#pragma once

#include <QColor>
#include <QFont>
#include <QRectF>

class QAbstractScrollArea;
class QPainter;
class QWidget;

struct Theme
{
    bool dark;
    QColor accent, accentPressed, accentInk, soft, softInk, danger;
    QColor background, surface, field, hover, border, fieldBorder;
    QColor text, muted, disabled;
};

const Theme &theme();

// Loads the fonts and sets the style. Call once, before the first widget.
void setupLook();
// "System", "Light" or "Dark". Every widget follows at once.
void applyTheme(const QString &choice);

// Sizes in logical pixels; larger where fingers are used.
#if defined(Q_OS_ANDROID) || defined(Q_OS_IOS)
inline constexpr bool kTouch = true;
#else
inline constexpr bool kTouch = false;
#endif
inline constexpr int kFontSize = kTouch ? 15 : 14;
inline constexpr int kSmallFont = kTouch ? 13 : 12;
inline constexpr int kTitleFont = kTouch ? 17 : 16;
inline constexpr int kControlHeight = kTouch ? 48 : 40;
inline constexpr int kIconButton = kTouch ? 46 : 38;
inline constexpr int kCheckHeight = kTouch ? 46 : 36;
inline constexpr int kRadius = 10;
inline constexpr int kAnimation = 150;

QFont appFont(int pixelSize, QFont::Weight weight = QFont::Normal);

// The icons (Material Design, 24 x 24), as SVG paths.
namespace Icons {
extern const char *const posts, *const batch, *const link, *const star, *const starOutline, *const history, *const settings,
    *const activity, *const close, *const edit, *const folder, *const open, *const paste, *const pdf, *const play, *const share,
    *const check, *const dash, *const chevron;
}
void drawIcon(QPainter *painter, const char *icon, const QRectF &rect, const QColor &color);

// Whether to show that a widget has the focus: only after using the keyboard, as in browsers.
bool showsFocus(const QWidget *widget);
bool isHovered(const QWidget *widget);

// Scrolls by finger, which Qt Widgets doesn't do by itself. A mouse still selects and drags.
void enableFingerScroll(QAbstractScrollArea *area);

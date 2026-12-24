// The building blocks of the pages: standard widgets in the app's look, and the few that Qt
// Widgets doesn't have (a switch, cards, a layout that wraps, a page that scrolls).
#pragma once

#include "theme.h"

#include <QAbstractButton>
#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QLayout>
#include <QPushButton>
#include <QRadioButton>
#include <QScrollArea>
#include <QToolButton>

class QGridLayout;
class QLineEdit;
class QVBoxLayout;
class QVariantAnimation;

// Text -------------------------------------------------------------------------------------------

// Breaks a text into lines, also inside words that are too long. Text beyond maxLines ends in "…".
QStringList wrapText(const QString &text, const QFont &font, int width, int maxLines = 0);
int wrappedHeight(qsizetype lines, const QFont &font);
void drawLines(QPainter *painter, const QRect &rect, const QStringList &lines, Qt::Alignment alignment = Qt::AlignLeft);

// One line that ends in "…" (or has it in the middle) when there isn't enough room.
class ElideLabel : public QLabel
{
    Q_OBJECT

public:
    explicit ElideLabel(QWidget *parent = nullptr) : QLabel(parent) { }
    explicit ElideLabel(const QString &text, QWidget *parent = nullptr) : QLabel(text, parent) { }
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;
};

// A paragraph as wide as its place.
class WrapLabel : public QLabel
{
    Q_OBJECT

public:
    explicit WrapLabel(const QString &text = {}, QWidget *parent = nullptr);
    int heightForWidth(int width) const override;
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;
};

// Hints and details: the muted colour, also after the theme changes.
template<typename Label>
Label *muted(Label *label, int pixelSize = kSmallFont)
{
    label->setFont(appFont(pixelSize));
    label->setForegroundRole(QPalette::Dark);
    return label;
}

template<typename Label>
Label *styled(Label *label, int pixelSize, QFont::Weight weight)
{
    label->setFont(appFont(pixelSize, weight));
    return label;
}

// Buttons ----------------------------------------------------------------------------------------

// A round-ended button with an optional icon. `primary` is for the one main action of a page.
class Button : public QPushButton
{
    Q_OBJECT

public:
    explicit Button(const QString &text = {}, const char *icon = nullptr, bool primary = false, QWidget *parent = nullptr);
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    const char *m_icon;
    bool m_primary;
};

// Only an icon; the text is its tooltip and what screen readers say.
class IconButton : public QToolButton
{
    Q_OBJECT

public:
    explicit IconButton(QWidget *parent = nullptr);
    IconButton(const char *icon, const QString &text, QWidget *parent = nullptr);
    void setLook(const char *icon, const QString &text);
    void setAccented(bool accented);
    QSize sizeHint() const override { return {kIconButton, kIconButton}; }
    QSize minimumSizeHint() const override { return sizeHint(); }

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    const char *m_icon = nullptr;
    bool m_accented = false;
};

// One page's button: icon over label in the bottom bar and the narrow rail, beside it in the
// wide sidebar.
class NavItem : public QToolButton
{
    Q_OBJECT

public:
    NavItem(const char *icon, const QString &text, QWidget *parent = nullptr);
    void setWide(bool wide);
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override { return {48, sizeHint().height()}; }

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    const char *m_icon;
    bool m_wide = false;
};

// Choices ----------------------------------------------------------------------------------------

enum class Tick { Off, On, Partly };
void drawTick(QPainter *painter, const QRectF &box, Tick tick, bool focus);

class CheckBox : public QCheckBox
{
    Q_OBJECT

public:
    explicit CheckBox(const QString &text = {}, QWidget *parent = nullptr);
    void setPartly(bool partly); // some of what it stands for is on
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override { return sizeHint(); }

protected:
    void paintEvent(QPaintEvent *event) override;
    bool hitButton(const QPoint &pos) const override { return rect().contains(pos); }

private:
    bool m_partly = false;
};

class RadioButton : public QRadioButton
{
    Q_OBJECT

public:
    explicit RadioButton(const QString &text, QWidget *parent = nullptr);
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override { return sizeHint(); }

protected:
    void paintEvent(QPaintEvent *event) override;
    bool hitButton(const QPoint &pos) const override { return rect().contains(pos); }
};

// A setting that is on or off: caption and hint at the left, the switch at the right.
class SwitchRow : public QCheckBox
{
    Q_OBJECT

public:
    SwitchRow(const QString &text, const QString &hint, QWidget *parent = nullptr);
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;
    int heightForWidth(int width) const override;

protected:
    void paintEvent(QPaintEvent *event) override;
    bool hitButton(const QPoint &pos) const override { return rect().contains(pos); }
    void checkStateSet() override;

private:
    void slide();
    QString m_hint;
    QVariantAnimation *m_slide;
    qreal m_at = 0; // 0 = off, 1 = on
};

// A drop-down over a list of strings. It shows setValue(), also when that isn't in the list, and
// emits picked() when a person chooses.
class ComboBox : public QComboBox
{
    Q_OBJECT

public:
    explicit ComboBox(const QStringList &choices = {}, QWidget *parent = nullptr);
    void setChoices(const QStringList &choices);
    void setValue(const QString &value);
    QString value() const { return m_value; }
    QSize minimumSizeHint() const override { return {80, kControlHeight}; }

signals:
    void picked(const QString &choice);

protected:
    void initStyleOption(QStyleOptionComboBox *option) const override;
    void wheelEvent(QWheelEvent *event) override; // scrolls the page, not the choice
    void mousePressEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    QStringList m_choices;
    QString m_value;
};

// Shows a value in a field without moving the cursor of someone who is typing it.
void showValue(QLineEdit *field, const QString &value);

// Containers -------------------------------------------------------------------------------------

// A surface with a line along one side: the bars and side panes.
class Panel : public QWidget
{
    Q_OBJECT

public:
    explicit Panel(QWidget *parent = nullptr) : QWidget(parent) { }
    void setLine(Qt::Edge edge) { m_edge = edge; }

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    Qt::Edge m_edge = Qt::TopEdge;
};

// A rounded panel with an optional title. What's inside goes into column().
class Card : public QWidget
{
    Q_OBJECT

public:
    explicit Card(const QString &title = {}, QWidget *parent = nullptr);
    QVBoxLayout *column() const { return m_column; }

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QVBoxLayout *m_column;
};

// A small caption over a field.
class Labeled : public QWidget
{
    Q_OBJECT

public:
    Labeled(const QString &label, QWidget *field, QWidget *parent = nullptr);
};

// Puts widgets side by side, and on the next line when there's no more room.
class FlowLayout : public QLayout
{
public:
    explicit FlowLayout(int spacing = 10) { setSpacing(spacing); setContentsMargins(0, 0, 0, 0); }
    ~FlowLayout() override { qDeleteAll(m_items); }
    void add(std::initializer_list<QWidget *> widgets);
    void addItem(QLayoutItem *item) override { m_items.append(item); }
    int count() const override { return int(m_items.size()); }
    QLayoutItem *itemAt(int index) const override { return m_items.value(index); }
    QLayoutItem *takeAt(int index) override { return index >= 0 && index < m_items.size() ? m_items.takeAt(index) : nullptr; }
    Qt::Orientations expandingDirections() const override { return {}; }
    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int width) const override { return arrange({0, 0, width, 0}, false); }
    QSize sizeHint() const override;
    QSize minimumSize() const override;
    void setGeometry(const QRect &rect) override;

private:
    int arrange(const QRect &rect, bool apply) const;
    QList<QLayoutItem *> m_items;
};

// What a list shows while there is nothing in it.
class EmptyState : public QWidget
{
    Q_OBJECT

public:
    EmptyState(const char *icon, const QString &title, const QString &text, QWidget *parent = nullptr);
    void setTitle(const QString &title) { m_title->setText(title); }

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    const char *m_icon;
    QLabel *m_title;
};

// A page that scrolls: a column of cards, centred, never wider than is good to read (0: as wide
// as the page).
class ScrollPage : public QScrollArea
{
    Q_OBJECT

public:
    explicit ScrollPage(int maximumWidth = 820, QWidget *parent = nullptr);
    QVBoxLayout *column() const { return m_column; }
    void scrollToTop();
    static int marginFor(int width) { return width < 640 ? 12 : 24; }

signals:
    void columnResized(int width);

protected:
    void resizeEvent(QResizeEvent *event) override;

private:
    QVBoxLayout *m_margins, *m_column;
    int m_maximumWidth;
};

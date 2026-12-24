// What appears over the window: sheets, which wait for an answer, and a short confirmation.
#pragma once

#include "widgets.h"

#include <functional>

class QTimer;

// A panel over the dimmed window. It keeps the mouse and the keyboard until it is closed.
class Sheet : public QWidget
{
    Q_OBJECT

public:
    // place() says where the panel goes in a window of this size. It keeps clear of the system's bars
    // with the window's contentsMargins().
    Sheet(QWidget *window, const std::function<QRect(const QRect &area, const QWidget *panel)> &place);
    QWidget *panel() const { return m_panel; }
    void open();
    void close();
    bool isOpen() const { return m_open; }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    bool focusNextPrevChild(bool next) override;
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;

private:
    void arrange();
    std::function<QRect(const QRect &, const QWidget *)> m_place;
    QWidget *m_panel;
    QWidget *m_focusBefore = nullptr;
    bool m_open = false;
};

class ErrorSheet : public Sheet
{
    Q_OBJECT

public:
    explicit ErrorSheet(QWidget *window);
    void show(const QString &message);

private:
    WrapLabel *m_message;
    Button *m_ok;
};

// A short confirmation that goes away by itself.
class Toast : public QWidget
{
    Q_OBJECT

public:
    explicit Toast(QWidget *window);
    void show(const QString &text);
    void setArea(const QRect &area); // the part of the window whose lower end it shows at

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    void arrange();
    QString m_text;
    QRect m_area;
    QTimer *m_timer;
    QVariantAnimation *m_fade;
    qreal m_opacity = 0;
};

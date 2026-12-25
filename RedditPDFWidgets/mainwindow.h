#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QMainWindow>

QT_BEGIN_NAMESPACE
namespace Ui {
class MainWindow;
}
QT_END_NAMESPACE

class ActivityView;
class AppController;
class ErrorSheet;
class NavItem;
class QTimer;
class Sheet;
class StatusStrip;
class Toast;

// One window for every screen. With its width it goes from a phone layout (bottom bar) over a
// tablet one (narrow rail) to a desktop one (sidebar, and the log beside the page).
class MainWindow : public QMainWindow
{
    Q_OBJECT
    Q_PROPERTY(int page READ page WRITE showPage)

public:
    explicit MainWindow(AppController *app, QWidget *parent = nullptr);
    ~MainWindow() override;

    enum Page { Posts, Batch, Link, Starred, History, Settings };
    int page() const;
    void showPage(int page);

protected:
    void resizeEvent(QResizeEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void arrange();        // for the window's size
    void syncStatus();     // whether the status line shows
    void syncKeyboard();   // hides the bars for the on-screen keyboard
    void fitWindow();      // Android: into the part of the window the app has

    Ui::MainWindow *ui;
    AppController *m_app;
    QList<NavItem *> m_railItems, m_barItems;
    StatusStrip *m_status;
    Sheet *m_activity;
    ErrorSheet *m_error;
    Toast *m_toast;
    QTimer *m_recent; // the status line stays a moment after a job, on a phone
    bool m_compact = false;
    bool m_keyboard = false; // the on-screen one shows
};
#endif // MAINWINDOW_H

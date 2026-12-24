// The PDFs saved in this session, and the log.
#pragma once

#include "widgets.h"

class AppController;
class QListView;
class QPlainTextEdit;

class ActivityView : public QWidget
{
    Q_OBJECT

public:
    explicit ActivityView(AppController *app, QWidget *parent = nullptr);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void changeEvent(QEvent *event) override;

private:
    void sync();
    void addLines(int first, int last);
    void refillLog();
    void openMenu(const QPoint &pos);

    AppController *m_app;
    WrapLabel *m_nothing;
    QListView *m_files;
    QPlainTextEdit *m_log;
};

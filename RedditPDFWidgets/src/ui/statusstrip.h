// What the app is doing, with Cancel, and the way to the log and the saved files.
#pragma once

#include "widgets.h"

class AppController;

class StatusStrip : public Panel
{
    Q_OBJECT

public:
    explicit StatusStrip(AppController *app, QWidget *parent = nullptr);
    void setActivityButton(bool shown);

signals:
    void activityRequested();

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    void sync();

    AppController *m_app;
    ElideLabel *m_status;
    Button *m_cancel, *m_activity;
    QVariantAnimation *m_wait; // the moving bar while it isn't known how much there is to do
};

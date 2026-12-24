#pragma once

#include "widgets.h"

class AppController;

class SettingsPage : public ScrollPage
{
    Q_OBJECT

public:
    explicit SettingsPage(AppController *app, QWidget *parent = nullptr);

private:
    QWidget *sourceCard();
    QWidget *pdfCard();
    QWidget *folderCard();
    QWidget *themeCard();
    QWidget *mcpCard();
    // Calls it now and whenever a setting or the app's state changes.
    void keepShowing(const std::function<void()> &show);
    SwitchRow *addSwitch(Card *card, const QString &text, const QString &hint, const char *setting);

    AppController *m_app;
};

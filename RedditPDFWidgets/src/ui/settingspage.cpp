#include "settingspage.h"
#include "appcontroller.h"

#include <QDesktopServices>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QPainter>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;

class IconLabel : public QWidget
{
public:
    explicit IconLabel(const char *icon) : m_icon(icon) { setFixedSize(22, 22); }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        drawIcon(&p, m_icon, rect(), theme().accent);
    }

private:
    const char *m_icon;
};

SettingsPage::SettingsPage(AppController *app, QWidget *parent) : ScrollPage(820, parent), m_app(app)
{
    for (QWidget *card : {sourceCard(), pdfCard(), folderCard(), themeCard(), mcpCard()})
        column()->addWidget(card);
    auto about = muted(new WrapLabel(
        tr("Reddit → PDF %1 · © 2026 Devesh Rai. All rights reserved.\nMade with Qt (LGPL v3). Fonts: Inter and Noto (SIL Open Font License). Not affiliated with Reddit.")
            .arg(app->version())));
    about->setAlignment(Qt::AlignCenter);
    column()->addSpacing(6);
    column()->addWidget(about);
}

void SettingsPage::keepShowing(const std::function<void()> &show)
{
    connect(m_app, &AppController::formChanged, this, show);
    connect(m_app, &AppController::stateChanged, this, show);
    show();
}

SwitchRow *SettingsPage::addSwitch(Card *card, const QString &text, const QString &hint, const char *setting)
{
    auto row = new SwitchRow(text, hint);
    card->column()->addWidget(row);
    connect(row, &SwitchRow::clicked, m_app, [this, setting](bool on) { m_app->form()->setProperty(setting, on); });
    keepShowing([this, row, setting] { row->setChecked(m_app->form()->property(setting).toBool()); });
    return row;
}

QWidget *SettingsPage::sourceCard()
{
    auto card = new Card(tr("Source site"));
    QVBoxLayout *column = card->column();
    const auto set = [this](const char *setting) {
        return [this, setting](const QString &value) { m_app->form()->setProperty(setting, value); };
    };

    auto site = new ComboBox(m_app->sites());
    column->addWidget(new Labeled(tr("Site"), site));
    connect(site, &ComboBox::picked, m_app, set("site"));

    auto address = new QLineEdit;
    address->setInputMethodHints(Qt::ImhUrlCharactersOnly);
    auto addressField = new Labeled(tr("Address (any Redlib instance, or old.reddit.com)"), address);
    column->addWidget(addressField);
    // On Enter or when leaving, not per key: an address half typed is another site.
    connect(address, &QLineEdit::editingFinished, m_app, [this, address] {
        if (const QString text = address->text().trimmed(); !text.isEmpty())
            m_app->form()->setProperty("site", text);
    });

    auto clientId = new QLineEdit;
    clientId->setPlaceholderText(m_app->hasBuiltinKey() ? tr("empty: use the built-in key") : tr("from reddit.com/prefs/apps"));
    clientId->setInputMethodHints(Qt::ImhNoAutoUppercase | Qt::ImhNoPredictiveText);
    auto clientIdField = new Labeled(tr("API client ID"), clientId);
    column->addWidget(clientIdField);
    connect(clientId, &QLineEdit::textEdited, m_app, set("clientId"));

    auto secret = new QLineEdit;
    secret->setEchoMode(QLineEdit::Password);
    secret->setPlaceholderText(tr("empty for an “installed app”"));
    auto secretField = new Labeled(tr("Secret"), secret);
    column->addWidget(secretField);
    connect(secret, &QLineEdit::textEdited, m_app, set("clientSecret"));

    auto apiHint = muted(new WrapLabel(
        m_app->hasBuiltinKey()
            ? tr("Reddit's official API, with this app's built-in key. To use your own, create a free “installed app” at reddit.com/prefs/apps with the redirect URI http://localhost:8080, and paste the ID shown under its name.")
            : tr("Reddit's official API needs your own free key: create an “installed app” at reddit.com/prefs/apps with the redirect URI http://localhost:8080, and paste the ID shown under its name.")));
    column->addWidget(apiHint);
    auto openApps = new Button(tr("Open reddit.com/prefs/apps"), Icons::open);
    column->addWidget(openApps, 0, Qt::AlignLeft);
    connect(openApps, &Button::clicked, this, [] { QDesktopServices::openUrl(QUrl(u"https://www.reddit.com/prefs/apps"_s)); });

    auto cookie = new QLineEdit;
    cookie->setEchoMode(QLineEdit::Password);
    cookie->setPlaceholderText(u"reddit_session=…; token_v2=…"_s);
    auto cookieField = new Labeled(tr("Cookie (optional)"), cookie);
    column->addWidget(cookieField);
    connect(cookie, &QLineEdit::textEdited, m_app, set("cookie"));
    auto siteHint = muted(new WrapLabel(
        tr("old.reddit.com needs the Cookie header of a logged-in browser. Most public Redlib sites have a bot check that this app can't pass; your own instance works.")));
    column->addWidget(siteHint);

    keepShowing([=, this] {
        const Settings *form = m_app->form();
        const bool api = m_app->usesApi();
        site->setValue(form->site);
        if (!address->hasFocus())
            showValue(address, form->site);
        showValue(clientId, form->clientId);
        showValue(secret, form->clientSecret);
        showValue(cookie, form->cookie);
        for (QWidget *widget : std::initializer_list<QWidget *>{clientIdField, secretField, apiHint, openApps})
            widget->setVisible(api);
        for (QWidget *widget : std::initializer_list<QWidget *>{addressField, cookieField, siteHint})
            widget->setVisible(!api);
    });
    return card;
}

QWidget *SettingsPage::pdfCard()
{
    auto card = new Card(tr("PDF"));
    auto paper = new ComboBox({u"Letter"_s, u"A4"_s});
    card->column()->addWidget(new Labeled(tr("Paper"), paper));
    connect(paper, &ComboBox::picked, m_app, [this](const QString &choice) { m_app->form()->setProperty("paper", choice); });
    keepShowing([this, paper] { paper->setValue(m_app->form()->paper); });
    addSwitch(card, tr("Pictures"), tr("Embed pictures from posts and comments (otherwise they become links)"), "images");
    addSwitch(card, tr("Header and footer"), tr("Date, title, address and page numbers"), "headerFooter");
    addSwitch(card, tr("Up to 500 comments"), tr("Instead of 200. Reddit API and old.reddit only"), "manyComments");
    addSwitch(card, tr("Also make a ZIP"), tr("After each download, zip the folder next to it"), "zip");
    return card;
}

QWidget *SettingsPage::folderCard()
{
    auto card = new Card(tr("Save to"));
    auto row = new QHBoxLayout;
    row->setSpacing(12);
    auto path = new WrapLabel;
    row->addWidget(new IconLabel(Icons::folder));
    row->addWidget(path, 1);
    card->column()->addLayout(row);
    keepShowing([this, path] { path->setText(m_app->outLabel()); });
    if (m_app->mobile())
        return card;

    auto buttons = new FlowLayout;
    card->column()->addLayout(buttons);
    auto choose = new Button(tr("Choose folder…")), useDefault = new Button(tr("Use default"));
    buttons->add({choose, useDefault});
    connect(choose, &Button::clicked, this, [this] {
        auto dialog = new QFileDialog(window(), tr("Save PDFs in…"));
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->setFileMode(QFileDialog::Directory);
        dialog->setOption(QFileDialog::ShowDirsOnly);
        connect(dialog, &QFileDialog::urlSelected, m_app, &AppController::setOutFolder, Qt::SingleShotConnection);
        dialog->open();
    });
    connect(useDefault, &Button::clicked, m_app, [this] { m_app->setOutFolder({}); });
    keepShowing([this, useDefault] { useDefault->setVisible(!m_app->form()->outDir.isEmpty()); });
    return card;
}

QWidget *SettingsPage::themeCard()
{
    auto card = new Card(tr("Appearance"));
    auto row = new FlowLayout(8);
    card->column()->addLayout(row);
    const std::pair<QString, QString> themes[] = {{u"System"_s, tr("System")}, {u"Light"_s, tr("Light")}, {u"Dark"_s, tr("Dark")}};
    for (const auto &[name, label] : themes) {
        auto button = new RadioButton(label);
        row->addWidget(button);
        connect(button, &RadioButton::clicked, m_app, [this, name] { m_app->form()->setProperty("theme", name); });
        keepShowing([this, button, name] { button->setChecked(m_app->form()->theme == name); });
    }
    return card;
}

QWidget *SettingsPage::mcpCard()
{
    auto card = new Card(tr("AI assistants (MCP)"));
    auto enable = new SwitchRow(tr("Let an AI assistant operate this app"),
                                tr("On this device only, protected by a token. Off until you turn it on."));
    card->column()->addWidget(enable);
    connect(enable, &SwitchRow::clicked, m_app, &AppController::setMcpEnabled);

    auto url = styled(new WrapLabel, kFontSize, QFont::DemiBold);
    url->setTextInteractionFlags(Qt::NoTextInteraction);
    card->column()->addWidget(url);
    auto holder = new QWidget; // hides the whole line
    auto buttons = new FlowLayout;
    holder->setLayout(buttons);
    card->column()->addWidget(holder);
    auto copy = new Button(tr("Copy Claude Code command")), token = new Button(tr("New token"));
    buttons->add({copy, token});
    connect(copy, &Button::clicked, m_app, &AppController::copyMcpCommand);
    connect(token, &Button::clicked, m_app, &AppController::newMcpToken);
    auto note = muted(new WrapLabel);
    card->column()->addWidget(note);

    keepShowing([=, this] {
        enable->setChecked(m_app->form()->mcpEnabled);
        url->setText(m_app->mcpUrl());
        note->setText(m_app->mcpNote());
        url->setVisible(!m_app->mcpUrl().isEmpty());
        holder->setVisible(!m_app->mcpUrl().isEmpty());
        note->setVisible(!m_app->mcpNote().isEmpty());
    });
    return card;
}

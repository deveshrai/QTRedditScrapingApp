#include "appcontroller.h"
#include "pages.h"

#include <QHBoxLayout>
#include <QLineEdit>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;

LinkPage::LinkPage(AppController *app, QWidget *parent) : ScrollPage(820, parent)
{
    auto card = new Card(tr("Save one post as PDF"));
    column()->addWidget(card);
    card->column()->addWidget(
        muted(new WrapLabel(tr("Paste the link of a Reddit post. Share links, redd.it, old.reddit and Redlib links all work.")), kFontSize));

    auto holder = new QWidget;
    auto row = new QHBoxLayout(holder);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(8);
    auto link = new QLineEdit;
    link->setPlaceholderText(u"https://www.reddit.com/r/…/comments/…"_s);
    link->setInputMethodHints(Qt::ImhUrlCharactersOnly);
    auto clear = new IconButton(Icons::close, tr("Clear"));
    row->addWidget(link, 1);
    row->addWidget(clear);
    card->column()->addWidget(new Labeled(tr("Post link"), holder));
    link->setAccessibleName(tr("Post link"));

    auto buttons = new FlowLayout;
    card->column()->addLayout(buttons);
    auto get = new Button(tr("Get PDF"), Icons::pdf, true);
    auto paste = new Button(tr("Paste"), Icons::paste);
    buttons->add({get, paste});

    connect(link, &QLineEdit::textEdited, app, [app](const QString &text) { app->form()->setProperty("link", text); });
    connect(link, &QLineEdit::returnPressed, app, [app, link] {
        link->clearFocus();
        app->getPdf();
    });
    connect(clear, &IconButton::clicked, app, [app] { app->form()->setProperty("link", QString()); });
    connect(get, &Button::clicked, app, &AppController::getPdf);
    connect(paste, &Button::clicked, app, &AppController::pasteLink);

    auto saved = new Card(tr("Saved"));
    column()->addWidget(saved);
    auto names = new QVBoxLayout;
    names->setSpacing(4);
    auto name = new WrapLabel;
    auto folder = muted(new WrapLabel);
    names->addWidget(name);
    names->addWidget(folder);
    saved->column()->addLayout(names);
    auto savedButtons = new FlowLayout;
    saved->column()->addLayout(savedButtons);
    auto open = new Button(tr("Open"), Icons::open, true);
    auto reveal = new Button(app->mobile() ? tr("Share") : tr("Show in folder"), app->mobile() ? Icons::share : Icons::folder);
    savedButtons->add({open, reveal});
    connect(open, &Button::clicked, app, [app] { app->openFile(app->lastPath()); });
    connect(reveal, &Button::clicked, app, [app] { app->revealFile(app->lastPath()); });

    const auto syncForm = [app, link, clear] {
        showValue(link, app->form()->link);
        clear->setVisible(!app->form()->link.isEmpty());
    };
    const auto syncState = [app, get, saved, name, folder] {
        get->setEnabled(!app->busy());
        saved->setVisible(!app->lastName().isEmpty());
        name->setText(app->lastName());
        folder->setText(app->lastFolder());
    };
    connect(app, &AppController::formChanged, this, syncForm);
    connect(app, &AppController::stateChanged, this, syncState);
    syncForm();
    syncState();
}

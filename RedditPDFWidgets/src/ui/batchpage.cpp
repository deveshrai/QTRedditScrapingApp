#include "appcontroller.h"
#include "pages.h"
#include "sourceform.h"

#include <QGridLayout>
#include <QIntValidator>
#include <QLineEdit>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;

BatchPage::BatchPage(AppController *app, QWidget *parent) : ScrollPage(1000, parent)
{
    auto form = new SourceForm(app);
    column()->addWidget(form);
    connect(form, &SourceForm::submitted, app, &AppController::startBatch);

    auto card = new Card(tr("Automatic batch"));
    column()->addWidget(card);
    card->column()->addWidget(muted(new WrapLabel(tr("Saves the top posts of the chosen sort, in order, without picking them one by one.")), kFontSize));

    QList<std::pair<RadioButton *, int>> presets;
    auto presetGrid = new QGridLayout;
    presetGrid->setHorizontalSpacing(16);
    presetGrid->setVerticalSpacing(0);
    card->column()->addLayout(presetGrid);
    for (const int count : {25, 50, 100})
        presets.append({new RadioButton(tr("Posts 1 – %1").arg(count)), count});
    connect(this, &ScrollPage::columnResized, card, [presetGrid, presets](int width) {
        const int columns = width >= 536 ? 3 : 1;
        for (int i = 0; i < 3; ++i)
            presetGrid->addWidget(presets.at(i).first, i / columns, i % columns, Qt::AlignLeft);
        presetGrid->setColumnStretch(3, 1);
    });
    for (int i = 0; i < 3; ++i)
        presetGrid->addWidget(presets.at(i).first, i, 0, Qt::AlignLeft);

    auto range = new FlowLayout;
    card->column()->addLayout(range);
    presets.append({new RadioButton(tr("Posts")), 0});
    const auto number = [](const QString &name, const QString &placeholder) {
        auto field = new QLineEdit;
        field->setFixedWidth(76);
        field->setPlaceholderText(placeholder);
        field->setAccessibleName(name);
        field->setInputMethodHints(Qt::ImhDigitsOnly);
        field->setValidator(new QIntValidator(1, 1000, field));
        return field;
    };
    auto from = number(tr("From post"), tr("From")), to = number(tr("To post"), tr("To"));
    range->add({presets.last().first, from, new QLabel(tr("to")), to});
    for (const auto &[button, preset] : std::as_const(presets))
        connect(button, &RadioButton::clicked, app, [app, preset] { app->form()->setProperty("batchPreset", preset); });
    for (QLineEdit *field : {from, to})
        connect(field, &QLineEdit::textEdited, app, [app, from, to] { app->setBatchRange(from->text(), to->text()); });

    auto buttons = new FlowLayout;
    card->column()->addLayout(buttons);
    auto start = new Button(tr("Start batch download"), Icons::batch, true);
    auto star = new Button(tr("Star"), Icons::starOutline);
    buttons->add({start, star});
    connect(start, &Button::clicked, app, &AppController::startBatch);
    connect(star, &Button::clicked, app, &AppController::starCurrent);

    auto where = muted(new WrapLabel);
    card->column()->addWidget(where);

    const auto syncForm = [=] {
        for (const auto &[button, preset] : presets)
            button->setChecked(app->form()->batchPreset == preset);
        showValue(from, app->form()->batchFrom);
        showValue(to, app->form()->batchTo);
        where->setText((app->form()->zip ? tr("Saves to a dated folder in %1, plus a ZIP of it.") : tr("Saves to a dated folder in %1."))
                           .arg(app->outLabel()));
    };
    connect(app, &AppController::formChanged, this, syncForm);
    connect(app, &AppController::stateChanged, start, [app, start] { start->setEnabled(!app->busy()); });
    syncForm();
}

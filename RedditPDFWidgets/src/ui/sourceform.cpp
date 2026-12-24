#include "sourceform.h"
#include "appcontroller.h"

#include <QGridLayout>
#include <QLineEdit>
#include <QResizeEvent>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;

SourceForm::SourceForm(AppController *app, QWidget *parent)
    : Card({}, parent), m_app(app), m_grid(new QGridLayout), m_sub(new QLineEdit), m_query(new QLineEdit),
      m_sort(new ComboBox), m_time(new ComboBox(app->times()))
{
    m_grid->setSpacing(12);
    column()->addLayout(m_grid);
    m_sub->setObjectName("subField"_L1);
    m_sub->setPlaceholderText(u"AskFrance"_s);
    m_sub->setInputMethodHints(Qt::ImhNoAutoUppercase | Qt::ImhNoPredictiveText);

    addField(new Labeled(tr("Subreddit (r/…)"), m_sub), 170);
    addField(new Labeled(tr("Search inside it (optional)"), m_query), 200);
    addField(new Labeled(tr("Sort"), m_sort), 130);
    addField(new Labeled(tr("Time"), m_time), 110);

    connect(m_sub, &QLineEdit::textEdited, app, [app](const QString &text) { app->form()->setProperty("sub", text); });
    connect(m_query, &QLineEdit::textEdited, app, &AppController::setQuery);
    for (QLineEdit *field : {m_sub, m_query})
        connect(field, &QLineEdit::returnPressed, this, [this, field] {
            field->clearFocus();
            emit submitted();
        });
    connect(m_sort, &ComboBox::picked, app, &AppController::pickSort);
    connect(m_time, &ComboBox::picked, app, &AppController::pickTime);
    connect(app, &AppController::formChanged, this, &SourceForm::sync);
    sync();
}

void SourceForm::addField(QWidget *field, int share)
{
    m_fields.append({field, share});
    m_columns = 0; // arrange again
    arrange(2, true);
}

void SourceForm::sync()
{
    showValue(m_sub, m_app->form()->sub);
    showValue(m_query, m_app->form()->query);
    m_sort->setChoices(m_app->sorts());
    m_sort->setValue(m_app->form()->sort);
    m_time->setValue(m_app->form()->time);
    m_time->setEnabled(m_app->timeEnabled());
}

// Everything on one line where it fits, 2 columns on a phone, 1 on a very narrow one. The two
// text fields get a line each on a phone.
void SourceForm::arrange(int columns, bool wideText)
{
    if (columns == m_columns && wideText == m_wideText)
        return;
    m_columns = columns;
    m_wideText = wideText;
    while (QLayoutItem *item = m_grid->takeAt(0))
        delete item;
    for (int c = 0; c < m_grid->columnCount(); ++c)
        m_grid->setColumnStretch(c, 0);
    int row = 0, column = 0;
    for (int i = 0; i < m_fields.size(); ++i) {
        const auto &[field, share] = m_fields.at(i);
        const int span = i < 2 && columns == 2 && wideText ? 2 : 1;
        m_grid->addWidget(field, row, column, 1, span, Qt::AlignBottom);
        if (row == 0)
            m_grid->setColumnStretch(column, columns > 2 ? share : 1);
        if (span == 2)
            m_grid->setColumnStretch(1, 1);
        column += span;
        if (column >= columns) {
            column = 0;
            ++row;
        }
    }
}

void SourceForm::resizeEvent(QResizeEvent *event)
{
    const int width = event->size().width();
    arrange(width >= 740 ? int(m_fields.size()) : width >= 300 ? 2 : 1, width < 560);
    Card::resizeEvent(event);
}

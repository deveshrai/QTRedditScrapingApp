// Which posts: subreddit, search, sort and time. Fields a page adds follow in the same grid.
#pragma once

#include "widgets.h"

class AppController;

class SourceForm : public Card
{
    Q_OBJECT

public:
    explicit SourceForm(AppController *app, QWidget *parent = nullptr);
    void addField(QWidget *field, int share); // share: of the width, against the other fields

signals:
    void submitted(); // Enter in a text field

protected:
    void resizeEvent(QResizeEvent *event) override;

private:
    void arrange(int columns, bool wideText);
    void sync();

    AppController *m_app;
    QGridLayout *m_grid;
    QList<std::pair<QWidget *, int>> m_fields;
    QLineEdit *m_sub, *m_query;
    ComboBox *m_sort, *m_time;
    int m_columns = 0;
    bool m_wideText = false;
};

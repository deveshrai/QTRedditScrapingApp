// The pages of the window, apart from Settings.
#pragma once

#include "rowmodel.h"
#include "widgets.h"

class AppController;
class QHBoxLayout;
class SourceForm;

// One post: a table row on wide windows, a card on narrow ones. Also the table's heading.
class PostRow : public QCheckBox
{
    Q_OBJECT

public:
    explicit PostRow(bool heading = false, QWidget *parent = nullptr);
    void setPost(const RowModel::Row &post);
    void setTable(bool table);
    int heightForWidth(int width) const override;
    QSize sizeHint() const override { return {300, heightForWidth(qMax(300, width()))}; }
    QSize minimumSizeHint() const override { return {200, 32}; }

protected:
    void paintEvent(QPaintEvent *event) override;
    bool hitButton(const QPoint &pos) const override { return rect().contains(pos); }

private:
    QStringList cardLines(int width) const;
    const bool m_heading;
    bool m_table = false;
    QString m_rank, m_title, m_score, m_comments, m_author;
};

// The bar at the bottom of a page, for what is ticked.
class ActionBar : public Panel
{
    Q_OBJECT

public:
    explicit ActionBar(QWidget *parent = nullptr);
    QHBoxLayout *row() const { return m_row; }

protected:
    void resizeEvent(QResizeEvent *event) override;

private:
    QHBoxLayout *m_row;
};

// Load a subreddit's posts, tick some, and save them.
class PostsPage : public QWidget
{
    Q_OBJECT

public:
    explicit PostsPage(AppController *app, QWidget *parent = nullptr);

protected:
    void resizeEvent(QResizeEvent *event) override;

private:
    void syncPosts();
    void syncState();

    AppController *m_app;
    ScrollPage *m_page;
    ComboBox *m_count;
    Button *m_load, *m_invert, *m_save;
    EmptyState *m_empty;
    PostRow *m_heading;
    QVBoxLayout *m_list;
    QList<PostRow *> m_rows;
    ActionBar *m_actions;
    CheckBox *m_all;
    bool m_table = false;
};

// Save the first posts of a ranking, without picking.
class BatchPage : public ScrollPage
{
    Q_OBJECT

public:
    explicit BatchPage(AppController *app, QWidget *parent = nullptr);
};

// Save one post from its link.
class LinkPage : public ScrollPage
{
    Q_OBJECT

public:
    explicit LinkPage(AppController *app, QWidget *parent = nullptr);
};

class RequestRow;

// Starred or History: batch requests to run again, alone or together.
class RequestsPage : public QWidget
{
    Q_OBJECT

public:
    RequestsPage(AppController *app, bool starred, QWidget *parent = nullptr);

signals:
    void editing(); // a request was copied into the Batch page

private:
    void sync();
    void importStarred();
    void exportStarred();

    AppController *m_app;
    const bool m_starred;
    Button *m_import = nullptr, *m_export = nullptr, *m_clear = nullptr;
    EmptyState *m_empty;
    QVBoxLayout *m_list;
    QList<RequestRow *> m_rows;
    ActionBar *m_actions;
    Button *m_run;
};

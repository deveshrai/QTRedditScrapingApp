// The app's state and its jobs: what the window shows, what the worker thread is doing, and
// History and Starred.
//
// A job runs on its own thread with its own RedditScraper and talks to the window only through
// JobContext, whose calls arrive here on the window's thread.
#pragma once

#include "rowmodel.h"
#include "scraper.h"
#include "settings.h"

#include <QSet>
#include <QThread>
#include <QTimer>
#include <QUrl>
#include <functional>

class AppController;
class McpServer;

class JobContext
{
public:
    JobContext(AppController *app, const CancelFlag &cancel) : m_app(app), cancel(cancel) { }
    void log(const QString &line) const;
    void status(const QString &text) const;
    void progress(int done, int total) const;
    void posts(const QList<Post> &posts) const;
    void saved(const SavedFile &file, bool single = false) const;

private:
    AppController *m_app;

public:
    const CancelFlag cancel;
};

class AppController : public QObject
{
    Q_OBJECT

    Q_PROPERTY(Settings *form READ form CONSTANT)
    Q_PROPERTY(RowModel *posts READ posts CONSTANT)
    Q_PROPERTY(RowModel *starred READ starred CONSTANT)
    Q_PROPERTY(RowModel *history READ history CONSTANT)
    Q_PROPERTY(RowModel *saved READ saved CONSTANT)
    Q_PROPERTY(RowModel *log READ log CONSTANT)

    Q_PROPERTY(QStringList sorts READ sorts NOTIFY formChanged)
    Q_PROPERTY(QStringList times READ times CONSTANT)
    Q_PROPERTY(QStringList sites READ sites CONSTANT)
    Q_PROPERTY(bool timeEnabled READ timeEnabled NOTIFY formChanged)
    Q_PROPERTY(bool usesApi READ usesApi NOTIFY formChanged)
    Q_PROPERTY(QString outLabel READ outLabel NOTIFY formChanged)

    Q_PROPERTY(int selectedCount READ selectedCount NOTIFY stateChanged)
    Q_PROPERTY(int pickedCount READ pickedCount NOTIFY stateChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY stateChanged)
    Q_PROPERTY(bool failed READ failed NOTIFY stateChanged)
    Q_PROPERTY(QString status READ status NOTIFY stateChanged)
    Q_PROPERTY(double progress READ progress NOTIFY stateChanged)
    Q_PROPERTY(bool indeterminate READ indeterminate NOTIFY stateChanged)
    Q_PROPERTY(QString lastName READ lastName NOTIFY stateChanged)
    Q_PROPERTY(QString lastFolder READ lastFolder NOTIFY stateChanged)
    Q_PROPERTY(QString lastPath READ lastPath NOTIFY stateChanged)
    Q_PROPERTY(QString mcpUrl READ mcpUrl NOTIFY stateChanged)
    Q_PROPERTY(QString mcpNote READ mcpNote NOTIFY stateChanged)

    Q_PROPERTY(bool mobile READ mobile CONSTANT)
    Q_PROPERTY(bool hasBuiltinKey READ hasBuiltinKey CONSTANT)
    Q_PROPERTY(QString version READ version CONSTANT)

public:
    explicit AppController(QObject *parent = nullptr);
    ~AppController() override;

    Settings *form() { return &m_form; }
    RowModel *posts() { return &m_postRows; }
    RowModel *starred() { return &m_starredRows; }
    RowModel *history() { return &m_historyRows; }
    RowModel *saved() { return &m_savedRows; }
    RowModel *log() { return &m_logRows; }

    bool searching() const { return !m_form.query.trimmed().isEmpty(); }
    QStringList sorts() const { return searching() ? searchSorts() : browseSorts(); }
    QStringList times() const { return timeFilters(); }
    QStringList sites() const { return siteList(); }
    bool timeEnabled() const { return searching() || sortUsesTime(m_form.sort); }
    bool usesApi() const { return siteMode(normalizeSite(m_form.site)) == QLatin1StringView("api"); }
    QString outLabel() const;

    int selectedCount() const { return int(m_checked.size()); }
    int pickedCount() const { return int(pickedRequests().size()); }
    bool busy() const { return m_busy; }
    bool failed() const { return !m_jobError.isEmpty(); }
    QString status() const { return m_status; }
    double progress() const { return m_total > 0 ? double(m_done) / m_total : 0; }
    bool indeterminate() const { return m_total == 0; }
    QString lastName() const { return m_last.name; }
    QString lastFolder() const { return m_last.folder; }
    QString lastPath() const { return m_last.path; }
    QString mcpUrl() const;
    QString mcpNote() const { return m_mcpNote; }
    bool mobile() const;
    bool hasBuiltinKey() const;
    QString version() const { return QStringLiteral(APP_VERSION); }

    // Runs one MCP tool (mcptools.cpp). Throws a QString with what the model is told.
    QJsonValue callTool(const QString &tool, const QJsonObject &args);

public slots:
    // The form
    void setQuery(const QString &query);
    void pickSort(const QString &sort);
    void pickTime(const QString &time);
    void setBatchRange(const QString &from, const QString &to);

    // Posts
    void loadPosts();
    void togglePost(int row);
    void selectAll(bool on);
    void invertSelection();
    void downloadSelected();

    // Batch, Starred and History
    void startBatch();
    void starCurrent();
    void toggleRequest(bool starred, int row);
    void toggleStar(bool starred, int row);
    void editRequest(bool starred, int row);
    void forgetRequest(int row);
    void clearHistory();
    void clearPicked();
    void runPicked();
    void exportStarred(const QUrl &file);
    void importStarred(const QUrl &file);
    void shareStarred(); // mobile: writes the file to the output folder and shares it

    // Link
    void getPdf();
    void pasteLink();

    // Files
    void setOutFolder(const QUrl &folder);
    void openFile(const QString &path);
    void revealFile(const QString &path); // on mobile: shares it

    void cancel();

    // MCP
    void setMcpEnabled(bool on);
    void newMcpToken();
    void copyMcpCommand();

signals:
    void formChanged();
    void stateChanged();
    void errorOccurred(const QString &message);
    void notice(const QString &message); // a short confirmation

private:
    friend class JobContext;
    using Job = std::function<QString(RedditScraper &, const JobContext &)>; // returns the closing line

    void startJob(const QString &status, const Job &job);
    void finishJob(const QString &status, const QString &error);
    void appendLog(const QString &line);
    void addSaved(const SavedFile &file, bool single);
    void fail(const QString &message);
    void setStatus(const QString &status);
    void saveSoon() { m_saveTimer.start(); }

    void setPosts(const QList<Post> &posts);
    void syncPosts();
    void syncRequests();

    bool readSub(QString *sub); // false after showing why not
    QString outDir() const;
    ScraperOptions scraperOptions() const;
    SaveOptions saveOptions() const;

    bool currentRequest(BatchRequest *request);
    void runRequests(const QList<BatchRequest> &requests);
    void remember(const BatchRequest &request);
    bool isStarred(const BatchRequest &request) const;
    const QList<BatchRequest> &requests(bool starred) const { return starred ? m_form.starred : m_form.history; }
    QList<BatchRequest> pickedRequests() const;
    int addStarred(const QList<BatchRequest> &list); // returns how many were new

    void updateMcp();

    // mcptools.cpp
    void applyForm(const QJsonObject &args);
    BatchRequest requestFrom(const QJsonObject &args) const;
    QJsonObject stateJson() const;
    QJsonObject settingsJson() const;

    Settings m_form;
    QTimer m_saveTimer;
    RowModel m_postRows, m_starredRows, m_historyRows, m_savedRows, m_logRows;

    QList<Post> m_posts;
    QSet<QString> m_checked; // full names of the ticked posts
    QSet<QString> m_picked; // "s:" or "h:" + key of the ticked requests
    SavedFile m_last;
    bool m_sortTouched = false, m_timeTouched = false;

    QThread *m_thread = nullptr;
    CancelFlag m_cancel;
    bool m_busy = false;
    int m_done = 0, m_total = 0;
    QString m_status = QStringLiteral("Ready.");
    QString m_jobError;
    QString m_lastError; // for MCP: what the last call to fail() said

    McpServer *m_mcp = nullptr;
    QString m_mcpNote;
};

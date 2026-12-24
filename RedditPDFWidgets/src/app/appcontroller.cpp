#include "appcontroller.h"
#include "credentials.h"
#include "mcpserver.h"
#include "platform.h"
#include "zipwriter.h"

#include <QClipboard>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <algorithm>

using namespace Qt::StringLiterals;

constexpr int kHistorySize = 20;
constexpr int kLogSize = 2000;

// Messages from the worker -----------------------------------------------------------------------

template<typename F>
static void post(AppController *app, F f)
{
    QMetaObject::invokeMethod(app, std::move(f), Qt::QueuedConnection);
}

void JobContext::log(const QString &line) const
{
    post(m_app, [app = m_app, line] { app->appendLog(line); });
}

void JobContext::status(const QString &text) const
{
    post(m_app, [app = m_app, text] { app->setStatus(text); });
}

void JobContext::progress(int done, int total) const
{
    post(m_app, [app = m_app, done, total] {
        app->m_done = done;
        app->m_total = total;
        emit app->stateChanged();
    });
}

void JobContext::posts(const QList<Post> &posts) const
{
    post(m_app, [app = m_app, posts] { app->setPosts(posts); });
}

void JobContext::saved(const SavedFile &file, bool single) const
{
    post(m_app, [app = m_app, file, single] { app->addSaved(file, single); });
}

// Job code (worker thread) -----------------------------------------------------------------------

// Writes <folder>.zip next to the folder, with everything in it.
static void zipFolder(const JobContext &ctx, const QString &out, const QString &folder)
{
    const QDir dir(out + u'/' + folder);
    QStringList files;
    const QStringList names = dir.entryList(QDir::Files, QDir::Name);
    for (const QString &name : names)
        files << dir.filePath(name);
    if (files.isEmpty())
        return;
    ctx.status("Zipping "_L1 + folder + u'…');
    const QString name = folder + ".zip"_L1, path = out + u'/' + name;
    const QString error = writeZip(path, folder, files);
    if (error.isEmpty())
        ctx.saved({name, out, path});
    else
        ctx.log(u"✘ Couldn't make "_s + name + ": "_L1 + error);
}

struct Tally
{
    int saved = 0, failed = 0;
};

static QString finished(const Tally &t, const QString &where)
{
    return u"Finished: %1 saved, %2 failed → %3"_s.arg(t.saved).arg(t.failed).arg(Platform::displayPath(where));
}

// Saves the chosen posts into one folder.
static Tally download(RedditScraper &s, const JobContext &ctx, const QList<Post> &chosen, const QString &folder, const QString &out,
                      const SaveOptions &save, bool zip, const QString &prefix)
{
    Tally t;
    const int total = int(chosen.size());
    ctx.progress(0, total);
    for (int i = 0; i < total; ++i) {
        const Post &p = chosen.at(i);
        ctx.cancel.check();
        ctx.status(u"%1[%2/%3] "_s.arg(prefix).arg(i + 1).arg(total) + takeChars(p.title, 70));
        try {
            ctx.saved(s.savePdf(p, folder, out, save));
            ++t.saved;
        } catch (const ScrapeError &e) {
            if (e.cancelled)
                throw;
            ctx.log(u"✘ #%1 "_s.arg(p.rank) + takeChars(p.title, 60) + u" — "_s + e.message);
            ++t.failed;
        }
        ctx.progress(i + 1, total);
        if (i + 1 < total)
            s.sleep(s.delay());
    }
    if (zip && t.saved)
        zipFolder(ctx, out, folder);
    return t;
}

// Fetches one request's ranking and saves its range. Returns the folder through *folder.
static Tally runRequest(RedditScraper &s, const JobContext &ctx, const BatchRequest &r, const QString &out, const SaveOptions &save, bool zip,
                        const QString &prefix, QString *folder)
{
    ctx.progress(0, 0);
    ctx.status(prefix + u"Fetching r/%1 up to post %2…"_s.arg(r.sub).arg(r.to));
    const QList<Post> found = s.fetchPosts(r.sub, r.sort, r.time, r.to, [&](int d, int t) { ctx.progress(d, t); }, r.query);
    const QList<Post> chosen = found.mid(r.from - 1, r.to - r.from + 1);
    if (chosen.isEmpty())
        throw ScrapeError{u"r/%1 only has %2 posts here; nothing in %3–%4."_s.arg(r.sub).arg(found.size()).arg(r.from).arg(r.to)};
    *folder = datedFolder("r_"_L1 + r.sub + u'_' + runTag(r.sort, r.time, r.query));
    return download(s, ctx, chosen, *folder, out, save, zip, prefix);
}

// The controller --------------------------------------------------------------------------------------

AppController::AppController(QObject *parent)
    : QObject(parent),
      m_postRows({"rank", "title", "score", "comments", "author", "stickied", "checked"}, this),
      m_starredRows({"label", "picked", "starred"}, this),
      m_historyRows({"label", "picked", "starred"}, this),
      m_savedRows({"name", "folder", "path"}, this),
      m_logRows({"line"}, this)
{
    m_form.load();
    m_saveTimer.setSingleShot(true);
    m_saveTimer.setInterval(400);
    connect(&m_saveTimer, &QTimer::timeout, this, [this] { m_form.save(); });
    connect(&m_form, &Settings::changed, this, [this] {
        saveSoon();
        emit formChanged();
    });
    // Mobile systems may end the app any time after it leaves the screen.
    connect(qGuiApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
        if (state != Qt::ApplicationActive && m_saveTimer.isActive()) {
            m_saveTimer.stop();
            m_form.save();
        }
    });
    syncRequests();
    updateMcp();
}

AppController::~AppController()
{
    m_cancel.cancel();
    if (m_thread) {
        m_thread->wait();
        delete m_thread;
    }
    m_form.save();
}

bool AppController::mobile() const
{
    return Platform::isMobile();
}

bool AppController::hasBuiltinKey() const
{
    return !builtinClientId().isEmpty();
}

QString AppController::outDir() const
{
    return m_form.outDir.isEmpty() ? Platform::defaultOutDir() : m_form.outDir;
}

QString AppController::outLabel() const
{
    return Platform::displayPath(outDir());
}

void AppController::setStatus(const QString &status)
{
    m_status = status;
    emit stateChanged();
}

void AppController::fail(const QString &message)
{
    m_lastError = message;
    emit errorOccurred(message);
}

void AppController::appendLog(const QString &line)
{
    m_logRows.insertRow(m_logRows.count(), {line});
    while (m_logRows.count() > kLogSize)
        m_logRows.removeFirst();
}

void AppController::addSaved(const SavedFile &file, bool single)
{
    appendLog(u"✔ "_s + file.name);
    m_savedRows.insertRow(0, {file.name, Platform::displayPath(file.folder), file.path});
    if (single)
        m_last = {file.name, Platform::displayPath(file.folder), file.path};
    emit stateChanged();
}

// Jobs --------------------------------------------------------------------------------------------------

ScraperOptions AppController::scraperOptions() const
{
    ScraperOptions o;
    o.base = normalizeSite(m_form.site);
    // What was typed in Settings, else the key this build was made with. A typed ID without a
    // secret is an "installed app", so the built-in secret only goes with the built-in ID.
    o.clientId = m_form.clientId.trimmed();
    o.clientSecret = m_form.clientSecret.trimmed();
    if (o.clientId.isEmpty()) {
        o.clientId = builtinClientId();
        o.clientSecret = builtinClientSecret();
    }
    o.cookies = m_form.cookie.trimmed();
    return o;
}

SaveOptions AppController::saveOptions() const
{
    return {m_form.paper, m_form.headerFooter, m_form.manyComments, m_form.images};
}

void AppController::startJob(const QString &status, const Job &job)
{
    if (m_busy)
        return;
    m_cancel = CancelFlag();
    m_jobError.clear();
    m_busy = true;
    m_done = m_total = 0;
    setStatus(status);
    Platform::keepAwake(true);

    delete m_thread;
    m_thread = QThread::create([this, job, options = scraperOptions(), ctx = JobContext(this, m_cancel)] {
        QString closing, error;
        try {
            RedditScraper scraper(options, [&](const QString &line) { ctx.log(line); }, ctx.cancel);
            closing = job(scraper, ctx);
        } catch (const ScrapeError &e) {
            (e.cancelled ? closing : error) = e.message;
        } catch (const std::exception &e) {
            error = QString::fromLocal8Bit(e.what());
        }
        post(this, [this, closing, error] { finishJob(closing, error); });
    });
    m_thread->start();
}

void AppController::finishJob(const QString &status, const QString &error)
{
    m_thread->wait();
    m_busy = false;
    m_done = m_total = 0;
    m_jobError = error;
    Platform::keepAwake(false);
    appendLog(error.isEmpty() ? status : "ERROR: "_L1 + error);
    setStatus(error.isEmpty() ? status : error.section(u'\n', 0, 0));
    if (!error.isEmpty())
        emit errorOccurred(error);
}

void AppController::cancel()
{
    if (!m_busy)
        return;
    m_cancel.cancel();
    setStatus(u"Cancelling…"_s);
}

// The form -------------------------------------------------------------------------------------------------

void AppController::setQuery(const QString &query)
{
    const bool was = searching();
    m_form.query = query;
    if (was != searching()) {
        // Searching has its own sorts; switch to the usual ones unless one was picked by hand.
        if (!m_sortTouched || !sorts().contains(m_form.sort))
            m_form.sort = searching() ? u"relevance"_s : u"hot"_s;
        if (!m_timeTouched)
            m_form.time = searching() ? u"all"_s : u"week"_s;
    }
    emit m_form.changed();
}

void AppController::pickSort(const QString &sort)
{
    m_sortTouched = true;
    m_form.setProperty("sort", sort);
}

void AppController::pickTime(const QString &time)
{
    m_timeTouched = true;
    m_form.setProperty("time", time);
}

void AppController::setBatchRange(const QString &from, const QString &to)
{
    m_form.batchPreset = 0;
    m_form.batchFrom = from;
    m_form.batchTo = to;
    emit m_form.changed();
}

bool AppController::readSub(QString *sub)
{
    try {
        *sub = cleanSubreddit(m_form.sub);
        return true;
    } catch (const ScrapeError &e) {
        fail(e.message);
        return false;
    }
}

// Posts --------------------------------------------------------------------------------------------------------

void AppController::setPosts(const QList<Post> &posts)
{
    m_posts = posts;
    m_checked.clear();
    syncPosts();
}

void AppController::syncPosts()
{
    QList<RowModel::Row> rows;
    for (const Post &p : std::as_const(m_posts))
        rows.append({p.rank, p.title, p.score, p.comments, p.author, p.stickied, m_checked.contains(p.fullname)});
    m_postRows.setRows(rows);
    emit stateChanged();
}

void AppController::loadPosts()
{
    QString sub;
    if (m_busy || !readSub(&sub))
        return;
    const QString query = m_form.query.trimmed();
    startJob(query.isEmpty() ? u"Loading r/%1…"_s.arg(sub) : u"Searching r/%1 for \"%2\"…"_s.arg(sub, query),
             [sub, query, sort = m_form.sort, time = m_form.time, count = m_form.loadCount](RedditScraper &s, const JobContext &ctx) {
                 const QList<Post> found = s.fetchPosts(sub, sort, time, count, [&](int d, int t) { ctx.progress(d, t); }, query);
                 ctx.posts(found);
                 return u"Loaded %1 posts from r/%2."_s.arg(found.size()).arg(sub);
             });
}

void AppController::togglePost(int row)
{
    if (row < 0 || row >= m_posts.size())
        return;
    const QString key = m_posts.at(row).fullname;
    if (!m_checked.remove(key))
        m_checked.insert(key);
    syncPosts();
}

void AppController::selectAll(bool on)
{
    m_checked.clear();
    if (on)
        for (const Post &p : std::as_const(m_posts))
            m_checked.insert(p.fullname);
    syncPosts();
}

void AppController::invertSelection()
{
    QSet<QString> inverted;
    for (const Post &p : std::as_const(m_posts))
        if (!m_checked.contains(p.fullname))
            inverted.insert(p.fullname);
    m_checked = inverted;
    syncPosts();
}

void AppController::downloadSelected()
{
    QString sub;
    if (m_busy || !readSub(&sub))
        return;
    QList<Post> chosen;
    for (const Post &p : std::as_const(m_posts))
        if (m_checked.contains(p.fullname))
            chosen.append(p);
    if (chosen.isEmpty()) {
        fail(u"Tick at least one post first."_s);
        return;
    }
    const QString folder = datedFolder("r_"_L1 + sub + u'_' + runTag(m_form.sort, m_form.time, m_form.query.trimmed()));
    startJob(u"Starting…"_s, [=, out = outDir(), save = saveOptions(), zip = m_form.zip](RedditScraper &s, const JobContext &ctx) {
        const Tally t = download(s, ctx, chosen, folder, out, save, zip, {});
        return finished(t, out + u'/' + folder);
    });
}

// Batch, Starred and History --------------------------------------------------------------------------------------

bool AppController::currentRequest(BatchRequest *r)
{
    if (!readSub(&r->sub))
        return false;
    r->from = m_form.batchPreset ? 1 : m_form.batchFrom.trimmed().toInt();
    r->to = m_form.batchPreset ? m_form.batchPreset : m_form.batchTo.trimmed().toInt();
    if (r->from < 1 || r->to < r->from || r->to > 1000) {
        fail(u"The range must satisfy 1 ≤ from ≤ to ≤ 1000."_s);
        return false;
    }
    r->sort = m_form.sort;
    r->time = m_form.time;
    r->query = m_form.query.trimmed();
    return true;
}

void AppController::startBatch()
{
    BatchRequest r;
    if (!m_busy && currentRequest(&r))
        runRequests({r});
}

void AppController::starCurrent()
{
    BatchRequest r;
    if (!currentRequest(&r))
        return;
    addStarred({r});
    emit notice("Starred: "_L1 + r.label());
}

// Runs requests one after another in a single job, each into its own dated folder.
void AppController::runRequests(const QList<BatchRequest> &requests)
{
    if (requests.isEmpty() || m_busy)
        return;
    for (auto it = requests.crbegin(); it != requests.crend(); ++it)
        remember(*it);
    syncRequests();
    startJob(u"Starting…"_s, [requests, out = outDir(), save = saveOptions(), zip = m_form.zip](RedditScraper &s, const JobContext &ctx) {
        QString folder;
        if (requests.size() == 1) {
            const Tally t = runRequest(s, ctx, requests.first(), out, save, zip, {}, &folder);
            return finished(t, out + u'/' + folder);
        }
        Tally sum;
        int failedRequests = 0;
        for (int i = 0; i < requests.size(); ++i) {
            const BatchRequest &r = requests.at(i);
            const QString prefix = u"[%1/%2] "_s.arg(i + 1).arg(requests.size());
            ctx.log(u"▶ "_s + prefix + r.label());
            try {
                const Tally t = runRequest(s, ctx, r, out, save, zip, prefix, &folder);
                sum.saved += t.saved;
                sum.failed += t.failed;
            } catch (const ScrapeError &e) {
                if (e.cancelled)
                    throw;
                ++failedRequests;
                ctx.log(u"✘ "_s + r.label() + u" — "_s + e.message);
            }
            if (i + 1 < requests.size())
                s.sleep(s.delay());
        }
        QString line = u"Ran %1 requests: %2 saved, %3 failed"_s.arg(requests.size()).arg(sum.saved).arg(sum.failed);
        if (failedRequests)
            line += u", %1 request%2 failed"_s.arg(failedRequests).arg(failedRequests == 1 ? QString() : u"s"_s);
        return line + u" → "_s + Platform::displayPath(out);
    });
}

void AppController::remember(const BatchRequest &request)
{
    m_form.history.removeIf([&](const BatchRequest &r) { return r.key() == request.key(); });
    m_form.history.prepend(request);
    if (m_form.history.size() > kHistorySize)
        m_form.history.resize(kHistorySize);
}

bool AppController::isStarred(const BatchRequest &request) const
{
    return std::any_of(m_form.starred.begin(), m_form.starred.end(), [&](const BatchRequest &r) { return r.key() == request.key(); });
}

int AppController::addStarred(const QList<BatchRequest> &list)
{
    int added = 0;
    for (const BatchRequest &r : list) {
        if (!isStarred(r)) {
            m_form.starred.append(r);
            ++added;
        }
    }
    syncRequests();
    return added;
}

// Shows both lists, forgets ticks on requests that are gone, and saves.
void AppController::syncRequests()
{
    QSet<QString> keys;
    const auto rows = [&](const QList<BatchRequest> &list, QLatin1StringView prefix) {
        QList<RowModel::Row> out;
        for (const BatchRequest &r : list) {
            const QString key = prefix + r.key();
            keys.insert(key);
            out.append({r.label(), m_picked.contains(key), isStarred(r)});
        }
        return out;
    };
    m_starredRows.setRows(rows(m_form.starred, "s:"_L1));
    m_historyRows.setRows(rows(m_form.history, "h:"_L1));
    m_picked.intersect(keys);
    saveSoon();
    emit stateChanged();
}

QList<BatchRequest> AppController::pickedRequests() const
{
    QList<BatchRequest> out;
    QSet<QString> seen;
    const auto collect = [&](const QList<BatchRequest> &list, QLatin1StringView prefix) {
        for (const BatchRequest &r : list) {
            const QString key = r.key();
            if (m_picked.contains(prefix + key) && !seen.contains(key)) {
                seen.insert(key);
                out.append(r);
            }
        }
    };
    collect(m_form.starred, "s:"_L1);
    collect(m_form.history, "h:"_L1);
    return out;
}

void AppController::toggleRequest(bool starred, int row)
{
    if (row < 0 || row >= requests(starred).size())
        return;
    const QString key = (starred ? "s:"_L1 : "h:"_L1) + requests(starred).at(row).key();
    if (!m_picked.remove(key))
        m_picked.insert(key);
    syncRequests();
}

void AppController::toggleStar(bool starred, int row)
{
    if (row < 0 || row >= requests(starred).size())
        return;
    const BatchRequest request = requests(starred).at(row);
    if (isStarred(request))
        m_form.starred.removeIf([&](const BatchRequest &r) { return r.key() == request.key(); });
    else
        m_form.starred.append(request);
    syncRequests();
}

// Copies a request into the form, to adjust it before running.
void AppController::editRequest(bool starred, int row)
{
    if (row < 0 || row >= requests(starred).size())
        return;
    const BatchRequest r = requests(starred).at(row);
    m_form.sub = r.sub;
    m_form.query = r.query;
    m_form.sort = r.sort;
    m_form.time = r.time;
    m_sortTouched = m_timeTouched = true;
    m_form.batchPreset = r.from == 1 && (r.to == 25 || r.to == 50 || r.to == 100) ? r.to : 0;
    if (!m_form.batchPreset) {
        m_form.batchFrom = QString::number(r.from);
        m_form.batchTo = QString::number(r.to);
    }
    emit m_form.changed();
}

void AppController::forgetRequest(int row)
{
    if (row < 0 || row >= m_form.history.size())
        return;
    m_form.history.removeAt(row);
    syncRequests();
}

void AppController::clearHistory()
{
    m_form.history.clear();
    syncRequests();
}

void AppController::clearPicked()
{
    m_picked.clear();
    syncRequests();
}

void AppController::runPicked()
{
    const QList<BatchRequest> picked = pickedRequests();
    if (picked.isEmpty())
        fail(u"Tick at least one request first."_s);
    else
        runRequests(picked);
}

// Pickers give file: addresses on computers and content: ones on Android; QFile reads both.
static QString pathOf(const QUrl &url)
{
    return url.isLocalFile() ? url.toLocalFile() : url.toString();
}

void AppController::exportStarred(const QUrl &url)
{
    QString path = pathOf(url);
    if (url.isLocalFile() && !path.endsWith(".json"_L1, Qt::CaseInsensitive))
        path += ".json"_L1;
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(starredToJson(m_form.starred)) < 0) {
        fail(u"Couldn't write %1: %2"_s.arg(path, f.errorString()));
        return;
    }
    emit notice(u"Exported %1 starred."_s.arg(m_form.starred.size()));
}

void AppController::importStarred(const QUrl &url)
{
    QFile f(pathOf(url));
    if (!f.open(QIODevice::ReadOnly)) {
        fail(u"Couldn't read %1: %2"_s.arg(pathOf(url), f.errorString()));
        return;
    }
    int skipped = 0;
    QString error;
    const QList<BatchRequest> list = starredFromJson(f.readAll(), &skipped, &error);
    if (!error.isEmpty()) {
        fail(error);
        return;
    }
    const int added = addStarred(list);
    emit notice(u"Imported %1 starred"_s.arg(added) + (skipped ? u" (%1 skipped: not valid requests)"_s.arg(skipped) : QString()) + u'.');
}

void AppController::shareStarred()
{
    const QString path = outDir() + "/reddit-pdf-starred.json"_L1;
    QDir().mkpath(outDir());
    exportStarred(QUrl::fromLocalFile(path));
    if (QFile::exists(path))
        revealFile(path);
}

// Link ---------------------------------------------------------------------------------------------------------------

void AppController::getPdf()
{
    if (m_busy)
        return;
    const QString link = m_form.link.trimmed();
    if (link.isEmpty()) {
        fail(u"Paste a link to a Reddit post first."_s);
        return;
    }
    m_last = {};
    startJob(u"Loading the post…"_s, [link, out = outDir(), save = saveOptions(), zip = m_form.zip](RedditScraper &s, const JobContext &ctx) {
        const Post p = s.resolveLink(link);
        ctx.log("Post "_L1 + p.id() + ": "_L1 + p.url);
        const SavedFile file = s.savePdf(p, {}, out, save);
        ctx.saved(file, true);
        if (zip)
            zipFolder(ctx, out, QFileInfo(file.path).dir().dirName());
        return QString("Saved "_L1 + file.name);
    });
}

void AppController::pasteLink()
{
    const QString text = QGuiApplication::clipboard()->text().trimmed();
    if (text.isEmpty())
        fail(u"There's no text on the clipboard."_s);
    else
        m_form.setProperty("link", text);
}

// Files ----------------------------------------------------------------------------------------------------------------

void AppController::setOutFolder(const QUrl &folder)
{
    m_form.setProperty("outDir", folder.isEmpty() ? QString() : folder.toLocalFile());
}

void AppController::openFile(const QString &path)
{
    if (const QString error = Platform::openFile(path); !error.isEmpty())
        fail(error);
}

void AppController::revealFile(const QString &path)
{
    if (const QString error = mobile() ? Platform::shareFile(path) : Platform::revealFile(path); !error.isEmpty())
        fail(error);
}

// MCP ------------------------------------------------------------------------------------------------------------------------

// Starts or stops the MCP server to match the setting, and shows how to reach it.
void AppController::updateMcp()
{
    delete m_mcp;
    m_mcp = nullptr;
    m_mcpNote.clear();
    if (m_form.mcpEnabled) {
        if (m_form.mcpToken.isEmpty())
            m_form.mcpToken = McpServer::newToken();
        m_mcp = new McpServer(m_form.mcpToken, [this](const QString &tool, const QJsonObject &args) { return callTool(tool, args); }, this);
        const QString error = m_mcp->listen(quint16(m_form.mcpPort));
        if (error.isEmpty()) {
            m_mcpNote = u"Listening for AI assistants on this device only."_s;
        } else {
            delete m_mcp;
            m_mcp = nullptr;
            m_form.mcpEnabled = false;
            m_mcpNote = error;
        }
    }
    emit m_form.changed();
    emit stateChanged();
}

QString AppController::mcpUrl() const
{
    return m_mcp ? u"http://127.0.0.1:%1/mcp"_s.arg(m_form.mcpPort) : QString();
}

void AppController::setMcpEnabled(bool on)
{
    m_form.mcpEnabled = on;
    updateMcp();
}

void AppController::newMcpToken()
{
    m_form.mcpToken = McpServer::newToken();
    updateMcp();
    emit notice(u"New token made. Assistants that use the old one must be set up again."_s);
}

void AppController::copyMcpCommand()
{
    QGuiApplication::clipboard()->setText(u"claude mcp add --transport http reddit-pdf %1 --header \"Authorization: Bearer %2\""_s
                                              .arg(mcpUrl(), m_form.mcpToken));
    emit notice(u"Copied. Paste it in a terminal to add this app to Claude Code."_s);
}

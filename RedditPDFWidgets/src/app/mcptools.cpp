// The MCP tools. They run on the window's thread, against the same state and through the same
// functions as the buttons, so whatever a model does shows in the window.
#include "appcontroller.h"
#include "mcpserver.h"
#include "platform.h"

#include <QFile>
#include <QJsonDocument>

using namespace Qt::StringLiterals;

// The list of tools, as MCP describes them.
QJsonArray McpServer::toolList()
{
    static const QJsonArray list = [] {
        const QByteArray request = R"j("sub":{"type":"string","description":"Subreddit, with or without r/"},
"sort":{"type":"string","enum":["hot","new","top","rising","controversial","relevance","comments"],"description":"hot/new/top/rising/controversial when browsing; relevance/hot/new/top/comments when searching"},
"time":{"type":"string","enum":["hour","day","week","month","year","all"],"description":"For top, controversial and searches"},
"query":{"type":"string","description":"Search inside the subreddit (empty = just browse)"},
"from":{"type":"integer","minimum":1},"to":{"type":"integer","maximum":1000})j";
        struct Tool
        {
            const char *name, *description;
            QByteArray properties;
            const char *required = nullptr;
        };
        const Tool tools[] = {
            {"get_state", "Everything about the app now: whether a job is running (busy), the status line, progress, the form, how many posts are loaded/selected, starred/history counts, the output folder, the last error and the last PDFs saved.", ""},
            {"wait_idle", "Wait until the running job finishes (or the timeout), then return get_state.", R"j("timeout_seconds":{"type":"number","description":"Default 60, at most 600"})j"},
            {"get_log", "The app's log lines, newest last.", R"j("tail":{"type":"integer","description":"How many lines (default 50)"})j"},
            {"cancel", "Cancel the running job.", ""},
            {"set_form", "Fill in the Posts/Batch form fields without running anything. Leave out what should stay. Same fields the window has.", request + R"j(,"load_n":{"type":"integer","description":"How many posts load_posts fetches (25-200)"},"batch_preset":{"type":"integer","enum":[0,25,50,100],"description":"0 = use from/to; otherwise posts 1..N"},"link":{"type":"string","description":"Link for the Link page"})j"},
            {"load_posts", "Posts page: load posts of a subreddit (optionally searching it) into the list. Starts a job: then wait_idle. Accepts the set_form fields, which are applied first.", request + R"j(,"load_n":{"type":"integer"})j"},
            {"list_posts", "The loaded posts: rank, id, title, author, score, comments, url, stickied, selected.", ""},
            {"select_posts", "Choose which loaded posts to download. mode: all, none or invert; or ranks: the rank numbers from list_posts (replaces the selection unless add is true).", R"j("mode":{"type":"string","enum":["all","none","invert"]},"ranks":{"type":"array","items":{"type":"integer"}},"add":{"type":"boolean"})j"},
            {"download_selected", "Save the selected posts as PDFs into a new dated folder. Starts a job: then wait_idle.", ""},
            {"run_batch", "Batch page: download posts from..to of a subreddit's ranking, without loading the list first. Starts a job: then wait_idle. Also adds the request to History.", request, "sub"},
            {"get_pdf", "Link page: save one post from its link (reddit.com, old.reddit.com, redd.it, /s/ share links, or a post id). Starts a job: then wait_idle.", R"j("link":{"type":"string"})j", "link"},
            {"list_requests", "Starred (list=starred) or History (list=history) requests, each with index, request fields, label, starred, picked.", R"j("list":{"type":"string","enum":["starred","history"]})j", "list"},
            {"star_request", "Add a request to Starred (no run).", request, "sub"},
            {"unstar_request", "Remove a request from Starred, by its index in list_requests.", R"j("index":{"type":"integer"})j", "index"},
            {"remove_history", "Remove one History entry by index, or all of them with all=true.", R"j("index":{"type":"integer"},"all":{"type":"boolean"})j"},
            {"run_requests", "Run saved requests together (one job, a dated folder each): by index from Starred or History. Starts a job: then wait_idle.", R"j("list":{"type":"string","enum":["starred","history"]},"indexes":{"type":"array","items":{"type":"integer"},"description":"Default: all of that list"})j", "list"},
            {"export_starred", "Write the Starred list as JSON to a file (a .json path on this computer).", R"j("path":{"type":"string"})j", "path"},
            {"import_starred", "Merge a starred JSON file into Starred (duplicates and invalid entries are skipped).", R"j("path":{"type":"string"})j", "path"},
            {"get_settings", "The Settings page: site, paper, header_footer, many_comments, images, zip, out_dir (empty = default) and whether an API key/secret/cookie is set (their values are never shown).", ""},
            {"set_settings", "Change Settings. Leave out what should stay. client_id/client_secret/cookie replace the stored values (empty string clears them).", R"j("site":{"type":"string","description":"reddit-api, a Redlib URL, or https://old.reddit.com"},"paper":{"type":"string","enum":["Letter","A4"]},"header_footer":{"type":"boolean"},"many_comments":{"type":"boolean"},"images":{"type":"boolean"},"zip":{"type":"boolean"},"out_dir":{"type":"string","description":"Folder for PDFs; empty = the default"},"client_id":{"type":"string"},"client_secret":{"type":"string"},"cookie":{"type":"string"})j"},
            {"list_saved", "PDFs saved in this session: name, folder, path.", ""},
        };
        QJsonArray out;
        for (const Tool &t : tools) {
            QJsonObject schema{{u"type"_s, u"object"_s}, {u"properties"_s, QJsonDocument::fromJson('{' + t.properties + '}').object()}};
            if (t.required)
                schema.insert(u"required"_s, QJsonArray{QString::fromLatin1(t.required)});
            out.append(QJsonObject{{u"name"_s, QString::fromLatin1(t.name)}, {u"description"_s, QString::fromUtf8(t.description)}, {u"inputSchema"_s, schema}});
        }
        return out;
    }();
    return list;
}

static bool listIsStarred(const QJsonObject &args)
{
    const QString list = args.value("list"_L1).toString();
    if (list != "starred"_L1 && list != "history"_L1)
        throw u"list must be starred or history."_s;
    return list == "starred"_L1;
}

static QString jsonPath(const QJsonObject &args)
{
    const QString path = args.value("path"_L1).toString().trimmed();
    if (!path.endsWith(".json"_L1, Qt::CaseInsensitive))
        throw u"Give a path that ends in .json."_s;
    return path;
}

static void checkOneOf(const QString &what, const QString &value, const QStringList &allowed)
{
    if (!allowed.contains(value))
        throw QString(what + " \""_L1 + value + "\" isn't one of "_L1 + allowed.join(", "_L1) + u'.');
}

QJsonValue AppController::callTool(const QString &tool, const QJsonObject &args)
{
    const auto notBusy = [this] {
        if (m_busy)
            throw u"A job is already running; call wait_idle (or cancel) first."_s;
    };
    // The buttons' functions report through fail(); hand that to the model.
    const auto started = [this](const QString &what) {
        if (!m_lastError.isEmpty())
            throw m_lastError;
        return QJsonObject{{u"started"_s, m_busy}, {u"what"_s, what}, {u"next"_s, u"call wait_idle, then get_state for the result"_s}};
    };
    const int index = args.value("index"_L1).toInt(-1);
    m_lastError.clear();

    if (tool == "get_state"_L1)
        return stateJson();
    if (tool == "get_log"_L1) {
        QJsonArray lines;
        const auto &rows = m_logRows.rows();
        for (qsizetype i = qMax<qsizetype>(0, rows.size() - args.value("tail"_L1).toInt(50)); i < rows.size(); ++i)
            lines.append(rows.at(i).first().toString());
        return lines;
    }
    if (tool == "cancel"_L1) {
        const bool running = m_busy;
        cancel();
        return QJsonObject{{u"cancelling"_s, running}};
    }
    if (tool == "set_form"_L1) {
        applyForm(args);
        return stateJson();
    }
    if (tool == "load_posts"_L1) {
        notBusy();
        applyForm(args);
        loadPosts();
        return started(u"Loading posts"_s);
    }
    if (tool == "list_posts"_L1) {
        QJsonArray out;
        for (const Post &p : std::as_const(m_posts))
            out.append(QJsonObject{{u"rank"_s, p.rank}, {u"id"_s, p.id()}, {u"title"_s, p.title}, {u"author"_s, p.author}, {u"score"_s, p.score},
                                   {u"comments"_s, p.comments}, {u"url"_s, p.url}, {u"stickied"_s, p.stickied},
                                   {u"selected"_s, m_checked.contains(p.fullname)}});
        return out;
    }
    if (tool == "select_posts"_L1) {
        const QString mode = args.value("mode"_L1).toString();
        if (mode == "invert"_L1) {
            invertSelection();
        } else if (!mode.isEmpty()) {
            checkOneOf(u"mode"_s, mode, {u"all"_s, u"none"_s, u"invert"_s});
            selectAll(mode == "all"_L1);
        } else {
            if (!args.value("ranks"_L1).isArray())
                throw u"Give mode or ranks."_s;
            if (!args.value("add"_L1).toBool())
                m_checked.clear();
            QStringList unknown;
            const QJsonArray ranks = args.value("ranks"_L1).toArray();
            for (const QJsonValue &rank : ranks) {
                const auto p = std::find_if(m_posts.cbegin(), m_posts.cend(), [&](const Post &x) { return x.rank == rank.toInt(); });
                if (p == m_posts.cend())
                    unknown << QString::number(rank.toInt());
                else
                    m_checked.insert(p->fullname);
            }
            syncPosts();
            if (!unknown.isEmpty())
                throw QString("No loaded post has rank "_L1 + unknown.join(", "_L1) + "; the others were selected."_L1);
        }
        return QJsonObject{{u"selected"_s, selectedCount()}, {u"loaded"_s, m_posts.size()}};
    }
    if (tool == "download_selected"_L1) {
        notBusy();
        downloadSelected();
        return started(u"Downloading the selected posts"_s);
    }
    if (tool == "run_batch"_L1) {
        notBusy();
        const BatchRequest r = requestFrom(args);
        runRequests({r});
        return started("Running "_L1 + r.label());
    }
    if (tool == "get_pdf"_L1) {
        notBusy();
        m_form.setProperty("link", args.value("link"_L1).toString().trimmed());
        getPdf();
        return started(u"Saving the post"_s);
    }
    if (tool == "list_requests"_L1) {
        const bool starred = listIsStarred(args);
        QJsonArray out;
        for (const BatchRequest &r : requests(starred)) {
            QJsonObject o = r.toJson();
            o.insert("index"_L1, out.size());
            o.insert("label"_L1, r.label());
            o.insert("starred"_L1, isStarred(r));
            o.insert("picked"_L1, m_picked.contains((starred ? "s:"_L1 : "h:"_L1) + r.key()));
            out.append(o);
        }
        return out;
    }
    if (tool == "star_request"_L1) {
        const BatchRequest r = requestFrom(args);
        addStarred({r});
        return QJsonObject{{u"starred"_s, r.label()}, {u"count"_s, m_form.starred.size()}};
    }
    if (tool == "unstar_request"_L1) {
        if (index < 0 || index >= m_form.starred.size())
            throw u"No starred request has that index."_s;
        const QString label = m_form.starred.at(index).label();
        toggleStar(true, index);
        return QJsonObject{{u"removed"_s, label}, {u"count"_s, m_form.starred.size()}};
    }
    if (tool == "remove_history"_L1) {
        if (args.value("all"_L1).toBool())
            clearHistory();
        else if (index < 0 || index >= m_form.history.size())
            throw u"Give the index of a History entry, or all=true."_s;
        else
            forgetRequest(index);
        return QJsonObject{{u"history"_s, m_form.history.size()}};
    }
    if (tool == "run_requests"_L1) {
        notBusy();
        const QList<BatchRequest> list = requests(listIsStarred(args));
        QList<BatchRequest> chosen = list;
        if (args.value("indexes"_L1).isArray()) {
            chosen.clear();
            const QJsonArray indexes = args.value("indexes"_L1).toArray();
            for (const QJsonValue &v : indexes) {
                const int i = v.toInt(-1);
                if (i < 0 || i >= list.size())
                    throw u"No request has index %1."_s.arg(i);
                chosen.append(list.at(i));
            }
        }
        if (chosen.isEmpty())
            throw u"There are no requests to run."_s;
        runRequests(chosen);
        return started(u"Running %1 request(s)"_s.arg(chosen.size()));
    }
    if (tool == "export_starred"_L1) {
        const QString path = jsonPath(args);
        if (m_form.starred.isEmpty())
            throw u"Nothing is starred, so there is nothing to export."_s;
        exportStarred(QUrl::fromLocalFile(path));
        if (!m_lastError.isEmpty())
            throw m_lastError;
        return QJsonObject{{u"exported"_s, m_form.starred.size()}, {u"path"_s, path}};
    }
    if (tool == "import_starred"_L1) {
        const qsizetype before = m_form.starred.size();
        importStarred(QUrl::fromLocalFile(jsonPath(args)));
        if (!m_lastError.isEmpty())
            throw m_lastError;
        return QJsonObject{{u"added"_s, m_form.starred.size() - before}, {u"starred"_s, m_form.starred.size()}};
    }
    if (tool == "get_settings"_L1)
        return settingsJson();
    if (tool == "set_settings"_L1) {
        if (args.contains("paper"_L1))
            checkOneOf(u"paper"_s, args.value("paper"_L1).toString(), {u"Letter"_s, u"A4"_s});
        static const QPair<QLatin1StringView, const char *> names[] = {
            {"site"_L1, "site"}, {"paper"_L1, "paper"}, {"header_footer"_L1, "headerFooter"}, {"many_comments"_L1, "manyComments"},
            {"images"_L1, "images"}, {"zip"_L1, "zip"}, {"out_dir"_L1, "outDir"}, {"client_id"_L1, "clientId"},
            {"client_secret"_L1, "clientSecret"}, {"cookie"_L1, "cookie"}};
        for (const auto &[name, property] : names)
            if (const QJsonValue v = args.value(name); v.isBool() || v.isString())
                m_form.setProperty(property, v.toVariant());
        return settingsJson();
    }
    if (tool == "list_saved"_L1) {
        QJsonArray out;
        for (const RowModel::Row &r : m_savedRows.rows())
            out.append(QJsonObject{{u"name"_s, r.at(0).toString()}, {u"folder"_s, r.at(1).toString()}, {u"path"_s, r.at(2).toString()}});
        return out;
    }
    throw QString("unknown tool: "_L1 + tool);
}

// Puts the given fields into the form as if typed. Checks them all before changing anything.
void AppController::applyForm(const QJsonObject &a)
{
    const QString query = a.contains("query"_L1) ? a.value("query"_L1).toString().trimmed() : m_form.query;
    if (a.contains("sort"_L1))
        checkOneOf(u"sort"_s, a.value("sort"_L1).toString(), query.trimmed().isEmpty() ? browseSorts() : searchSorts());
    if (a.contains("time"_L1))
        checkOneOf(u"time"_s, a.value("time"_L1).toString(), timeFilters());
    const int preset = a.value("batch_preset"_L1).toInt();
    if (preset != 0 && preset != 25 && preset != 50 && preset != 100)
        throw u"batch_preset must be 0, 25, 50 or 100."_s;

    if (a.contains("sub"_L1))
        m_form.setProperty("sub", a.value("sub"_L1).toString().trimmed());
    if (a.contains("query"_L1))
        setQuery(query);
    if (a.contains("sort"_L1))
        pickSort(a.value("sort"_L1).toString());
    if (a.contains("time"_L1))
        pickTime(a.value("time"_L1).toString());
    if (a.contains("load_n"_L1))
        m_form.setProperty("loadCount", qBound(1, a.value("load_n"_L1).toInt(), 1000));
    if (a.contains("batch_preset"_L1))
        m_form.setProperty("batchPreset", preset);
    if (a.contains("from"_L1) || a.contains("to"_L1))
        setBatchRange(a.contains("from"_L1) ? QString::number(a.value("from"_L1).toInt()) : m_form.batchFrom,
                      a.contains("to"_L1) ? QString::number(a.value("to"_L1).toInt()) : m_form.batchTo);
    if (a.contains("link"_L1))
        m_form.setProperty("link", a.value("link"_L1).toString().trimmed());
}

BatchRequest AppController::requestFrom(const QJsonObject &a) const
{
    BatchRequest r;
    try {
        r.sub = cleanSubreddit(a.value("sub"_L1).toString());
    } catch (const ScrapeError &e) {
        throw e.message;
    }
    r.query = a.value("query"_L1).toString().trimmed();
    const QStringList &allowed = r.query.isEmpty() ? browseSorts() : searchSorts();
    r.sort = a.value("sort"_L1).toString(allowed.contains(m_form.sort) ? m_form.sort : allowed.first());
    checkOneOf(u"sort"_s, r.sort, allowed);
    r.time = a.value("time"_L1).toString(r.query.isEmpty() ? u"week"_s : u"all"_s);
    checkOneOf(u"time"_s, r.time, timeFilters());
    r.from = a.value("from"_L1).toInt(1);
    r.to = a.value("to"_L1).toInt(25);
    if (r.from < 1 || r.to < r.from || r.to > 1000)
        throw u"The range must satisfy 1 ≤ from ≤ to ≤ 1000."_s;
    return r;
}

QJsonObject AppController::stateJson() const
{
    QJsonArray recent;
    for (const RowModel::Row &r : m_savedRows.rows().first(qMin<qsizetype>(5, m_savedRows.count())))
        recent.append(r.at(2).toString());
    return {{u"version"_s, version()},
            {u"busy"_s, m_busy},
            {u"status"_s, m_status},
            {u"progress"_s, QJsonObject{{u"done"_s, m_done}, {u"total"_s, m_total}}},
            {u"last_job_error"_s, m_jobError.isEmpty() ? QJsonValue() : QJsonValue(m_jobError)},
            {u"form"_s, QJsonObject{{u"sub"_s, m_form.sub}, {u"query"_s, m_form.query}, {u"sort"_s, m_form.sort}, {u"time"_s, m_form.time},
                                    {u"load_n"_s, m_form.loadCount}, {u"batch_preset"_s, m_form.batchPreset},
                                    {u"batch_from"_s, m_form.batchFrom}, {u"batch_to"_s, m_form.batchTo}}},
            {u"posts_loaded"_s, m_posts.size()},
            {u"posts_selected"_s, selectedCount()},
            {u"starred"_s, m_form.starred.size()},
            {u"history"_s, m_form.history.size()},
            {u"output_folder"_s, outDir()},
            {u"saved_this_session"_s, m_savedRows.count()},
            {u"recent_files"_s, recent}};
}

QJsonObject AppController::settingsJson() const
{
    const ScraperOptions o = scraperOptions();
    return {{u"site"_s, m_form.site},
            {u"paper"_s, m_form.paper},
            {u"header_footer"_s, m_form.headerFooter},
            {u"many_comments"_s, m_form.manyComments},
            {u"images"_s, m_form.images},
            {u"zip"_s, m_form.zip},
            {u"out_dir"_s, m_form.outDir},
            {u"output_folder"_s, outDir()},
            {u"client_id_set"_s, !o.clientId.isEmpty()},
            {u"client_secret_set"_s, !o.clientSecret.isEmpty()},
            {u"cookie_set"_s, !o.cookies.isEmpty()}};
}

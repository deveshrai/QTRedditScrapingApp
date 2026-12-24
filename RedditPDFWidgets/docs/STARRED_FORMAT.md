# Starred file format

**Starred → Export** writes your starred requests to a JSON file, and **Starred → Import** reads one back. The same file works on every system (macOS, Windows, Android, Linux), and an AI assistant can read and write it too (MCP tools `export_starred` and `import_starred`). This page says exactly what is in it, so you can write or edit one by hand.

A *request* is one saved batch run: "posts 1–25 of r/rust, sorted by top this week". Starred keeps the ones you want to run again; running one downloads those posts as PDFs into a new dated folder.

## The file

UTF-8 JSON. The app writes this shape (default name `reddit-pdf-starred.json`):

```json
{
  "app": "reddit-pdf",
  "version": 1,
  "starred": [
    { "sub": "rust", "sort": "top", "time": "week", "query": "", "from": 1, "to": 25 },
    { "sub": "AskFrance", "sort": "new", "time": "week", "query": "", "from": 26, "to": 50 },
    { "sub": "python", "sort": "relevance", "time": "all", "query": "async", "from": 1, "to": 10 }
  ]
}
```

| Field | Type | Meaning |
|---|---|---|
| `app` | string | Always `"reddit-pdf"`. Informational; import doesn't check it. |
| `version` | number | The file format version, currently `1`. Informational. |
| `starred` | array | The requests, in the order they appear in the Starred tab. |

### A request

| Field | Type | Required | Meaning |
|---|---|---|---|
| `sub` | string | yes | The subreddit name, e.g. `rust`. Import also accepts `r/rust`, `/r/rust`, and a reddit.com link to the subreddit, and reduces them to the bare name. Letters, digits, `_` and `+` (for multireddits like `rust+python`), 1–60 characters. |
| `sort` | string | yes | `hot`, `new`, `top`, `rising` or `controversial` when browsing; `relevance`, `hot`, `top`, `new` or `comments` when `query` is set. |
| `time` | string | no | Time window: `hour`, `day`, `week`, `month`, `year` or `all`. Used by `top`, `controversial` and by searches; ignored for the other sorts. Missing or unrecognised: `week`. |
| `query` | string | no | Search inside the subreddit. Empty or missing means just browse. Leading and trailing spaces are removed. |
| `from` | integer | yes | First post of the range, counting from 1 in the sort order. |
| `to` | integer | yes | Last post of the range. At most `1000`, and not less than `from`. |

Notes:

- The range is positions in the ranking *at the time you run it*: `from 26, to 50` means the second batch of 25, whatever those posts are today.
- Extra fields are ignored, so a file can carry notes or other data without breaking import.

## How Import treats a file

1. **Shape.** The file may be the object above, or just the bare array of requests (`[ {...}, {...} ]`). Anything else (not JSON, an object without `starred`, `starred` not a list) is refused with a message, and nothing changes.
2. **Cleaning.** Each request has its `sub` cleaned as described, its `query` trimmed and its `time` defaulted, as above.
3. **Skipping.** A request is skipped (not an error for the rest of the file) when its `sub` isn't a valid name, `sort` isn't one of the names above, `from` is below 1, `to` is below `from` or above 1000, or a field has the wrong type or is missing.
4. **Merging.** Valid requests are *added* to your existing Starred list; nothing is removed or replaced. A request that is already starred is not added again. Two requests count as the same when their subreddit (ignoring case), sort, search text (ignoring case), range, and, where the time window applies, time, all match.
5. **Report.** The app says how many were added and how many were skipped.

## Writing one by hand

Copy the example, change the entries, save it with a `.json` extension, and use **Starred → Import**. Keep it valid JSON: double quotes, commas between entries and no comma after the last one. If an entry is skipped on import, check its `sub`, `sort` and range against the tables above.

A minimal file is a bare array:

```json
[
  { "sub": "rust", "sort": "top", "time": "week", "from": 1, "to": 25 }
]
```

## For developers

The format lives in `src/core/model.cpp`: `BatchRequest::toJson`, `starredToJson` and `starredFromJson`, with tests in `tests/tst_core.cpp`. Starred is also kept in the app's `settings.json` as the same array under the `starred` key. The Rust and Android versions of the app read and write the same files.

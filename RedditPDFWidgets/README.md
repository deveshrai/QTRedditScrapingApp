# Reddit → PDF, Qt Widgets

Saves Reddit posts with their comments as PDFs. This is the Widgets counterpart of
[QTQuickRedditPDFScraper](https://github.com/deveshrai/QTQuickRedditPDFScraper): the same pages and
functions, with the interface in Qt Widgets instead of QML. It replaces neither that app nor the older
window in [`../gui`](../gui), and keeps its own settings. The **Starred** page exports and imports
starred requests, to bring them over from the Qt Quick app
([format](docs/STARRED_FORMAT.md)).

## Build

Qt 6.12 with Core, Gui, Network and Widgets. Open `CMakeLists.txt` or `RedditPDFWidgets.pro` in Qt
Creator, or:

```bash
cmake -S . -B build -DCMAKE_PREFIX_PATH=~/Qt/6.12.0/macos && cmake --build build
```

Core tests: `tests/tests.pro`.

Built and tried on macOS, and on Android (from a Mac and in Quarry, on the tablet itself). The packaging files for iOS, Windows and Linux come from the
Qt Quick app and have not been built here yet.

### Reddit API key

Reddit's API needs a client ID from <https://www.reddit.com/prefs/apps>. Enter it in Settings, or copy
`reddit_credentials.pri.example` to `reddit_credentials.pri` and fill it in to build it into the app.
Git ignores that file: never commit it. Both project files read it. A key that is built in can be read
out of the program.

## Sizes

| Window | Layout |
|---|---|
| under 600 wide | top bar and bottom bar, as on a phone |
| 600 to 999 | narrow rail at the left |
| 1000 and wider | sidebar with names |
| 1280 × 560 and larger | saved files and log beside the page |

## Where things are

| Folder | Contents |
|---|---|
| `src/core` | Reddit API, scraping, PDF layout |
| `src/app` | the controller, settings, history, MCP server |
| `src/ui` | theme and style, widgets, pages, sheets |
| `mainwindow.*` | the window and its layouts |

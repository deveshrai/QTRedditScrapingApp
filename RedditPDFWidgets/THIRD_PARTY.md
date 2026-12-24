# Third-party components

These are not covered by this project's [LICENSE](LICENSE); each keeps its own.

| Component | Used for | Licence |
|---|---|---|
| [Qt 6](https://www.qt.io) (Core, Gui, Network, Widgets, Image Formats) | the app itself | [LGPL v3](https://www.gnu.org/licenses/lgpl-3.0.html) |
| [Inter](https://rsms.me/inter/) | the app's text | SIL Open Font License 1.1 (`assets/fonts/Inter-LICENSE.txt`) |
| [Noto Sans, Noto Sans Mono, Noto Emoji](https://fonts.google.com/noto) | the PDFs' text | SIL Open Font License 1.1 (`assets/fonts/Noto-OFL.txt`) |
| Noto Color Emoji, Noto Sans CJK and other Noto fonts | in the Linux package, for emoji and other scripts | SIL Open Font License 1.1 |
| [Material Design icons](https://github.com/google/material-design-icons) | the icons in `src/ui/icons.cpp` | Apache License 2.0 |
| [OpenSSL 3](https://www.openssl.org) | HTTPS, in the Android package | Apache License 2.0 |

The app is not affiliated with or endorsed by Reddit, Inc.

## Qt under the LGPL

The builds use unmodified Qt libraries. Their source code is at
<https://download.qt.io/official_releases/qt/6.12/6.12.0/>. The macOS, Windows, Linux and Android
packages link to Qt dynamically, so its libraries can be replaced by your own build of the same
version. Nothing in this project's licence restricts what the LGPL allows for Qt itself, including
modifying Qt for your own use and reverse engineering to debug such modifications.

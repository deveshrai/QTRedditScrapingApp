// What differs between the systems: where PDFs go, and opening and sharing them.
#pragma once

#include <QString>

namespace Platform {

bool isMobile();
// Downloads/RedditPDF on a computer and on Android; the app's folder in Files on iOS.
QString defaultOutDir();
// The folder as a person knows it.
QString displayPath(const QString &path);
// These return "" or what went wrong.
QString openFile(const QString &path);
QString shareFile(const QString &path); // mobile only
QString revealFile(const QString &path); // computers only
// Keeps the screen on while a job runs: mobile systems suspend apps when it goes off.
void keepAwake(bool on);

}

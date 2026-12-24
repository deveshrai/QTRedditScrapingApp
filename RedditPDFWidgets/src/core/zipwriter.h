#pragma once

#include <QString>
#include <QStringList>

// Writes files into a new ZIP at zipPath, each as <folder>/<file name>. Returns "" or what went wrong.
QString writeZip(const QString &zipPath, const QString &folder, const QStringList &files);

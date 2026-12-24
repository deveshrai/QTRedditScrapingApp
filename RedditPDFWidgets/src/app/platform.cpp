#include "platform.h"

#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QUrl>

#ifdef Q_OS_ANDROID
#include <QCoreApplication>
#include <QJniObject>
#elif !defined(Q_OS_IOS)
#include <QProcess>
#endif

using namespace Qt::StringLiterals;

bool Platform::isMobile()
{
#if defined(Q_OS_ANDROID) || defined(Q_OS_IOS)
    return true;
#else
    return false;
#endif
}

#if defined(Q_OS_ANDROID)

QString Platform::defaultOutDir()
{
    static const QString dir = [] {
        const QString type = u"Download"_s;
        const auto path = [](const QJniObject &file) {
            return file.isValid() ? file.callObjectMethod("getAbsolutePath", "()Ljava/lang/String;").toString() : QString();
        };
        // Since Android 11 an app may write to the shared Download folder without asking.
        if (QNativeInterface::QAndroidApplication::sdkVersion() >= 30) {
            const QString shared = path(QJniObject::callStaticObjectMethod("android/os/Environment", "getExternalStoragePublicDirectory",
                                                                           "(Ljava/lang/String;)Ljava/io/File;",
                                                                           QJniObject::fromString(type).object<jstring>()))
                + "/RedditPDF"_L1;
            QFile probe(shared + "/.probe.txt"_L1);
            if (QDir().mkpath(shared) && probe.open(QIODevice::WriteOnly)) {
                probe.remove();
                return shared;
            }
        }
        const QJniObject context = QNativeInterface::QAndroidApplication::context();
        const QString own = path(context.callObjectMethod("getExternalFilesDir", "(Ljava/lang/String;)Ljava/io/File;",
                                                          QJniObject::fromString(type).object<jstring>()));
        return (own.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) : own) + "/RedditPDF"_L1;
    }();
    return dir;
}

QString Platform::displayPath(const QString &path)
{
    return path.startsWith("/storage/emulated/0/"_L1) ? path.mid(20) : path;
}

// Starts ACTION_VIEW or ACTION_SEND for a file, through the FileProvider in AndroidManifest.xml.
static QString startIntent(const QString &path, bool share)
{
    const QJniObject context = QNativeInterface::QAndroidApplication::context();
    const QJniObject file("java/io/File", "(Ljava/lang/String;)V", QJniObject::fromString(path).object<jstring>());
    const QJniObject authority = QJniObject::fromString(
        context.callObjectMethod("getPackageName", "()Ljava/lang/String;").toString() + ".qtprovider"_L1);
    const QJniObject uri = QJniObject::callStaticObjectMethod(
        "androidx/core/content/FileProvider", "getUriForFile",
        "(Landroid/content/Context;Ljava/lang/String;Ljava/io/File;)Landroid/net/Uri;", context.object(), authority.object<jstring>(),
        file.object());
    if (!uri.isValid())
        return u"Couldn't hand the file to another app."_s;
    const QJniObject type = QJniObject::fromString(path.endsWith(".pdf"_L1)   ? u"application/pdf"_s
                                                       : path.endsWith(".zip"_L1) ? u"application/zip"_s
                                                                                  : u"application/json"_s);
    QJniObject intent("android/content/Intent", "(Ljava/lang/String;)V",
                      QJniObject::fromString(share ? u"android.intent.action.SEND"_s : u"android.intent.action.VIEW"_s).object<jstring>());
    if (share) {
        intent.callObjectMethod("setType", "(Ljava/lang/String;)Landroid/content/Intent;", type.object<jstring>());
        intent.callObjectMethod("putExtra", "(Ljava/lang/String;Landroid/os/Parcelable;)Landroid/content/Intent;",
                                QJniObject::fromString(u"android.intent.extra.STREAM"_s).object<jstring>(), uri.object());
    } else {
        intent.callObjectMethod("setDataAndType", "(Landroid/net/Uri;Ljava/lang/String;)Landroid/content/Intent;", uri.object(),
                                type.object<jstring>());
    }
    constexpr jint grantRead = 0x1, newTask = 0x10000000;
    intent.callObjectMethod("addFlags", "(I)Landroid/content/Intent;", grantRead | newTask);
    if (share) {
        intent = QJniObject::callStaticObjectMethod("android/content/Intent", "createChooser",
                                                    "(Landroid/content/Intent;Ljava/lang/CharSequence;)Landroid/content/Intent;",
                                                    intent.object(), nullptr);
        intent.callObjectMethod("addFlags", "(I)Landroid/content/Intent;", grantRead | newTask);
    }
    QJniEnvironment env;
    context.callMethod<void>("startActivity", "(Landroid/content/Intent;)V", intent.object());
    if (env.checkAndClearExceptions())
        return u"No app on this device can open this file."_s;
    return {};
}

QString Platform::openFile(const QString &path)
{
    return QFile::exists(path) ? startIntent(path, false) : u"The file isn't there any more:\n"_s + displayPath(path);
}

QString Platform::shareFile(const QString &path)
{
    return QFile::exists(path) ? startIntent(path, true) : u"The file isn't there any more:\n"_s + displayPath(path);
}

QString Platform::revealFile(const QString &)
{
    return {};
}

void Platform::keepAwake(bool on)
{
    QNativeInterface::QAndroidApplication::runOnAndroidMainThread([on] {
        const QJniObject activity = QNativeInterface::QAndroidApplication::context();
        const QJniObject window = activity.callObjectMethod("getWindow", "()Landroid/view/Window;");
        constexpr jint keepScreenOn = 0x80;
        if (window.isValid())
            window.callMethod<void>(on ? "addFlags" : "clearFlags", "(I)V", keepScreenOn);
    });
}

#elif !defined(Q_OS_IOS) // iOS: platform_ios.mm

QString Platform::defaultOutDir()
{
    return QStandardPaths::writableLocation(QStandardPaths::DownloadLocation) + "/RedditPDF"_L1;
}

QString Platform::displayPath(const QString &path)
{
#ifndef Q_OS_WIN
    if (path.startsWith(QDir::homePath() + u'/'))
        return u'~' + path.mid(QDir::homePath().size());
#endif
    return QDir::toNativeSeparators(path);
}

QString Platform::openFile(const QString &path)
{
    if (!QFile::exists(path))
        return u"The file isn't there any more:\n"_s + displayPath(path);
    return QDesktopServices::openUrl(QUrl::fromLocalFile(path)) ? QString() : u"No program is set up to open this file."_s;
}

QString Platform::shareFile(const QString &path)
{
    return revealFile(path);
}

QString Platform::revealFile(const QString &path)
{
    if (!QFile::exists(path))
        return u"The file isn't there any more:\n"_s + displayPath(path);
#if defined(Q_OS_MACOS)
    if (QProcess::startDetached(u"/usr/bin/open"_s, {u"-R"_s, path}))
        return {};
#elif defined(Q_OS_WIN)
    QProcess explorer;
    explorer.setProgram(u"explorer.exe"_s);
    explorer.setNativeArguments("/select,\""_L1 + displayPath(path) + u'"');
    if (explorer.startDetached())
        return {};
#endif
    return QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(path).path())) ? QString() : u"Couldn't open the folder."_s;
}

void Platform::keepAwake(bool) { }

#endif

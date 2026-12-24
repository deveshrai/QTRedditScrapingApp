#include "mainwindow.h"

#include "appcontroller.h"
#include "pdfrenderer.h"
#include "theme.h"

#include <QApplication>
#include <QIcon>

using namespace Qt::StringLiterals;

int main(int argc, char *argv[])
{
    QApplication a(argc, argv);
    QApplication::setApplicationName(u"RedditPDFWidgets"_s); // also names the folder of its settings
    QApplication::setApplicationVersion(QStringLiteral(APP_VERSION));
    QApplication::setApplicationDisplayName(u"Reddit → PDF"_s);
    QApplication::setDesktopFileName(u"redditpdf-widgets"_s);
    QApplication::setWindowIcon(QIcon(u":/assets/images/app-icon.png"_s));
    PdfRenderer::loadFonts();
    setupLook();

    AppController app;
    applyTheme(app.form()->theme);
    MainWindow w(&app);
    w.show();
    return QApplication::exec();
}

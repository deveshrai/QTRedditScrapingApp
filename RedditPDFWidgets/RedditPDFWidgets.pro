# The same app for qmake (Qt Creator opens either this file or CMakeLists.txt). Needs Qt 6.9 or newer.
QT += widgets
CONFIG += c++20

include(src/core/core.pri)
INCLUDEPATH += src/app src/ui

SOURCES += \
    main.cpp \
    mainwindow.cpp \
    src/app/appcontroller.cpp \
    src/app/mcpserver.cpp \
    src/app/mcptools.cpp \
    src/app/platform.cpp \
    src/app/settings.cpp \
    src/ui/activityview.cpp \
    src/ui/batchpage.cpp \
    src/ui/icons.cpp \
    src/ui/linkpage.cpp \
    src/ui/overlays.cpp \
    src/ui/postspage.cpp \
    src/ui/requestspage.cpp \
    src/ui/settingspage.cpp \
    src/ui/sourceform.cpp \
    src/ui/statusstrip.cpp \
    src/ui/theme.cpp \
    src/ui/widgets.cpp

HEADERS += \
    mainwindow.h \
    src/app/appcontroller.h \
    src/app/mcpserver.h \
    src/app/platform.h \
    src/app/rowmodel.h \
    src/app/settings.h \
    src/ui/activityview.h \
    src/ui/overlays.h \
    src/ui/pages.h \
    src/ui/settingspage.h \
    src/ui/sourceform.h \
    src/ui/statusstrip.h \
    src/ui/theme.h \
    src/ui/widgets.h

FORMS += \
    mainwindow.ui

RESOURCES += assets/app.qrc

macx {
    QMAKE_INFO_PLIST = macos/Info.plist
    ICON = macos/app.icns
    QMAKE_TARGET_BUNDLE_PREFIX = com.deveshrai
}

ios {
    OBJECTIVE_SOURCES += src/app/platform_ios.mm
    LIBS += -framework QuickLook -framework UIKit
    QMAKE_INFO_PLIST = ios/Info.plist
    QMAKE_ASSET_CATALOGS = ios/Assets.xcassets
    QMAKE_ASSET_CATALOGS_APP_ICON = AppIcon
    QMAKE_TARGET_BUNDLE_PREFIX = com.deveshrai
    QMAKE_APPLE_TARGETED_DEVICE_FAMILY = 1,2
    # Xcode wants every source to exist when a build starts, but these are generated during it.
    # Empty ones with an old date let it start and are then replaced.
    generated = qrc_app.cpp qrc_pdf_fonts.cpp
    for(header, HEADERS): generated += moc_$$basename(header)
    generated ~= s/\\.h$/.cpp/
    for(file, generated): \
        !exists($$OUT_PWD/$$file): system(touch -t 200001010000 $$system_quote($$OUT_PWD/$$file))
}

android {
    ANDROID_PACKAGE_SOURCE_DIR = $$PWD/android
    ANDROID_VERSION_NAME = $$VERSION
    ANDROID_VERSION_CODE = 301
    ANDROID_PACKAGE_NAME = com.deveshrai.redditpdf.widgets
    # HTTPS needs OpenSSL in the package. Qt Creator downloads it: Preferences > SDKs > Android >
    # OpenSSL. Another copy can be given with  qmake ANDROID_OPENSSL=/path/to/android_openssl
    # Quarry's Qt has its own and packs it by itself.
    isEmpty(ANDROID_OPENSSL): ANDROID_OPENSSL = $$(ANDROID_SDK_ROOT)/android_openssl
    exists($$ANDROID_OPENSSL/openssl.pri): include($$ANDROID_OPENSSL/openssl.pri)
    else: !exists($$[QT_INSTALL_PREFIX]/openssl): warning("No android_openssl in $$ANDROID_OPENSSL: the app won't be able to load anything.")
}

win32: RC_ICONS = windows/app.ico

linux:!android {
    target.path = /opt/redditpdf-widgets/bin
    INSTALLS += target
}

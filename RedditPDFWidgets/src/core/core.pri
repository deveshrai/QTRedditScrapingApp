# The part without a window: reading Reddit and writing PDFs. The app and the tests share it.

VERSION = 1.0.1
QT += core gui network
CONFIG += c++20
INCLUDEPATH += $$PWD
DEFINES += APP_VERSION=\\\"$$VERSION\\\" QT_NO_CAST_FROM_ASCII

HEADERS += \
    $$PWD/credentials.h \
    $$PWD/html.h \
    $$PWD/http.h \
    $$PWD/model.h \
    $$PWD/pdfrenderer.h \
    $$PWD/scraper.h \
    $$PWD/zipwriter.h

SOURCES += \
    $$PWD/credentials.cpp \
    $$PWD/html.cpp \
    $$PWD/http.cpp \
    $$PWD/model.cpp \
    $$PWD/pdfrenderer.cpp \
    $$PWD/redditapi.cpp \
    $$PWD/scraper.cpp \
    $$PWD/zipwriter.cpp

macx|ios: LIBS += -framework ImageIO -framework CoreGraphics -framework CoreFoundation

RESOURCES += $$PWD/../../assets/pdf_fonts.qrc

# The built-in Reddit API key (optional): the git-ignored reddit_credentials.pri, or the environment.
exists($$PWD/../../reddit_credentials.pri): include($$PWD/../../reddit_credentials.pri)
isEmpty(REDDIT_CLIENT_ID) {
    REDDIT_CLIENT_ID = $$(REDDIT_CLIENT_ID)
    REDDIT_CLIENT_SECRET = $$(REDDIT_CLIENT_SECRET)
}
!isEmpty(REDDIT_CLIENT_ID) {
    DEFINES += REDDIT_CLIENT_ID=\\\"$$REDDIT_CLIENT_ID\\\" REDDIT_CLIENT_SECRET=\\\"$$REDDIT_CLIENT_SECRET\\\"
} else {
    message("No reddit_credentials.pri: this build asks for a Reddit client ID in Settings.")
}

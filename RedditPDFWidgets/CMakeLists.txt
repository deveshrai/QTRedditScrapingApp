cmake_minimum_required(VERSION 3.21)
project(RedditPDFWidgets VERSION 3.1 LANGUAGES CXX)
if(APPLE)
    enable_language(OBJCXX)
endif()

find_package(Qt6 6.9 REQUIRED COMPONENTS Core Network Widgets)

qt_standard_project_setup(REQUIRES 6.9)
set(CMAKE_AUTORCC ON)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

qt_add_executable(RedditPDFWidgets
    WIN32 MACOSX_BUNDLE
    main.cpp
    mainwindow.cpp
    src/app/appcontroller.cpp
    src/app/mcpserver.cpp
    src/app/mcptools.cpp
    src/app/platform.cpp
    src/app/settings.cpp
    src/core/credentials.cpp
    src/core/html.cpp
    src/core/http.cpp
    src/core/model.cpp
    src/core/pdfrenderer.cpp
    src/core/redditapi.cpp
    src/core/scraper.cpp
    src/core/zipwriter.cpp
    src/ui/activityview.cpp
    src/ui/batchpage.cpp
    src/ui/icons.cpp
    src/ui/linkpage.cpp
    src/ui/overlays.cpp
    src/ui/postspage.cpp
    src/ui/requestspage.cpp
    src/ui/settingspage.cpp
    src/ui/sourceform.cpp
    src/ui/statusstrip.cpp
    src/ui/theme.cpp
    src/ui/widgets.cpp
    mainwindow.h
    src/app/appcontroller.h
    src/app/mcpserver.h
    src/app/platform.h
    src/app/rowmodel.h
    src/app/settings.h
    src/core/credentials.h
    src/core/html.h
    src/core/http.h
    src/core/model.h
    src/core/pdfrenderer.h
    src/core/scraper.h
    src/core/zipwriter.h
    src/ui/activityview.h
    src/ui/overlays.h
    src/ui/pages.h
    src/ui/settingspage.h
    src/ui/sourceform.h
    src/ui/statusstrip.h
    src/ui/theme.h
    src/ui/widgets.h
    mainwindow.ui
    assets/app.qrc
    assets/pdf_fonts.qrc
)

target_include_directories(RedditPDFWidgets PRIVATE src/app src/core src/ui)
target_compile_definitions(RedditPDFWidgets PRIVATE APP_VERSION="${PROJECT_VERSION}" QT_NO_CAST_FROM_ASCII)
target_link_libraries(RedditPDFWidgets
    PRIVATE
        Qt::Core
        Qt::Network
        Qt::Widgets
)

# The built-in Reddit API key (optional): the git-ignored reddit_credentials.pri, or the environment.
set(REDDIT_CLIENT_ID "$ENV{REDDIT_CLIENT_ID}")
set(REDDIT_CLIENT_SECRET "$ENV{REDDIT_CLIENT_SECRET}")
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/reddit_credentials.pri)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS reddit_credentials.pri)
    file(STRINGS reddit_credentials.pri lines REGEX "^REDDIT_CLIENT_(ID|SECRET)[ \t]*=")
    foreach(line IN LISTS lines)
        string(REGEX MATCH "^([A-Z_]+)[ \t]*=[ \t]*(.*)$" _ "${line}")
        string(STRIP "${CMAKE_MATCH_2}" value)
        set(${CMAKE_MATCH_1} "${value}")
    endforeach()
endif()
if(REDDIT_CLIENT_ID)
    set_source_files_properties(src/core/credentials.cpp PROPERTIES COMPILE_DEFINITIONS
        "REDDIT_CLIENT_ID=\"${REDDIT_CLIENT_ID}\";REDDIT_CLIENT_SECRET=\"${REDDIT_CLIENT_SECRET}\"")
else()
    message(STATUS "No reddit_credentials.pri: this build asks for a Reddit client ID in Settings.")
endif()

if(APPLE)
    target_link_libraries(RedditPDFWidgets PRIVATE "-framework ImageIO" "-framework CoreGraphics" "-framework CoreFoundation")
    set_target_properties(RedditPDFWidgets PROPERTIES MACOSX_BUNDLE_GUI_IDENTIFIER com.deveshrai.RedditPDFWidgets)
endif()
if(IOS)
    target_sources(RedditPDFWidgets PRIVATE src/app/platform_ios.mm)
    target_link_libraries(RedditPDFWidgets PRIVATE "-framework QuickLook" "-framework UIKit")
elseif(APPLE)
    set(icon macos/app.icns)
    set_source_files_properties(${icon} PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
    target_sources(RedditPDFWidgets PRIVATE ${icon})
    set_target_properties(RedditPDFWidgets PROPERTIES MACOSX_BUNDLE_ICON_FILE app.icns)
elseif(ANDROID)
    set_target_properties(RedditPDFWidgets PROPERTIES
        QT_ANDROID_PACKAGE_SOURCE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/android
        QT_ANDROID_PACKAGE_NAME com.deveshrai.redditpdf.widgets
        QT_ANDROID_VERSION_NAME ${PROJECT_VERSION}
        QT_ANDROID_VERSION_CODE 301)
    # HTTPS needs OpenSSL in the package; Qt Creator downloads it into the Android SDK. Quarry's Qt
    # has its own and packs it by itself.
    find_path(ANDROID_OPENSSL_DIR android_openssl.cmake HINTS ${ANDROID_SDK_ROOT}/android_openssl NO_CMAKE_FIND_ROOT_PATH)
    if(ANDROID_OPENSSL_DIR)
        include(${ANDROID_OPENSSL_DIR}/android_openssl.cmake)
        add_android_openssl_libraries(RedditPDFWidgets)
    elseif(NOT EXISTS ${QT6_INSTALL_PREFIX}/openssl)
        message(WARNING "No android_openssl: the app may not be able to load anything.")
    endif()
endif()

include(GNUInstallDirs)
install(TARGETS RedditPDFWidgets
    BUNDLE  DESTINATION .
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
)

qt_generate_deploy_app_script(
    TARGET RedditPDFWidgets
    OUTPUT_SCRIPT deploy_script
    NO_UNSUPPORTED_PLATFORM_ERROR
)
install(SCRIPT ${deploy_script})

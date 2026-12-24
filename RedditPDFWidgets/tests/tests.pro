# The tests: open this project in Qt Creator, or  qmake tests/tests.pro && make check
QT += testlib
CONFIG += testcase console
CONFIG -= app_bundle
TARGET = tst_core
include(../src/core/core.pri)
HEADERS += tst_core.h
SOURCES += tst_core.cpp

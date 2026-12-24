#pragma once

#include <QObject>

class TestCore : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void subredditNames();
    void fileNames();
    void links();
    void sitesAndUrls();
    void tagsAndRequests();
    void starredFiles();
    void htmlParsing();
    void safeHtmlSubset();
    void redlibListing();
    void redlibPost();
    void oldRedditPost();
    void apiPost();
    void pdfs();
    void zips();
};

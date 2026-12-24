// What the app remembers between runs: the form's fields, History and Starred.
#pragma once

#include "model.h"

#include <QObject>

// Every stored property here is saved and loaded by name, so a new setting only needs its
// Q_PROPERTY line and member.
class Settings : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString sub MEMBER sub NOTIFY changed)
    Q_PROPERTY(QString query MEMBER query NOTIFY changed STORED false)
    Q_PROPERTY(QString sort MEMBER sort NOTIFY changed)
    Q_PROPERTY(QString time MEMBER time NOTIFY changed)
    Q_PROPERTY(int loadCount MEMBER loadCount NOTIFY changed)
    Q_PROPERTY(int batchPreset MEMBER batchPreset NOTIFY changed)
    Q_PROPERTY(QString batchFrom MEMBER batchFrom NOTIFY changed)
    Q_PROPERTY(QString batchTo MEMBER batchTo NOTIFY changed)
    Q_PROPERTY(QString link MEMBER link NOTIFY changed STORED false)
    Q_PROPERTY(QString site MEMBER site NOTIFY changed)
    Q_PROPERTY(QString clientId MEMBER clientId NOTIFY changed)
    Q_PROPERTY(QString clientSecret MEMBER clientSecret NOTIFY changed)
    Q_PROPERTY(QString cookie MEMBER cookie NOTIFY changed)
    Q_PROPERTY(QString paper MEMBER paper NOTIFY changed)
    Q_PROPERTY(bool headerFooter MEMBER headerFooter NOTIFY changed)
    Q_PROPERTY(bool manyComments MEMBER manyComments NOTIFY changed)
    Q_PROPERTY(bool images MEMBER images NOTIFY changed)
    Q_PROPERTY(bool zip MEMBER zip NOTIFY changed)
    Q_PROPERTY(QString theme MEMBER theme NOTIFY changed)
    Q_PROPERTY(QString outDir MEMBER outDir NOTIFY changed)
    Q_PROPERTY(bool mcpEnabled MEMBER mcpEnabled NOTIFY changed)
    Q_PROPERTY(int mcpPort MEMBER mcpPort NOTIFY changed)
    Q_PROPERTY(QString mcpToken MEMBER mcpToken NOTIFY changed)

public:
    using QObject::QObject;

    void load();
    void save() const;

    QString sub, query, sort = QStringLiteral("hot"), time = QStringLiteral("week");
    int loadCount = 50;
    int batchPreset = 25; // 25, 50, 100, or 0 = the custom range
    QString batchFrom = QStringLiteral("1"), batchTo = QStringLiteral("25");
    QString link;
    QString site = kApiSite, clientId, clientSecret, cookie;
    QString paper = QStringLiteral("Letter");
    bool headerFooter = true, manyComments = false, images = true;
    bool zip = false; // also write <folder>.zip next to the folder
    QString theme = QStringLiteral("System"); // or Light, Dark
    QString outDir; // empty = the default folder
    bool mcpEnabled = false;
    int mcpPort = 27891;
    QString mcpToken;
    QList<BatchRequest> history, starred;

signals:
    void changed();
};

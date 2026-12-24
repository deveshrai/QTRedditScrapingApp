#include "settings.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMetaProperty>
#include <QSaveFile>
#include <QStandardPaths>

using namespace Qt::StringLiterals;

static QString settingsFile()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/settings.json"_L1;
}

static QList<BatchRequest> readRequests(const QJsonValue &v)
{
    int skipped;
    QString error;
    return starredFromJson(QJsonDocument(v.toArray()).toJson(), &skipped, &error);
}

void Settings::load()
{
    QFile f(settingsFile());
    if (!f.open(QIODevice::ReadOnly))
        return;
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    for (int i = staticMetaObject.propertyOffset(); i < staticMetaObject.propertyCount(); ++i) {
        const QMetaProperty p = staticMetaObject.property(i);
        const QVariant value = o.value(QLatin1StringView(p.name())).toVariant();
        if (p.isStored() && value.isValid())
            p.write(this, value);
    }
    history = readRequests(o.value("history"_L1));
    starred = readRequests(o.value("starred"_L1));
    if (!browseSorts().contains(sort)) // a search's sort; the search itself isn't kept
        sort = u"hot"_s;
    if (!timeFilters().contains(time))
        time = u"week"_s;
}

void Settings::save() const
{
    QJsonObject o;
    for (int i = staticMetaObject.propertyOffset(); i < staticMetaObject.propertyCount(); ++i) {
        const QMetaProperty p = staticMetaObject.property(i);
        if (p.isStored())
            o.insert(QLatin1StringView(p.name()), QJsonValue::fromVariant(p.read(this)));
    }
    const auto list = [](const QList<BatchRequest> &requests) {
        QJsonArray a;
        for (const BatchRequest &r : requests)
            a.append(r.toJson());
        return a;
    };
    o.insert("history"_L1, list(history));
    o.insert("starred"_L1, list(starred));

    QDir().mkpath(QFileInfo(settingsFile()).path());
    QSaveFile f(settingsFile());
    if (!f.open(QIODevice::WriteOnly))
        return;
    f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner); // it holds keys
    f.write(QJsonDocument(o).toJson());
    f.commit();
}

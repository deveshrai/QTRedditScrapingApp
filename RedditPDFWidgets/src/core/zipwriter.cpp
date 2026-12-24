#include "zipwriter.h"

#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QtEndian>
#include <array>

using namespace Qt::StringLiterals;

static quint32 crc32(const QByteArray &data)
{
    static const std::array<quint32, 256> table = [] {
        std::array<quint32, 256> t{};
        for (quint32 i = 0; i < 256; ++i) {
            quint32 c = i;
            for (int k = 0; k < 8; ++k)
                c = c & 1 ? 0xedb88320u ^ (c >> 1) : c >> 1;
            t[i] = c;
        }
        return t;
    }();
    quint32 crc = 0xffffffffu;
    for (const char c : data)
        crc = table[(crc ^ quint8(c)) & 0xff] ^ (crc >> 8);
    return ~crc;
}

template<typename T>
static void put(QByteArray *out, T value)
{
    const T little = qToLittleEndian(value);
    out->append(reinterpret_cast<const char *>(&little), sizeof little);
}

QString writeZip(const QString &zipPath, const QString &folder, const QStringList &files)
{
    QFile zip(zipPath);
    if (!zip.open(QIODevice::WriteOnly))
        return zip.errorString();
    const auto fail = [&](const QString &why) {
        zip.close();
        zip.remove();
        return why;
    };
    if (files.size() > 0xffff)
        return fail(u"too many files for one ZIP"_s);
    QByteArray directory;
    for (const QString &path : files) {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly))
            return fail(file.errorString());
        const QByteArray data = file.readAll();
        // qCompress makes a zlib stream after a 4-byte size; a ZIP wants the deflate data inside
        // it, without zlib's 2-byte header and 4-byte checksum.
        QByteArray packed = qCompress(data).mid(6).chopped(data.isEmpty() ? 0 : 4);
        const bool deflate = !data.isEmpty() && packed.size() < data.size();
        if (!deflate)
            packed = data;
        const qint64 offset = zip.pos();
        if (offset + packed.size() > 0xf0000000LL)
            return fail(u"the folder is too big for one ZIP (4 GB)"_s);

        const QByteArray name = (folder + u'/' + QFileInfo(path).fileName()).toUtf8();
        const QDateTime when = QFileInfo(path).lastModified();
        QByteArray common; // the fields both headers share
        put<quint16>(&common, 20); // version needed
        put<quint16>(&common, 0x0800); // names are UTF-8
        put<quint16>(&common, deflate ? 8 : 0);
        put<quint16>(&common, quint16(when.time().hour() << 11 | when.time().minute() << 5 | when.time().second() / 2));
        put<quint16>(&common, quint16((when.date().year() - 1980) << 9 | when.date().month() << 5 | when.date().day()));
        put<quint32>(&common, crc32(data));
        put<quint32>(&common, quint32(packed.size()));
        put<quint32>(&common, quint32(data.size()));
        put<quint16>(&common, quint16(name.size()));
        put<quint16>(&common, 0); // extra field

        zip.write("PK\x03\x04", 4);
        zip.write(common);
        zip.write(name);
        zip.write(packed);

        directory.append("PK\x01\x02", 4);
        put<quint16>(&directory, 20); // made by
        directory += common;
        put<quint16>(&directory, 0); // comment
        put<quint16>(&directory, 0); // disk
        put<quint16>(&directory, 0); // internal attributes
        put<quint32>(&directory, 0); // external attributes
        put<quint32>(&directory, quint32(offset));
        directory += name;
    }
    const qint64 start = zip.pos();
    QByteArray end("PK\x05\x06\0\0\0\0", 8);
    put<quint16>(&end, quint16(files.size()));
    put<quint16>(&end, quint16(files.size()));
    put<quint32>(&end, quint32(directory.size()));
    put<quint32>(&end, quint32(start));
    put<quint16>(&end, 0);
    zip.write(directory);
    zip.write(end);
    return zip.flush() ? QString() : fail(zip.errorString());
}

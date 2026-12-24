#include "ZipFile.h"

#include <QDateTime>
#include <QtEndian>
#include <array>

namespace zipfile {
namespace {
quint32 crc32(const QByteArray &d) {
    static const std::array<quint32, 256> table = [] {
        std::array<quint32, 256> t{};
        for (quint32 i = 0; i < 256; ++i) {
            quint32 c = i;
            for (int k = 0; k < 8; ++k) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            t[i] = c;
        }
        return t;
    }();
    quint32 c = 0xFFFFFFFFu;
    for (const char b : d) c = table[(c ^ quint8(b)) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}
template <class T> void put(QByteArray &a, T v) {
    v = qToLittleEndian(v);
    a.append(reinterpret_cast<const char *>(&v), int(sizeof v));
}
}  // namespace

QByteArray pack(const Entries &entries) {
    QByteArray out, dir;
    const QDateTime now = QDateTime::currentDateTime();
    const quint16 time = quint16(now.time().hour() << 11 | now.time().minute() << 5 | now.time().second() / 2);
    const quint16 date = quint16((now.date().year() - 1980) << 9 | now.date().month() << 5 | now.date().day());
    for (const auto &e : entries) {
        const QByteArray name = e.first.toUtf8();
        // qCompress: 4 bayt boy + zlib başlığı (2) + deflate + adler (4)
        const QByteArray z = qCompress(e.second, 6);
        const bool deflate = !e.second.isEmpty() && z.size() - 10 < e.second.size();
        const QByteArray body = deflate ? z.mid(6, z.size() - 10) : e.second;
        QByteArray h;  // yerel ve merkezi başlığın ortak kısmı
        put<quint16>(h, 20);
        put<quint16>(h, 0x0800);  // UTF-8 ad
        put<quint16>(h, deflate ? 8 : 0);
        put<quint16>(h, time);
        put<quint16>(h, date);
        put<quint32>(h, crc32(e.second));
        put<quint32>(h, quint32(body.size()));
        put<quint32>(h, quint32(e.second.size()));
        put<quint16>(h, quint16(name.size()));
        put<quint16>(h, 0);
        const quint32 at = quint32(out.size());
        put<quint32>(out, 0x04034b50);
        out += h + name + body;
        put<quint32>(dir, 0x02014b50);
        put<quint16>(dir, 20);
        dir += h;
        put<quint16>(dir, 0);
        put<quint16>(dir, 0);
        put<quint16>(dir, 0);
        put<quint32>(dir, 0);
        put<quint32>(dir, at);
        dir += name;
    }
    const quint32 at = quint32(out.size());
    out += dir;
    put<quint32>(out, 0x06054b50);
    put<quint32>(out, 0);
    put<quint16>(out, quint16(entries.size()));
    put<quint16>(out, quint16(entries.size()));
    put<quint32>(out, quint32(dir.size()));
    put<quint32>(out, at);
    put<quint16>(out, 0);
    return out;
}

}  // namespace zipfile

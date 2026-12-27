#include "ToolLife.h"
#include "OpMemory.h"

#include <QDate>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <algorithm>
#include <cmath>

namespace toollife {
namespace {
// Freze ve Torna aynı anda açık olabilir: her işlemde dosyanın son hali okunur
QJsonObject load() {
    QFile f(opmem::dataFile(QStringLiteral("takim-omru.json")));
    return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject();
}
bool store(const QJsonObject &o) {
    QSaveFile f(opmem::dataFile(QStringLiteral("takim-omru.json")));
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(QJsonDocument(o).toJson());
    return f.commit();
}
Record fromJson(const QJsonObject &o) {
    Record r;
    r.key = o["key"].toString();
    r.tool = o["tool"].toString();
    r.used = std::max(0.0, o["used"].toDouble());
    r.limit = std::max(0.0, o["limit"].toDouble());
    r.price = std::max(0.0, o["price"].toDouble());
    r.changed = o["changed"].toInt();
    r.date = o["date"].toString();
    return r;
}
QJsonObject toJson(const Record &r) {
    QJsonObject o;
    o["key"] = r.key;
    o["tool"] = r.tool;
    o["used"] = r.used;
    o["limit"] = r.limit;
    o["price"] = r.price;
    o["changed"] = r.changed;
    o["date"] = r.date;
    return o;
}
std::vector<Record> list(const QJsonObject &o) {
    std::vector<Record> out;
    for (const QJsonValue &v : o["tools"].toArray()) {
        Record r = fromJson(v.toObject());
        if (!r.key.isEmpty()) out.push_back(std::move(r));
    }
    return out;
}
void setList(QJsonObject &o, const std::vector<Record> &l) {
    QJsonArray a;
    for (const Record &r : l) a.append(toJson(r));
    o["tools"] = a;
}
Record &entry(std::vector<Record> &l, const QString &key) {
    for (Record &r : l)
        if (r.key == key) return r;
    Record r;
    r.key = key;
    l.push_back(r);
    return l.back();
}
QString minutes(double v) { return QString::number(v, 'f', v < 10 ? 1 : 0); }
}  // namespace

std::vector<Record> all() { return list(load()); }

Record find(const QString &key) {
    std::vector<Record> l = all();
    return entry(l, key);
}

bool put(const Record &r) {
    QJsonObject o = load();
    std::vector<Record> l = list(o);
    entry(l, r.key) = r;
    setList(o, l);
    return store(o);
}

bool addParts(const std::vector<Use> &uses, int parts) {
    if (parts < 1 || uses.empty()) return false;
    QJsonObject o = load();
    std::vector<Record> l = list(o);
    QJsonArray last;
    for (const Use &u : merged(uses)) {
        if (u.minutes <= 0) continue;
        Record &r = entry(l, u.key);
        if (r.tool.isEmpty()) r.tool = u.tool;
        r.used += u.minutes * parts;
        QJsonObject e;
        e["key"] = u.key;
        e["minutes"] = u.minutes * parts;
        last.append(e);
    }
    if (last.isEmpty()) return false;
    setList(o, l);
    o["last"] = last;
    return store(o);
}

bool canUndo() { return !load()["last"].toArray().isEmpty(); }

bool undoParts() {
    QJsonObject o = load();
    std::vector<Record> l = list(o);
    for (const QJsonValue &v : o["last"].toArray()) {
        Record &r = entry(l, v.toObject()["key"].toString());
        r.used = std::max(0.0, r.used - v.toObject()["minutes"].toDouble());
    }
    setList(o, l);
    o.remove(QStringLiteral("last"));
    return store(o);
}

QByteArray state() { return QJsonDocument(load()).toJson(QJsonDocument::Compact); }
bool restore(const QByteArray &state) { return store(QJsonDocument::fromJson(state).object()); }

bool renew(const QString &key) {
    QJsonObject o = load();
    std::vector<Record> l = list(o);
    Record &r = entry(l, key);
    r.used = 0;
    ++r.changed;
    r.date = QDate::currentDate().toString(Qt::ISODate);
    setList(o, l);
    // Yenilenen takımın eski dakikaları artık geri alınamaz
    QJsonArray last;
    for (const QJsonValue &v : o["last"].toArray())
        if (v.toObject()["key"].toString() != key) last.append(v);
    o["last"] = last;
    return store(o);
}

std::vector<Use> merged(const std::vector<Use> &uses) {
    std::vector<Use> out;
    for (const Use &u : uses) {
        const auto it = std::find_if(out.begin(), out.end(), [&](const Use &x) { return x.key == u.key; });
        if (it == out.end()) {
            out.push_back(u);
            continue;
        }
        it->minutes += u.minutes;
        if (!it->t.split(QStringLiteral(", ")).contains(u.t)) it->t += QStringLiteral(", ") + u.t;
    }
    return out;
}

int partsLeft(const Record &r, double perPart) {
    if (r.limit <= 0 || perPart <= 1e-9) return -1;
    return int(std::min(1e6, std::floor(std::max(0.0, r.limit - r.used) / perPart + 1e-6)));
}

QStringList warnings(const std::vector<Use> &uses, int parts) {
    QStringList out;
    const std::vector<Record> l = all();
    for (const Use &u : merged(uses)) {
        const auto it = std::find_if(l.begin(), l.end(), [&](const Record &r) { return r.key == u.key; });
        if (it == l.end() || it->limit <= 0) continue;
        const double need = u.minutes * std::max(1, parts);
        if (it->used >= it->limit)
            out << QStringLiteral("%1 %2: takım ömrü doldu (%3 / %4 dk). Değiştirin, sonra Takım Ömrü'nde \"Yenilendi\" deyin.").arg(u.t, u.tool, minutes(it->used), minutes(it->limit));
        else if (it->used + need > it->limit + 1e-6)
            out << QStringLiteral("%1 %2: takım ömrü bu programın ortasında dolar (%3 dk kaldı, %4 dk kesecek).").arg(u.t, u.tool, minutes(it->limit - it->used), minutes(need));
    }
    return out;
}

double costPerPart(const std::vector<Use> &uses) {
    double c = 0;
    const std::vector<Record> l = all();
    for (const Use &u : merged(uses))
        for (const Record &r : l)
            if (r.key == u.key && r.limit > 0) c += r.price * u.minutes / r.limit;
    return c;
}

}  // namespace toollife

#pragma once
// Tezgah denemeleri: tezgahta henüz doğrulanmamış kodlar için kısa boşta deneme programları ve sonuçları.
// Sonuç "çalıştı" işaretlenene kadar bu kodu kullanan program kaydedilirken uyarılır.
#include "Lathe.h"
#include "WireEdm.h"

#include <QDate>
#include <QString>
#include <QStringList>
#include <vector>

namespace trial {

enum class Program { Mill, Lathe, Wire };
enum class State { Untried = 0, Works = 1, Problem = 2 };

struct Item {
    QString id;
    Program program;
    QString title;        // "Çoklu parça: G52 ve M98 H"
    QString what;         // neyi denetler
    QStringList prepare;  // çalıştırmadan önce
    QStringList expect;   // tezgahta görülmesi gereken
};
struct Result {
    State state = State::Untried;
    QDate date;
    QString note;
};
// Deneme programına giren tezgah ayarları
struct Machine {
    int wcs = 54;                                   // Freze iş sıfırı
    bool aClamp = false, inverseTime = false;       // 4. eksen freni, G93
    QString aClampCode = QStringLiteral("M10"), aUnclampCode = QStringLiteral("M11");
    int station = 7;                                // Torna: takım istasyonu
    lathe::PostSettings lathe;
    wire::Settings wire;
};

const std::vector<Item> &items();
std::vector<const Item *> items(Program p);
const Item *find(const QString &id);
QString code(const QString &id, const Machine &m);  // satır sonu \n (tel programı tezgahın beklediği gibi)

Result result(const QString &id);
void setResult(const QString &id, const Result &r);

// Kodda kullanılan, denenmemiş ya da sorunlu işaretlenmiş özellikler. extra: koddan anlaşılmayanlar (ters açı, tutma bağı)
QStringList used(Program p, const QString &nc, const QStringList &extra = {});
QStringList warnings(Program p, const QString &nc, const QStringList &extra = {});

}  // namespace trial

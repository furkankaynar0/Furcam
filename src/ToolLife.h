#pragma once
// Takım ömrü: takımın kaç dakika kestiği, sınırı ve fiyatı. takim-omru.json, kullanıcının uygulama klasöründe (Freze ve Torna ortak).
// Program tezgahın ne zaman çalıştığını bilemez: dakika, "parça işlendi" denince eklenir.
#include <QString>
#include <QStringList>
#include <vector>

namespace toollife {

struct Record {
    QString key;            // "freze|..." / "torna|..." + takım kimliği
    QString tool;           // gösterim
    double used = 0;        // dk
    double limit = 0;       // dk, 0: takip edilmiyor
    double price = 0;       // takım ya da uç kenarı fiyatı
    int changed = 0;        // kaç kez yenilendi
    QString date;           // son yenileme
};
// Bir takımın programdaki işi
struct Use {
    QString key, t, tool;
    double minutes = 0;     // parça başına kesme süresi
};

std::vector<Record> all();
Record find(const QString &key);                  // yoksa boş kayıt (key dolu)
bool put(const Record &r);
bool addParts(const std::vector<Use> &uses, int parts);
bool canUndo();
bool undoParts();                                 // son eklemeyi geri alır
QByteArray state();                                // dosyanın tamamı (geri al)
bool restore(const QByteArray &state);
bool renew(const QString &key);                   // takım / uç değişti: sayaç sıfırdan başlar

// Aynı takımın satırları birleşir ("T1, T4")
std::vector<Use> merged(const std::vector<Use> &uses);
int partsLeft(const Record &r, double minutesPerPart);  // sınıra kadar tam parça; bilinmiyorsa -1
// Sınırı dolan ya da bu programda dolacak takımlar
QStringList warnings(const std::vector<Use> &uses, int parts = 1);
double costPerPart(const std::vector<Use> &uses);  // sınırı ve fiyatı girilmiş takımların payı

}  // namespace toollife

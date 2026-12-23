#pragma once
// Denenmiş kesme değerleri ve işlem şablonları (Freze ve Torna). Dosyalar kullanıcının uygulama klasöründe durur:
//   kesme-degerleri.json: takım + malzeme + işlem türü için kullanıcının sakladığı devir / ilerleme
//   islem-sablonlari.json: ayarlarıyla saklanan işlem listeleri ve takımları
#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <vector>

namespace opmem {

// FURCAM_DATA_DIR verildiyse orası (sınama)
QString dataFile(const QString &name);

// ---- Kesme değerleri ----
struct CutRecord {
    QString program;            // "freze" / "torna"
    QString key;                // takım kimliği
    QString tool;               // gösterim
    int material = 0;
    int use = 0;                // OpType / lathe::OpKind
    int rpm = 0;                // freze ve tahrikli takım: dev/dk
    double vc = 0;              // torna: m/dk (devir çapa göre hesaplanır)
    double feed = 0;            // freze ve tahrikli takım mm/dk, torna mm/tur
    double plunge = 0;          // freze
    double depth = 0;           // paso (bilgi; tornada öneriye de girer)
    double stepPct = 0;         // yan paso, % çap (bilgi)
    QString date;
};
const std::vector<CutRecord> &cuts();
void setCuts(std::vector<CutRecord> list);          // dosyaya da yazar
void rememberCut(CutRecord r);                      // aynı takım + malzeme + iş varsa yerine geçer
const CutRecord *findCut(const QString &program, const QString &key, int material, int use);
void reload();                                      // dosyadan yeniden okur

// ---- İşlem şablonları ----
std::vector<QJsonObject> templates(const QString &program);
bool saveTemplate(const QJsonObject &t);            // aynı program + ad varsa yerine geçer
void removeTemplate(const QString &program, const QString &name);

}  // namespace opmem

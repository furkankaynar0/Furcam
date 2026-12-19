#pragma once
#include <QPointF>
#include <QString>
#include <QStringList>
#include <map>
#include <vector>
#include "Geometry2D.h"

// Tel erozyon (2 eksen kontur kesimi).
// DXF'teki kapalı konturlar telle kesilir: başlangıç deliğinden (ya da dışarıdaki bir
// noktadan) konturun üzerine giriş, konturu tam tur kesme, aynı yoldan geri çıkış.
// Postlar: Sodick (Furkan'ın VZ300L örneğine birebir) ve Mitsubishi FX (genel ISO).
namespace wire {

enum class Machine { Sodick = 0, MitsubishiFx = 1 };
enum class CutKind { Die = 0, Punch = 1 };  // Die: iç kontur (matris / delik), Punch: dış kontur (zımba)

// Bitirme (ikinci ve sonraki) pasoları. Kaba paso condCut/eCode/feed/offCut'tur.
struct Pass {
    QString cond;     // Sodick C satırı alanları
    int e = 0;        // Mitsubishi E koşul no
    double feed = 0;  // Mitsubishi F
    double off = 0;   // telafi (mm)
};

struct Settings {
    Machine machine = Machine::Sodick;
    QString programName = QStringLiteral("FURCAM");
    QString opName = QStringLiteral("OP1");
    CutKind kind = CutKind::Die;
    // Kesim koşulları: Sodick'te C kodu satırının alanları (ON OFF IP HRP MAO SV V SF C PIK CTRL WK WT WS WP PC SK)
    QString condApproach = QStringLiteral("012 012 2215 000 250 +045.0 8.0 9105 0 000 0000 025 160 130 045 0000 00");
    QString condCut = QStringLiteral("014 014 2215 000 282 +040.0 8.0 0105 0 000 0000 025 160 130 050 0000 00");
    // Mitsubishi FX: E koşul numarası, ilerleme, Z1/Z2/Z5 (alt kılavuz, parça kalınlığı, üst kılavuz)
    int eCode = 1231;
    double feed = 2.5;
    double z1 = 0.0, z2 = 15.0, z5 = 30.0;
    double exitBack = 0.5;    // G40 çıkışında kontur noktasından başlangıca doğru geri çekilme (mm)
    double areaRate = 12.764; // Süre tahmini için kesim hızı (mm²/dk, kalınlık × uzunluk)
    double offApproach = 0.01;  // H000 (giriş telafisi, mm)
    double offCut = 0.145;      // H001 (kesim telafisi, mm: tel yarıçapı + kıvılcım aralığı)
    double offAdjust = 0.0;     // tüm kesim pasolarının ofsetine eklenir (tezgaha özel düzeltme, mm)
    std::vector<Pass> skims;    // boşsa tek paso
    bool stopForCore = true;    // kaba pasodan sonra M00: göbeği (düşen parçayı) almak için
    double tp = 12.0;           // Sodick TP (üst kılavuz / iş parçası üst yüzey yüksekliği)
    double tn = 0.0;            // Sodick TN
    double leadLen = 3.0;       // Daire olmayan konturlarda başlangıç noktasının kontura uzaklığı
    double entryAngle = 0.0;   // Dairelerde giriş noktası açısı (derece, merkezden)
    bool cw = true;             // Kesim yönü saat yönünde (G02); telafi tarafı buna göre seçilir
    // Yay uydurma toleransı (mm). DXF yayları 0.01 kiriş toleransıyla noktalara bölündüğü için
    // kiriş sehimini kabul edecek kadar (yarısı > 0.01) olmalı; noktalar yayın üstünde kalır.
    double tolerance = 0.021;
    // Giriş: false = doğru, true = doğru + kontura teğet çeyrek yay
    bool leadArc = false;
    double leadArcR = 1.0;
    // Pulsuz kesim: bu çaptan küçük matris deliklerinde göbek bırakılmaz, merkezden
    // halkalarla boşaltılır (telafisiz, kaba koşulla), sonra kontur kesilir.
    bool noCore = false;
    double noCoreMaxDia = 6.0;
    double noCoreStep = 0.15;      // halkalar arası (mm), tel çapının yarısı kadar
    double noCoreAllowance = 0.05; // kontura bırakılan pay (telafiye ek, mm)
    // Kesim sırası: 0 en yakın, 1 çizim sırası, 2 soldan sağa (Y'ye göre satırlar)
    int order = 0;
};

// Tezgaha göre varsayılanlar (örnek programlardan): Sodick saat yönünde + G42, H001 0.145;
// Mitsubishi saatin tersi + G41, H1 0.165.
Settings defaults(Machine m);

struct Seg {
    bool arc = false;
    bool cw = true;
    QPointF end;
    QPointF center;  // yaylarda
};

struct Cut {
    int item = -1;        // Drawing2D::items indeksi
    QPointF start;        // tel geçirme noktası (başlangıç deliği)
    QPointF entry;        // kontur üzerindeki giriş noktası
    std::vector<Seg> segs;  // entry'den başlayıp entry'de biten kontur
    bool rightComp = true;  // G42 (true) / G41
    std::vector<Seg> lead;  // start'tan entry'ye giriş (boşsa düz doğru)
    std::vector<Seg> rough; // pulsuz kesimde start'tan başlayıp start'ta biten boşaltma (telafisiz)
};

// Kesilecek konturları hazırla. items boşsa tüm kapalı konturlar kesilir.
// Sıra: makine sıfırından başlayıp en yakın komşu.
// starts: elle seçilmiş başlangıç deliği (çizim elemanı -> nokta); giriş o noktaya en yakın kontur noktasıdır.
std::vector<Cut> plan(const Drawing2D &d, const Settings &s, const std::vector<int> &items = {}, QStringList *notes = nullptr,
                      const std::map<int, QPointF> &starts = {});

// NC programı. Satır sonu CRLF (tezgahların beklediği gibi).
QString post(const std::vector<Cut> &cuts, const Settings &s);

// Toplam kesim uzunluğu (mm)
double cutLength(const std::vector<Cut> &cuts);

// Mitsubishi sayı biçimi: 4 ondalık, sondaki sıfırlar ve baştaki 0 atılır (218.27, 5., .165, 0.)
QString numFx(double v);

// Kesim süresi tahmini (dakika)
double cutMinutes(const std::vector<Cut> &cuts, const Settings &s);

// Sayı biçimi: 5 ondalık, sondaki sıfırlar atılır, en az bir ondalık (67.24811, 0.0, -0.8)
QString num(double v);

// Kontur noktaları (önizleme için kiriş toleransıyla)
std::vector<QPointF> tessellate(const Cut &c, double chordTol = 0.01);
// from noktasından başlayan parça dizisi
std::vector<QPointF> tessellateSegs(QPointF from, const std::vector<Seg> &segs, double chordTol = 0.01);

// ---- Kesme koşulu veritabanı ----
// tel-kosul-aktar.ps1 ile .mdb'den aktarılan CSV (her paso bir satır). Veri tezgah/CAM üreticisine
// aittir: FurCam'in içine gömülmez, kullanıcının bilgisayarındaki dosyadan okunur.
struct CondPass {
    int cutNo = 0;      // 100 = yaklaşma, 1..n paso
    double off = 0;     // mm
    int h = 0;          // ofset yazmacı
    int e = 0;          // Mitsubishi E (Power_Register)
    double feed = 0;    // mm/dk
    QString cond;       // Sodick: 17 ham değer (boşlukla)
    QString ints;       // MC_Dependant_Ints (Sodick: sayı, WC, pompa, WP; Mitsubishi: sayı, yıkama 1 düşük / 2 yüksek, ...)
};

struct Recipe {
    int seq = 0;
    QString machine, tech, material, wire, nozzle, cutChar, surface;
    int wireType = 0;
    double wireDia = 0, thickness = 0, ra = 0;
    int cuts = 0;
    std::vector<CondPass> passes;  // cutNo sırasıyla (yaklaşma varsa en sonda, 100)
    const CondPass *pass(int cutNo) const;
    QString label() const;
};

// CSV okuma. Hatalıysa boş döner ve error doldurulur.
std::vector<Recipe> loadRecipes(const QString &csvPath, QString *error = nullptr);

// Sodick koşul satırı: 17 ham sayıyı tezgah biçimine çevir
// ("12.0 13.0 2215.0 ..." -> "012 013 2215 000 240 +040.0 8.0 0045 0 000 0000 025 160 130 045 0000 00")
QString sodickCond(const QString &raw17);

// Reçeteyi ayarlara uygula: Sodick C000/H000 + C001..; Mitsubishi E/F/H pasoları
void applyRecipe(const Recipe &r, Settings &s);

}  // namespace wire

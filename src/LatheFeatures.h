#pragma once
// Torna unsur bulma (EdgeCAM "Unsur Bul" / Torna gibi): parçanın işlenebilecek yerleri profilden ve
// 3D modelden bulunur: dış torna profili, ön / arka yüzey, kanallar, diş (tahmini), iç çap profili,
// eksen deliği ve C ekseni delikleri (eksenel / radyal).
#include "Lathe.h"
#include "Mesh.h"

#include <QJsonObject>
#include <QString>
#include <QVector3D>
#include <vector>

namespace lathe {

struct LatheFeatureOptions {
    // Torna sekmesi
    bool findTurn = true;          // Torna Unsurlarını Bul
    bool onlyFront = false;        // Sadece Ön Unsurlar
    bool onlyBack = false;         // Sadece Arka Unsur
    bool profile = true;           // Torna Profili
    bool frontFace = true;         // Ön Yüzey Profili
    bool backFace = true;          // Arka Yüzey Profili
    bool groove = true;            // Kanal
    bool thread = true;            // Diş
    int frontStart = 0;            // Ön Başlangıcı: 0 Otomatik (alın köşesi), 1 Merkezçizgisi (alın dahil)
    int frontEnd = 0;              // Ön Bitimi: 0 Max X Bitir, 1 Sonuna Kadar
    int frontFaceEnd = 0;          // Ön Yüzey Bitimi: 0 Merkezçizgisi, 1 Delik Çapı
    int backStart = 0;             // Arka Başlangıcı: 0 Otomatik, 1 Merkezçizgisi
    int backFaceEnd = 0;           // Arka Yüzey Bitimi: 0 Merkezçizgisi, 1 Delik Çapı
    // İç çap
    bool innerProfile = true;      // İç Çap Profili
    double minDia = 25;            // Minimum Çap: bundan küçük delik matkapla (eksen deliği unsuru)
    int innerFrontStart = 0;       // Ön Başlangıcı: 0 Min X, 1 Max X
    int innerFrontEnd = 0;         // Ön Bitimi: 0 Min X Bitir, 1 Sonuna Kadar
    // Freze sekmesi
    bool findMill = true;          // C ekseni delikleri
    bool axialHoles = true;
    bool radialHoles = true;
    double maxHoleDia = 30;
    bool faceMill = true;          // Alından freze unsurları (cep, anahtar ağzı, altıgen): G12.1
    bool sideMill = true;          // Yandan freze unsurları (kama kanalı, çevre cebi): G07.1
    // Torna Seçenekleri
    double turnZLimit = 0;         // Torna Z Sınırı (0 = yok): profil bu derinlikten geriye gitmez
    double backTurnZLimit = 0;     // Arka Torna Z Sınırlaması
    double innerZLimit = 0;        // İç Çap Z Sınırı
    double backBarZLimit = 0;      // Ters Bara Z Sınırlaması
    bool fullLimit = false;        // Tam Sınır: sınırın gerisindeki kanal / diş de alınmaz
    bool innerDepthToDrill = true; // İç Çap Derinliği Matkap Çapına Kadar: eksen deliği derinliği tam çapta
    bool removeHoleCenterline = true;  // Delik Merkezçizgisini Kaldır: iç profilde r = 0 kısmı alınmaz
    bool matchPatterns = true;     // Şablonları Eşleştir: eşit aralıklı C delikleri tek unsur
    bool profileIncludesGrooves = false;   // Torna Profili Kanalları içerir
    bool faceIncludesGrooves = false;      // Yüzey Profili Kanalları içerir
    bool innerIncludesGrooves = false;     // İç Çap Unsuru Kanalları içerir
    bool includePatternFeatures = false;   // Profillerdeki Şablon Unsurları Dahil
    double grooveMaxWidth = 50;    // Kanal: Maksimum Genişlik
    double grooveMinDepth = 0;     // Kanal: Minimum Derinlik
    bool mergeStepGrooves = false; // Kademeli Kanal Unsurlarını Birleştir

    QJsonObject toJson() const;
    void fromJson(const QJsonObject &o);
};

struct LatheFeature {
    enum Type { OuterProfile, FrontFace, BackFace, Groove, Thread, InnerProfile, InnerGroove, InnerThread,
                CenterHole, AxialHoles, RadialHoles, BackProfile, AngledHole, FaceMill, SideMill };
    Type type = OuterProfile;
    bool back = false;            // arka taraf (ikinci bağlama: parçayı ters çevirerek işlenir)
    double zFront = 0, zBack = 0; // z aralığı (zFront >= zBack)
    double dia = 0, dia2 = 0;     // profil: en küçük / en büyük çap; kanal: ağız / dip çapı; diş: büyük çap / dip; delik: çap
    double depth = 0;             // delik derinliği / kanal derinliği (yarıçap)
    double pitch = 0;             // diş adımı (tahmini)
    double pcd = 0;               // eksenel C delikleri: daire çapı
    double angle = 0;             // ilk deliğin C açısı (derece)
    int count = 1;                // delik sayısı
    bool estimated = false;       // tahmini (diş: modelde diş geometrisi yok, çaptan)
    Poly path;                    // (z, r) gösterim yolu
    std::vector<QVector3D> marks; // C delikleri: dünya koordinatında delik ağız noktaları
    double width = 0, length = 0; // freze unsuru: en / boy (yanda yay boyu / Z boyu)
    MillGeom mill;                // freze unsuru geometrisi (işleme kopyalanır)
    std::vector<QVector3D> lines; // freze unsuru: 3D gösterim çizgileri (çiftler, dünya)
    bool isMill() const { return type == FaceMill || type == SideMill; }

    QString typeName() const;
    QString describe() const;
};

std::vector<LatheFeature> findLatheFeatures(const Job &job, const Mesh *worldModel, const LatheFeatureOptions &o);
// C ekseni freze unsurları (LatheMill.cpp). holes: bulunan C delikleri (bunlar freze unsuru sayılmaz)
std::vector<LatheFeature> findMillFeatures(const Job &job, const Mesh &world, const std::vector<LatheFeature> &holes, const LatheFeatureOptions &o);

// Unsurla açılabilecek işlemler (ilki önerilen)
std::vector<OpKind> featureOps(const LatheFeature &f);
// İşlemi unsura göre ayarlar (Z sınırı, kanal / diş / delik ölçüleri)
void applyFeature(Operation &op, const LatheFeature &f, const Job &job);

// ISO metrik diş: büyük çapa yakın standart ölçü ve kaba adım. Bulunamazsa false
bool isoMetricThread(double majorDia, double &nominal, double &pitch, double tol = 0.35);

}  // namespace lathe

#pragma once
#include "Operations.h"

#include <QPointF>
#include <QVector3D>
#include <functional>
#include <vector>

// EdgeCAM düzenindeki pencerelerin ortak "Yaklaşma" (giriş / çıkış) ve "Bağlantılar" sekmeleri.
// Strateji motoru kesimleri (ilerleme dizileri) sıralı olarak verir; bu katman kesimlere giriş / çıkış ekler ve
// aralarındaki bağlantıları ayarlara göre kurar:
//   Yaklaşma tipi: yok / yatay (XY yayı) / teğet / dikey (düşey yay) / işleme yönüne dik; açı, yarıçap, uzunluk, dik.
//   Uygula: ilk ve son kesimde (yalnız uzun bağlantılarda) veya tüm kesimlerde.
//   Uzun bağlantı: optimize (malzemenin güvenlik mesafesi üstünden) / emniyet mesafesi (güvenli yükseklik).
//   Kısa bağlantı (mesafeden kısa): düz / basamak / yumuşak; ilerleme yüzdesi.
//   Emniyet mesafesinden yaklaş, ilerleme hızıyla dal, işlem sonunda dip / emniyet.
namespace leadlink {

struct Cut {
    std::vector<QVector3D> pts;  // ilerleme noktaları (en az 2)
    int away = 1;                // malzemesiz taraf, hareket yönüne göre: +1 sol, -1 sağ (giriş / çıkış bu taraftan)
    double topZ = 0;             // kesim üstündeki malzemenin en yüksek noktası (yaklaşma güvenlik mesafesi buradan)
    bool outsideStart = false;   // başlangıç malzeme dışında: ilerleme hızıyla dal kapalıysa kesme seviyesine G00 inilebilir
    int group = 0;               // farklı grup (seviye / bölge değişimi) arasında kısa bağlantı yapılmaz (Kalkmadan kes hariç)
};

struct Env {
    double safeTop = 50;         // emniyet yüksekliği (mutlak Z)
    double clearance = 1;        // güvenlik mesafesi
    double res = 0.05;           // yay örnekleme aralığı
    bool noLift = false;         // kalkmadan kes: grup değişiminde de kesme seviyesinde geç
    // Bağlantı boyunca malzeme en yüksek noktası (optimize uzun bağlantı yüksekliği). Verilmezse iki kesimin topZ'sinin büyüğü.
    std::function<double(QPointF, QPointF)> linkTop;
};

// Kesimleri ayarlara göre (op.p) giriş / çıkış ve bağlantılarla birleştirir; out sonuna eklenir.
void build(const std::vector<Cut> &cuts, const OpParams &p, const Env &e, Toolpath &out);

// Çoklu çizgi köşelerini r yarıçapıyla yuvarlat (kapalıysa ilk = son nokta korunur). Açı değişimi 8°'den küçükse dokunulmaz.
std::vector<QPointF> fillet(const std::vector<QPointF> &pts, double r, bool closed, double res);

}  // namespace leadlink

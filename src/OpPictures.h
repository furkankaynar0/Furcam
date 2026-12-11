#pragma once
#include <QIcon>
#include <QPixmap>

// İşlem penceresinin resimleri (programın kendi çizimi): üst şerit simgeleri ve sekme açıklama resimleri.
namespace oppic {

enum class Strip { Operation, Tool, Boundary, Start, Info };
QIcon stripIcon(Strip s, int size = 30);

// Genel sekmesi: yüzey üstünde takım + stratejinin yol deseni (0 forma göre, 1 paralel, 2 dalgaformu, 3 diğer)
QPixmap general(int strategy, int w, int h);
// Derinlik sekmesi: kesit; emniyet mesafesi, başlangıç / kesme derinliği, paso seviyeleri
QPixmap depth(bool flats, int w, int h);
// Kontrol sekmesi: sıralama (0 en yakın, 1 sıralı), bölgesel işleme
QPixmap control(int order, bool regional, int w, int h);
// Yaklaşma sekmesi: blokta cep ve giriş (0 otomatik, 1 helis, 2 rampa, 3 dik dalış)
QPixmap approach(int type, int w, int h);

// Yüzey temizleme Genel: blok üstünde alın frezesi ve yol deseni (0 dışarıdan içeriye, 1 paralel), açı (derece)
QPixmap faceGeneral(int strategy, double angleDeg, int w, int h);
// Yaklaşma (giriş / çıkış): kesitte hızlı yaklaşma (kırmızı kesikli) ve giriş / çıkış (mavi).
// type: 0 yok, 1 yatay, 2 teğet, 3 dikey, 4 işleme yönüne dik
QPixmap lead(int type, int w, int h);
// Bağlantılar: cepte uzun bağlantı (0 optimize, 1 emniyet) ve kısa bağlantı (0 düz, 1 basamak, 2 yumuşak)
QPixmap links(int longType, int shortType, int w, int h);

// Z seviye Genel: kutu model, üst kontur (mavi) ve freze
QPixmap zlevelGeneral(int w, int h);
// Z seviye Başlangıç / Bitiş: dikdörtgen kontur, başlangıç noktası (mode: 0 seç .. 4 girişe yakın), yay giriş
QPixmap startEnd(int mode, int w, int h);

// Delik: kesit, takım ve strateji (0 del .. 5 derin delik)
QPixmap drill(int strategy, int w, int h);
// Kanal: 2D (çizgi üzerinde sabit derinlik) / 3D (yüzeyi izler); dir 0 tek yön, 1 zigzag, 2 ters
QPixmap slot(bool threeD, int dir, int w, int h);
// Pah: kenar ve pah takımı; hasChamfer: modelde pah var
QPixmap chamfer(bool hasChamfer, int w, int h);
// Gravür: 0 zemin temizle, 1 finish, 2 geometriyi izle, 3 merkez çizgisi
QPixmap engrave(int strategy, int w, int h);
// Kanal derinlik: seviyeler ve son paso
QPixmap slotDepth(bool finalPass, int w, int h);

}  // namespace oppic

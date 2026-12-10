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

}  // namespace oppic

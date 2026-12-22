#pragma once
#include "Tool.h"

#include <QIcon>
#include <QPixmap>

// Takım pencerelerinin kendi çizdiği resimleri (EdgeCAM'deki altın renkli takım simgeleri düzeninde).

// Takım tipinin küçük simgesi (kütüphanedeki filtre düğmeleri, tablo, işlem penceresi)
QIcon toolTypeIcon(ToolType type, int size = 32);
// Kütüphane sekmelerinin simgesi
QIcon toolCategoryIcon(ToolCategory c, int size = 16);

// Takım düzenleme penceresindeki açıklayıcı resimde vurgulanan ölçü
enum class ToolDim { None, Diameter, CornerRadius, Angle, ThreadAngle, SmallDiameter, FluteLength, Stickout, Shank, Holder };

// Takımın gerçek ölçülerine göre yandan görünüşü ve ölçü çizgileri; vurgulanan ölçü kırmızı
QPixmap toolProfilePicture(const Tool &t, ToolDim highlight, int w, int h, bool withHolder = false);
// Takım deposu (ATC magazini): cepler, seçili cepte takım ve "#" oku
QPixmap atcPicture(int pocket, int pocketCount, int w, int h, const QString &label = QStringLiteral("#"));
// İş mili dönüş yönü
QPixmap spindlePicture(const Tool &t, int w, int h);
// Açılı kafa
QPixmap angleHeadPicture(double angleDeg, int w, int h);
QIcon favoriteIcon(int size);  // sarı yıldız: Sık Kullanılanlar

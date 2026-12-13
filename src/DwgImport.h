#pragma once
// DWG okuma: DWG dosyası bilgisayardaki ücretsiz "ODA File Converter" (veya LibreDWG dwg2dxf) ile
// geçici DXF'e çevrilip DXF okuyucusuyla açılır.
#include <QString>

namespace dwg {
QString findConverter(const QString &userPath = QString());  // boş: bulunamadı
// dwgPath'i DXF'e çevirir; dxfOut geçici dosyanın yolu (çağıran siler). converter boşsa aranır.
bool toDxf(const QString &dwgPath, QString &dxfOut, QString *error = nullptr, const QString &converter = QString());
QString downloadHint();
}

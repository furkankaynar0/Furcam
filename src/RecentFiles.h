#pragma once
// Son kullanılan dosyalar: her program kendi listesini tutar, FurCam başlangıç ekranı üçünü birleştirir.
//   Freze: recent/files, Torna: torna/recent, Tel erozyon: tel/recent (QSettings, ortak "FurCAM" ayarları)
#include <QFileInfo>
#include <QSettings>
#include <QStringList>
#include <algorithm>

namespace recent {
inline QStringList list(const QString &key) {
    QStringList l = QSettings().value(key).toStringList();
    l.erase(std::remove_if(l.begin(), l.end(), [](const QString &p) { return !QFileInfo::exists(p); }), l.end());
    return l;
}
inline void add(const QString &key, const QString &path, int maxCount = 12) {
    if (path.isEmpty()) return;
    const QString abs = QFileInfo(path).absoluteFilePath();
    QSettings st;
    QStringList l = st.value(key).toStringList();
    l.removeAll(abs);
    l.prepend(abs);
    while (l.size() > maxCount) l.removeLast();
    st.setValue(key, l);
}
}  // namespace recent

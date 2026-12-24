#pragma once
// NC dosyası kaydedilmeden önce: yazılan kod geri okunur, talaş kaldırma parçayla karşılaştırılır, sonuç kaydetmeden önce gösterilir.
// Üç program ortak kullanır; talaş kaldırma bilgisi olmayan program (Tel) yalnız satırları denetler.
#include "NcCheckDialog.h"

#include <QStringList>
#include <functional>
#include <vector>

namespace ncsave {

struct Part {                  // bir bağlama ya da programın tamamı
    QString label;             // birden çok bağlamada "Bağlama 1 (G54)"
    QString code;
    nc::Dialect dialect = nc::Dialect::Mill;
    nc::Options options;
    std::function<NcMaterialResult(const nc::Program &, const std::function<bool(double)> &)> material;  // boş: yalnız kod
    bool issues = true;        // satır bulguları rapora girsin mi (aynı kod bütün dosyada zaten denetlendiyse hayır)
    Bounds path;               // hesaplanan yolun sınırı, iş sıfırına göre (geçersiz: karşılaştırılmaz)
};

struct Report {
    QStringList errors;        // çarpma, dalma, bozuk satır
    QStringList warnings;
    QStringList notes;         // denetlenemeyenler
    bool cancelled = false;
};

// Hesap (arayüzsüz; arka planda çalışır)
Report run(const std::vector<Part> &parts, const std::function<bool(double)> &progress);

enum class Answer { Save, Cancel, Open };
// Denetimi ilerleme penceresiyle yapar; bulgu varsa sorar. extra: programın kendi uyarıları (strok, takım ömrü ...)
// openText boş değilse "NC Kontrol'de aç" düğmesi gösterilir
Answer confirm(QWidget *parent, const std::vector<Part> &parts, const QStringList &extra, bool canOpen, QString *summary = nullptr);
Answer ask(QWidget *parent, const Report &r, bool canOpen);

bool enabled();                // "Kaydederken kontrol et" (varsayılan açık)
void setEnabled(bool on);

}  // namespace ncsave

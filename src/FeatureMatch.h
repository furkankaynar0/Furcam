#pragma once
// Modelin yeni hali: eski unsurlar yenide yerine, türüne ve ölçüsüne göre aranır. İşlemler unsurlara sıra numarasıyla
// bağlı olduğundan numaralar buna göre değiştirilir; karşılığı kalmayan unsur "yok" olur, işlem tüm modele yayılmaz.
#include "Features.h"
#include "Operations.h"

#include <vector>

namespace revise {

struct Link {
    enum State { Same, Changed, Gone, Added };
    int from = -1, to = -1;  // eski ve yeni listedeki sıra (Gone: to = -1, Added: from = -1)
    State state = Same;
    QString what;            // Changed: "Ø10 → Ø12, derinlik 5 → 6"
};

// Önce her eski unsur (eski sırayla), sonra yeni eklenenler
std::vector<Link> match(const std::vector<Feature> &before, const std::vector<Feature> &after);

// Seçili unsur numaralarının yeni karşılığı. Hiçbiri kalmadıysa {-1}: boş liste "tüm model" demek olurdu
std::vector<int> remap(const std::vector<int> &selection, const std::vector<Link> &links, int *lost = nullptr);
bool allLost(const std::vector<int> &selection);  // işlemin unsuru vardı ama artık modelde yok

// Unsur parçayla taşınır / Z etrafında döner. Başka eksende dönüşte false (üstten görünen unsurlar değişir)
bool transform(std::vector<Feature> &features, const QMatrix4x4 &m);

// Yeni dosyanın sıfırı kaymışsa eskiyle çakıştıran kaydırma (kaymamışsa sıfır vektör)
QVector3D alignShift(const std::vector<Feature> &before, const Bounds &a, const std::vector<Feature> &after, const Bounds &b);

// Üstten bakışta iki model arasında yüzeyi değişen hücreler. Dış ölçü farklıysa valid = false
class ChangeMap {
public:
    ChangeMap() = default;
    ChangeMap(const Mesh &before, const Mesh &after);
    bool valid() const { return m_valid; }
    bool any() const { return m_any; }
    // Yol, değişen yerlere radius (mm) kadar yaklaşıyor mu
    bool touches(const Toolpath &path, double radius) const;

private:
    bool hit(double x, double y, double r) const;
    bool m_valid = false, m_any = false;
    double m_x0 = 0, m_y0 = 0, m_res = 1;
    int m_nx = 0, m_ny = 0;
    std::vector<int> m_sum;  // toplam tablo: dikdörtgen sorgusu sabit sürede
};

// İşlemin yolu yeni modelde aynen geçerli mi. Emin olunamayan her durumda false (yeniden hesaplanır)
bool stillValid(const Operation &op, const std::vector<Link> &links, const ChangeMap &changes, double toolDiameter);

struct Mark {                  // 3B ekranda gösterilen değişen yer
    Link::State state = Link::Changed;
    int setup = 0;
    std::vector<QPointF> boundary;
    double topZ = 0, bottomZ = 0;
};

}  // namespace revise

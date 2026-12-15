#pragma once
#include "Mesh.h"

#include <QMatrix4x4>
#include <QPointF>
#include <vector>

// Tezgah / tutucu modelleri için renkli ağ kurucu. Tüm şekiller güncel dönüşümle (xf) yerleştirilir.
// Dönel yüzeyler yumuşak (köşe normalli), düz yüzler keskin gölgelenir.
class MeshBuild {
public:
    explicit MeshBuild(Mesh &m) : m_m(m) {}
    QMatrix4x4 xf;

    void tri(const QVector3D &a, const QVector3D &b, const QVector3D &c, const QVector3D &col);
    void tri(const QVector3D &a, const QVector3D &b, const QVector3D &c, const QVector3D &na, const QVector3D &nb, const QVector3D &nc, const QVector3D &col);
    void quad(const QVector3D &a, const QVector3D &b, const QVector3D &c, const QVector3D &d, const QVector3D &col);
    // Eksenlere paralel kutu (yerel): merkez, boyut
    void box(const QVector3D &c, const QVector3D &size, const QVector3D &col);
    // Kenarları pahlı kutu (pah ch), makine gövdeleri için
    void cbox(const QVector3D &c, const QVector3D &size, float ch, const QVector3D &col);
    // Yerel Z ekseni etrafında profil döndürme: (r, z) noktaları. a0..a1 açı aralığı (radyan)
    void revolve(const std::vector<QPointF> &prof, int seg, const QVector3D &col, double a0 = 0, double a1 = 6.283185307179586);
    void cyl(double r, double z0, double z1, int seg, const QVector3D &col, bool caps = true);
    // Çokgeni (yerel XY) z0..z1 arasında ekstrüde eder (içbükey olabilir)
    void prism(const std::vector<QPointF> &poly, double z0, double z1, const QVector3D &col);
    // Düzlemde çokgen (z), normal +Z (flip: -Z)
    void polygon(const std::vector<QPointF> &poly, double z, bool flip, const QVector3D &col);

private:
    Mesh &m_m;
};

// İçbükey çokgen üçgenleme (kulak kesme). Üçgen köşe indeksleri
std::vector<int> triangulatePolygon(const std::vector<QPointF> &poly);

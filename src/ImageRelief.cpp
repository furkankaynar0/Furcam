#include "ImageRelief.h"

#include <algorithm>
#include <cmath>

namespace {

constexpr long long kMaxCells = 700000;  // ~1.4 milyon üçgen: görüntüleyici ve takım yolu hesabı için makul sınır

// Saydam pikseller beyaz (yüksek, işlenmez) sayılır
std::vector<float> grayOf(const QImage &src, int w, int h) {
    QImage img = src.convertToFormat(QImage::Format_ARGB32);
    // Büyük küçültmelerde ortalama alınsın diye iki adımda ölçekle
    if (img.width() > 2 * w || img.height() > 2 * h)
        img = img.scaled(2 * w, 2 * h, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    img = img.scaled(w, h, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    std::vector<float> g(static_cast<size_t>(w) * h);
    for (int y = 0; y < h; ++y) {
        const QRgb *row = reinterpret_cast<const QRgb *>(img.constScanLine(y));
        for (int x = 0; x < w; ++x) {
            const QRgb c = row[x];
            const double a = qAlpha(c) / 255.0;
            const double lum = (0.299 * qRed(c) + 0.587 * qGreen(c) + 0.114 * qBlue(c)) / 255.0;
            // Resim satırı yukarıdan aşağı; ızgara j = 0 alt satır
            g[static_cast<size_t>(h - 1 - y) * w + x] = static_cast<float>(lum * a + (1.0 - a));
        }
    }
    return g;
}

// Ayrılabilir kutu bulanıklığı (iki geçiş ~ Gauss)
void boxBlur(std::vector<float> &v, int w, int h, int r) {
    if (r <= 0) return;
    std::vector<float> tmp(v.size());
    for (int pass = 0; pass < 2; ++pass) {
        for (int y = 0; y < h; ++y) {
            double s = 0;
            int n = 0;
            for (int x = -r; x <= r; ++x)
                if (x >= 0 && x < w) s += v[static_cast<size_t>(y) * w + x], ++n;
            for (int x = 0; x < w; ++x) {
                tmp[static_cast<size_t>(y) * w + x] = static_cast<float>(s / n);
                const int out = x - r, in = x + r + 1;
                if (out >= 0) s -= v[static_cast<size_t>(y) * w + out], --n;
                if (in < w) s += v[static_cast<size_t>(y) * w + in], ++n;
            }
        }
        for (int x = 0; x < w; ++x) {
            double s = 0;
            int n = 0;
            for (int y = -r; y <= r; ++y)
                if (y >= 0 && y < h) s += tmp[static_cast<size_t>(y) * w + x], ++n;
            for (int y = 0; y < h; ++y) {
                v[static_cast<size_t>(y) * w + x] = static_cast<float>(s / n);
                const int out = y - r, in = y + r + 1;
                if (out >= 0) s -= tmp[static_cast<size_t>(out) * w + x], --n;
                if (in < h) s += tmp[static_cast<size_t>(in) * w + x], ++n;
            }
        }
    }
}

}  // namespace

double reliefGridSize(const ReliefParams &p, int &nx, int &ny) {
    double res = std::clamp(p.resolution, 0.02, 5.0);
    const double W = std::max(1.0, p.widthMm), H = std::max(1.0, p.heightMm);
    for (;;) {
        nx = static_cast<int>(std::ceil(W / res)) + 1;
        ny = static_cast<int>(std::ceil(H / res)) + 1;
        if (static_cast<long long>(nx) * ny <= kMaxCells) break;
        res *= 1.1;
    }
    return res;
}

void reliefFrameCells(const ReliefParams &p, int nx, int ny, int &fx, int &fy) {
    const double W = std::max(1.0, p.widthMm), H = std::max(1.0, p.heightMm);
    const double frame = std::clamp(p.frameMm, 0.0, std::max(0.0, std::min(W, H) / 2.0 - 1.0));
    fx = static_cast<int>(std::lround(frame * (nx - 1) / W));
    fy = static_cast<int>(std::lround(frame * (ny - 1) / H));
}

std::vector<float> reliefHeights(const QImage &image, const ReliefParams &p, int nx, int ny) {
    std::vector<float> v(static_cast<size_t>(nx) * ny, 1.0f);
    if (image.isNull() || nx < 2 || ny < 2) return v;
    const double W = std::max(1.0, p.widthMm);
    const double sx = (nx - 1) / W;  // hücre / mm
    int fx = 0, fy = 0;
    reliefFrameCells(p, nx, ny, fx, fy);
    const int iw = std::max(2, nx - 2 * fx), ih = std::max(2, ny - 2 * fy);

    std::vector<float> g = grayOf(image, iw, ih);
    if (p.invert)
        for (float &x : g) x = 1.0f - x;
    if (p.autoContrast) {
        // Uç değerlerin %0.5'i atılarak gerilir (tek tük parlak / koyu piksel tüm ölçeği bozmasın)
        std::vector<float> s = g;
        const size_t lo = s.size() / 200, hi = s.size() - 1 - s.size() / 200;
        std::nth_element(s.begin(), s.begin() + lo, s.end());
        const float a = s[lo];
        std::nth_element(s.begin(), s.begin() + hi, s.end());
        const float b = s[hi];
        if (b - a > 1e-3f)
            for (float &x : g) x = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
    }
    const double gam = std::clamp(p.gamma, 0.1, 10.0);
    if (std::abs(gam - 1.0) > 1e-6)
        for (float &x : g) x = static_cast<float>(std::pow(std::clamp<double>(x, 0.0, 1.0), gam));

    for (int j = 0; j < ih; ++j)
        for (int i = 0; i < iw; ++i) {
            const int ii = i + fx, jj = j + fy;
            if (ii < nx && jj < ny) v[static_cast<size_t>(jj) * nx + ii] = g[static_cast<size_t>(j) * iw + i];
        }
    // Yumuşatma çerçeve dahil tüm ızgarada: resim kenarından çerçeveye yumuşak geçiş
    boxBlur(v, nx, ny, static_cast<int>(std::lround(std::max(0.0, p.smoothMm) * sx / 1.7)));
    return v;
}

QImage reliefPreview(const QImage &image, const ReliefParams &p, int maxPx) {
    if (image.isNull()) return {};
    const double W = std::max(1.0, p.widthMm), H = std::max(1.0, p.heightMm);
    const double k = maxPx / std::max(W, H);
    const int w = std::max(2, static_cast<int>(W * k)), h = std::max(2, static_cast<int>(H * k));
    // Yumuşatma mm cinsinden olduğundan önizleme ızgarasında da aynı görünür
    const std::vector<float> v = reliefHeights(image, p, w, h);
    QImage out(w, h, QImage::Format_Grayscale8);
    for (int y = 0; y < h; ++y) {
        uchar *row = out.scanLine(y);
        for (int x = 0; x < w; ++x) row[x] = static_cast<uchar>(std::lround(255.0 * v[static_cast<size_t>(h - 1 - y) * w + x]));
    }
    return out;
}

Mesh makeReliefMesh(const QImage &image, const ReliefParams &p, QString *error) {
    Mesh m;
    if (image.isNull()) {
        if (error) *error = QStringLiteral("Fotoğraf okunamadı.");
        return m;
    }
    if (p.depthMm <= 0 || p.widthMm <= 0 || p.heightMm <= 0) {
        if (error) *error = QStringLiteral("Genişlik, yükseklik ve derinlik sıfırdan büyük olmalı.");
        return m;
    }
    // Çerçeve modelin parçası değildir: model yalnız resim alanını kapsar (çerçeve kadar içeride),
    // çerçeve kütük payı olarak kalır. Böylece bitirme satırları resim alanında başlayıp biter, çerçeveye değmez.
    ReliefParams q = p;
    const double f = std::clamp(p.frameMm, 0.0, std::max(0.0, std::min(p.widthMm, p.heightMm) / 2.0 - 1.0));
    q.widthMm = p.widthMm - 2 * f;
    q.heightMm = p.heightMm - 2 * f;
    q.frameMm = 0;
    int nx = 0, ny = 0;
    q.resolution = reliefGridSize(q, nx, ny);
    const std::vector<float> v = reliefHeights(image, q, nx, ny);
    const double dx = q.widthMm / (nx - 1), dy = q.heightMm / (ny - 1);
    const float zBottom = static_cast<float>(-(q.depthMm + std::max(0.0, q.baseMm)));
    // Taban kalınlığı 0 olsa da alt yüzey en derin noktanın biraz altında kalır (kapalı model)
    const float zb = std::min(zBottom, static_cast<float>(-q.depthMm - 0.1));
    const double minD = std::clamp(q.minDepthMm, 0.0, q.depthMm);
    auto P = [&](int i, int j) {
        const float z = static_cast<float>(-(minD + (q.depthMm - minD) * (1.0 - v[static_cast<size_t>(j) * nx + i])));
        return QVector3D(static_cast<float>(f + i * dx), static_cast<float>(f + j * dy), z);
    };
    auto B = [&](int i, int j) { return QVector3D(static_cast<float>(f + i * dx), static_cast<float>(f + j * dy), zb); };
    auto tri = [&](const QVector3D &a, const QVector3D &b, const QVector3D &c) {
        Triangle t;
        t.v[0] = a;
        t.v[1] = b;
        t.v[2] = c;
        m.triangles.push_back(t);
    };
    m.triangles.reserve(static_cast<size_t>(nx - 1) * (ny - 1) * 2 + static_cast<size_t>(nx + ny) * 4 + 2);
    // Üst yüzey (normaller yukarı: XY'de saat yönünün tersi)
    for (int j = 0; j + 1 < ny; ++j)
        for (int i = 0; i + 1 < nx; ++i) {
            const QVector3D a = P(i, j), b = P(i + 1, j), c = P(i + 1, j + 1), d = P(i, j + 1);
            // Köşegeni yüzeye daha iyi uyan yönde seç
            if (std::abs(a.z() - c.z()) <= std::abs(b.z() - d.z())) {
                tri(a, b, c);
                tri(a, c, d);
            } else {
                tri(a, b, d);
                tri(b, c, d);
            }
        }
    // Yan duvarlar (normaller dışa)
    for (int i = 0; i + 1 < nx; ++i) {
        tri(B(i, 0), B(i + 1, 0), P(i + 1, 0));           // ön (-Y)
        tri(B(i, 0), P(i + 1, 0), P(i, 0));
        tri(B(i + 1, ny - 1), B(i, ny - 1), P(i, ny - 1)); // arka (+Y)
        tri(B(i + 1, ny - 1), P(i, ny - 1), P(i + 1, ny - 1));
    }
    for (int j = 0; j + 1 < ny; ++j) {
        tri(B(nx - 1, j), B(nx - 1, j + 1), P(nx - 1, j + 1));  // sağ (+X)
        tri(B(nx - 1, j), P(nx - 1, j + 1), P(nx - 1, j));
        tri(B(0, j + 1), B(0, j), P(0, j));                      // sol (-X)
        tri(B(0, j + 1), P(0, j), P(0, j + 1));
    }
    // Taban (normal aşağı)
    tri(B(0, 0), B(nx - 1, ny - 1), B(nx - 1, 0));
    tri(B(0, 0), B(0, ny - 1), B(nx - 1, ny - 1));
    m.recomputeNormals();
    m.name = QStringLiteral("Kabartma");
    return m;
}

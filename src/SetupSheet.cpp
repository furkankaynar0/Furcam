#include "SetupSheet.h"
#include "Art.h"
#include "Mesh.h"
#include "Thumbnail.h"

#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QLabel>
#include <QMessageBox>
#include <QPageSize>
#include <QPdfWriter>
#include <QPushButton>
#include <QScrollArea>
#include <QUrl>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace sheet {
namespace {
const QColor kInk(0x1B, 0x22, 0x2B), kDim(0x5E, 0x69, 0x75), kLine(0xC9, 0xD0, 0xD8), kSoft(0xF2, 0xF4, 0xF7);
constexpr double kLeft = 12, kRight = 198, kBottom = 282, kRow = 5.8, kHead = 6.6;

// Yazı yüksekliği mm. Yazı tipi büyük ölçekte kurulup küçültülür: ekranda ve PDF'te aynı ölçü
void text(QPainter &p, const QRectF &r, const QString &s, double mm, const QColor &c = kInk, bool bold = false, int align = Qt::AlignLeft | Qt::AlignVCenter) {
    constexpr double k = 20;
    p.save();
    p.translate(r.topLeft());
    p.scale(1 / k, 1 / k);
    QFont f = p.font();
    f.setPixelSize(int(std::lround(mm * k)));
    f.setBold(bold);
    p.setFont(f);
    p.setPen(c);
    const QRectF q(0, 0, r.width() * k, r.height() * k);
    if (align & Qt::TextWordWrap) p.drawText(q, align, s);
    else p.drawText(q, align, QFontMetricsF(f, p.device()).elidedText(s, Qt::ElideRight, q.width()));
    p.restore();
}

struct Slice {
    int page = 0;                 // Sheet::pages sırası
    bool first = true;            // resim ve bilgiler bu sayfada
    int tool0 = 0, tool1 = 0, op0 = 0, op1 = 0;
    bool last = false;            // toplam ve not alanı bu sayfada
};

double infoHeight(const Page &p) { return std::max(p.picture.isNull() ? 0.0 : p.picture2.isNull() ? 80.0 : 54.0, 5.4 * double(p.info.size()) + 2); }
double warnHeight(const Page &p) { return p.warnings.isEmpty() ? 0 : 7 + 4.6 * double(std::min<qsizetype>(p.warnings.size(), 6)); }
constexpr double kNotes = 18;     // toplam + not + imza

std::vector<Slice> slices(const Sheet &s) {
    std::vector<Slice> out;
    for (int i = 0; i < int(s.pages.size()); ++i) {
        const Page &pg = s.pages[size_t(i)];
        const int nt = int(pg.tools.size()), no = int(pg.ops.size());
        int t = 0, o = 0;
        for (bool first = true;; first = false) {
            Slice c;
            c.page = i;
            c.first = first;
            double y = 26 + (first ? infoHeight(pg) + 5 : 0);
            c.tool0 = t;
            if (t < nt) {
                y += 6 + kHead;
                const int fit = std::max(1, int((kBottom - y) / kRow));
                t = std::min(nt, t + fit);
                y += kRow * (t - c.tool0) + 4;
            }
            c.tool1 = t;
            c.op0 = o;
            if (t >= nt && o < no && y + 6 + kHead + kRow <= kBottom) {
                y += 6 + kHead;
                o = std::min(no, o + int((kBottom - y) / kRow));
                y += kRow * (o - c.op0) + 3;
            }
            c.op1 = o;
            c.last = t >= nt && o >= no && y + warnHeight(pg) + kNotes <= kBottom + 3;
            out.push_back(c);
            if (c.last) break;
        }
    }
    return out;
}

struct Col {
    QString title;
    double w;
    int align = Qt::AlignLeft;
};

double tableHead(QPainter &p, double y, const QString &title, const std::vector<Col> &cols, const QColor &accent) {
    text(p, {kLeft, y, 150, 5}, title, 3.7, accent.darker(115), true);
    y += 6;
    p.fillRect(QRectF(kLeft, y, kRight - kLeft, kHead), QColor(0x2A, 0x33, 0x3E));
    double x = kLeft;
    for (const Col &c : cols) {
        text(p, {x + 1.6, y, c.w - 3.2, kHead}, c.title, 2.9, Qt::white, true, c.align | Qt::AlignVCenter);
        x += c.w;
    }
    return y + kHead;
}

void tableRow(QPainter &p, double y, int index, const QStringList &cells, const std::vector<Col> &cols, int boldCol) {
    if (index % 2) p.fillRect(QRectF(kLeft, y, kRight - kLeft, kRow), kSoft);
    double x = kLeft;
    for (int i = 0; i < int(cols.size()); ++i) {
        text(p, {x + 1.6, y, cols[size_t(i)].w - 3.2, kRow}, cells.value(i), 3.2, kInk, i == boldCol, cols[size_t(i)].align | Qt::AlignVCenter);
        x += cols[size_t(i)].w;
    }
    p.setPen(QPen(kLine, 0.15));
    p.drawLine(QPointF(kLeft, y + kRow), QPointF(kRight, y + kRow));
}

void picture(QPainter &p, const QRectF &box, const QImage &img, const QString &caption) {
    p.setPen(QPen(kLine, 0.25));
    p.setBrush(QColor(0xFB, 0xFC, 0xFD));
    p.drawRoundedRect(box, 1.5, 1.5);
    p.setBrush(Qt::NoBrush);
    const QRectF in = box.adjusted(1.5, 1.5, -1.5, caption.isEmpty() ? -1.5 : -6);
    const double k = std::min(in.width() / img.width(), in.height() / img.height());
    const QSizeF sz(img.width() * k, img.height() * k);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.drawImage(QRectF(in.center() - QPointF(sz.width() / 2, sz.height() / 2), sz), img);
    if (!caption.isEmpty()) text(p, {box.left() + 1, box.bottom() - 5.4, box.width() - 2, 4.6}, caption, 2.8, kDim, false, Qt::AlignCenter);
}
}  // namespace

int pageCount(const Sheet &s) { return int(slices(s).size()); }

void paintPage(QPainter &p, const Sheet &s, int page) {
    const std::vector<Slice> all = slices(s);
    if (page < 0 || page >= int(all.size())) return;
    const Slice &c = all[size_t(page)];
    const Page &pg = s.pages[size_t(c.page)];
    p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(QRectF(0, 0, 210, 297), Qt::white);

    // Başlık
    p.fillRect(QRectF(kLeft, 9, 1.6, 12.5), s.accent);
    text(p, {kLeft + 4, 8.4, 118, 7.4}, s.part.isEmpty() ? QStringLiteral("Adsız parça") : s.part, 5.6, kInk, true);
    text(p, {kLeft + 4, 15.8, 118, 6}, pg.title + (c.first ? QString() : QStringLiteral(" (devam)")), 3.8, s.accent.darker(115), true);
    text(p, {130, 8.8, 68, 5}, QStringLiteral("Tezgah başı kağıdı · FurCam %1").arg(s.module), 3.0, kDim, false, Qt::AlignRight | Qt::AlignVCenter);
    text(p, {130, 13.4, 68, 4.6}, s.program, 3.2, kInk, true, Qt::AlignRight | Qt::AlignVCenter);
    text(p, {130, 17.6, 68, 4.6}, s.date, 3.0, kDim, false, Qt::AlignRight | Qt::AlignVCenter);
    p.setPen(QPen(kInk, 0.4));
    p.drawLine(QPointF(kLeft, 23.4), QPointF(kRight, 23.4));

    double y = 26;
    if (c.first) {
        const double h = infoHeight(pg);
        double x = kLeft;
        if (!pg.picture.isNull()) {
            const double w = 96;
            if (pg.picture2.isNull()) picture(p, {kLeft, y, w, h}, pg.picture, pg.caption);
            else {
                picture(p, {kLeft, y, 58, h}, pg.picture, pg.caption);
                picture(p, {kLeft + 60, y, 50, h}, pg.picture2, pg.caption2);
            }
            x = kLeft + (pg.picture2.isNull() ? w : 110) + 4;
        }
        double iy = y;
        for (const auto &[k, v] : pg.info) {
            text(p, {x, iy, 24, 5.4}, k, 2.9, kDim);
            text(p, {x + 24, iy, kRight - x - 24, 5.4}, v, 3.1, kInk, true);
            p.setPen(QPen(kLine, 0.12));
            p.drawLine(QPointF(x, iy + 5.4), QPointF(kRight, iy + 5.4));
            iy += 5.4;
        }
        y += h + 5;
    }
    if (c.tool1 > c.tool0) {
        const std::vector<Col> cols = {{QStringLiteral("T"), 16}, {QStringLiteral("Takım"), 82}, {QStringLiteral("Ölçü"), 50}, {s.stickTitle, 38, Qt::AlignRight}};
        y = tableHead(p, y, QStringLiteral("Takımlar"), cols, s.accent);
        for (int i = c.tool0; i < c.tool1; ++i, y += kRow) {
            const ToolLine &t = pg.tools[size_t(i)];
            tableRow(p, y, i, {t.t, t.name, t.detail, t.stick}, cols, 0);
        }
        y += 4;
    }
    if (c.op1 > c.op0) {
        const std::vector<Col> cols = {{QStringLiteral("#"), 9}, {QStringLiteral("İşlem"), 81}, {QStringLiteral("T"), 16}, {QStringLiteral("Devir"), 24, Qt::AlignRight},
                                       {QStringLiteral("İlerleme"), 32, Qt::AlignRight}, {QStringLiteral("Süre"), 24, Qt::AlignRight}};
        y = tableHead(p, y, QStringLiteral("İşlemler"), cols, s.accent);
        for (int i = c.op0; i < c.op1; ++i, y += kRow) {
            const OpLine &o = pg.ops[size_t(i)];
            tableRow(p, y, i, {QString::number(i + 1), o.name, o.t, o.speed, o.feed, o.time}, cols, 1);
        }
        y += 3;
    }
    if (c.last) {
        text(p, {110, y, kRight - 110, 6}, pg.total, 4.0, kInk, true, Qt::AlignRight | Qt::AlignVCenter);
        y += 7;
        if (!pg.warnings.isEmpty()) {
            text(p, {kLeft, y, 180, 5}, QStringLiteral("Dikkat"), 3.5, QColor(0xB0, 0x3A, 0x10), true);
            y += 5.4;
            const int n = int(std::min<qsizetype>(pg.warnings.size(), 6));
            for (int i = 0; i < n; ++i, y += 4.6)
                text(p, {kLeft, y, kRight - kLeft, 4.6},
                     QStringLiteral("• ") + (i == 5 && pg.warnings.size() > 6 ? QStringLiteral("ve %1 uyarı daha (programda bakın)").arg(pg.warnings.size() - 5) : pg.warnings[i]), 2.9);
            y += 1.6;
        }
        const QRectF note(kLeft, y, kRight - kLeft, std::max(11.0, std::min(34.0, kBottom + 3 - y)));
        p.setPen(QPen(kLine, 0.25));
        p.drawRoundedRect(note, 1.2, 1.2);
        text(p, {note.left() + 2, note.top() + 0.8, 60, 4.4}, QStringLiteral("Not"), 2.8, kDim);
        text(p, {note.right() - 62, note.bottom() - 5.4, 60, 4.4}, QStringLiteral("Hazırlayan / tarih"), 2.8, kDim, false, Qt::AlignRight | Qt::AlignVCenter);
    }
    text(p, {kLeft, 288, 120, 4}, s.machine, 2.7, kDim);
    text(p, {150, 288, kRight - 150, 4}, QStringLiteral("Sayfa %1 / %2").arg(page + 1).arg(all.size()), 2.7, kDim, false, Qt::AlignRight | Qt::AlignVCenter);
}

void label(QPainter &p, const QRectF &r, const QString &s, double mm, const QColor &c, bool bold, int align) { text(p, r, s, mm, c, bold, align); }

bool writePdf(const Sheet &s, const QString &path) {
    QPdfWriter w(path);
    w.setPageSize(QPageSize(QPageSize::A4));
    w.setPageMargins(QMarginsF(0, 0, 0, 0));
    w.setResolution(300);
    w.setTitle(QStringLiteral("%1 - tezgah başı kağıdı").arg(s.part));
    w.setCreator(QStringLiteral("FurCam"));
    QPainter p;
    if (!p.begin(&w)) return false;
    const int n = pageCount(s);
    for (int i = 0; i < n; ++i) {
        if (i && !w.newPage()) return false;
        p.save();
        p.scale(w.width() / 210.0, w.height() / 297.0);
        paintPage(p, s, i);
        p.restore();
    }
    return p.end();
}

QImage pageImage(const Sheet &s, int page, int width) {
    QImage img(width, int(std::lround(width * 297.0 / 210.0)), QImage::Format_RGB32);
    img.fill(Qt::white);
    QPainter p(&img);
    p.scale(width / 210.0, width / 210.0);
    paintPage(p, s, page);
    return img;
}

QImage millPicture(const Mesh &mesh, const Bounds &stock, const QVector3D &zero, bool top, int size) {
    Bounds inc = stock;
    inc.expand(zero);
    const thumb::Picture pic = thumb::part(mesh, inc, top ? -90 : -60, top ? 90 : 34, size);
    if (pic.image.isNull()) return {};
    QImage img(size, size, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing);
    const double u = size / 100.0;
    auto P = [&](int i) {
        return pic.map({(i & 1) ? stock.max.x() : stock.min.x(), (i & 2) ? stock.max.y() : stock.min.y(), (i & 4) ? stock.max.z() : stock.min.z()});
    };
    p.drawImage(0, 0, pic.image);
    // Kütük: kesik çizgi (izometride arkadaki köşeye giden üç kenar çizilmez)
    p.setPen(QPen(QColor(0xC0, 0x7A, 0x1E), 0.55 * u, Qt::DashLine, Qt::FlatCap));
    static const int e[12][2] = {{0, 1}, {1, 3}, {3, 2}, {2, 0}, {4, 5}, {5, 7}, {7, 6}, {6, 4}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
    for (const auto &q : e) {
        if (top ? q[0] < 4 || q[1] < 4 : q[0] == 2 || q[1] == 2) continue;
        p.drawLine(P(q[0]), P(q[1]));
    }
    // Sıfır noktası ve eksen okları
    const float len = std::max({stock.size().x(), stock.size().y(), stock.size().z()}) * 0.24f;
    const QPointF o = pic.map(zero);
    auto axis = [&](const QVector3D &d, const QColor &c, const QString &n) {
        QPointF b = pic.map(zero + d * len);
        const QPointF v = b - o;
        const double l = std::hypot(v.x(), v.y());
        if (l < 2 * u) return;
        const QPointF t = v / l, s(-t.y(), t.x());
        p.setPen(QPen(c, 1.1 * u, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(o, b);
        p.setBrush(c);
        p.setPen(Qt::NoPen);
        p.drawPolygon(QPolygonF({b + t * 3.0 * u, b + s * 1.5 * u, b - s * 1.5 * u}));
        QFont f = p.font();
        f.setPixelSize(int(5 * u));
        f.setBold(true);
        p.setFont(f);
        p.setPen(c.darker(120));
        const QPointF m = b + t * 6.2 * u;
        p.drawText(QRectF(m - QPointF(4 * u, 4 * u), QSizeF(8 * u, 8 * u)), Qt::AlignCenter, n);
    };
    axis({1, 0, 0}, QColor(0xD0, 0x2B, 0x2B), QStringLiteral("X"));
    axis({0, 1, 0}, QColor(0x1C, 0x8A, 0x3C), QStringLiteral("Y"));
    if (!top) axis({0, 0, 1}, QColor(0x1F, 0x5F, 0xC8), QStringLiteral("Z"));
    p.setPen(QPen(kInk, 0.5 * u));
    p.setBrush(Qt::white);
    p.drawEllipse(o, 1.9 * u, 1.9 * u);
    p.setBrush(kInk);
    p.drawPie(QRectF(o - QPointF(1.9 * u, 1.9 * u), QSizeF(3.8 * u, 3.8 * u)), 0, 90 * 16);
    p.drawPie(QRectF(o - QPointF(1.9 * u, 1.9 * u), QSizeF(3.8 * u, 3.8 * u)), 180 * 16, 90 * 16);
    p.end();
    // Boş kenarlar atılır: resim kağıtta büyük çıksın
    int x0 = size, y0 = size, x1 = 0, y1 = 0;
    for (int y = 0; y < size; ++y) {
        const auto *row = reinterpret_cast<const QRgb *>(img.constScanLine(y));
        for (int x = 0; x < size; ++x)
            if (qAlpha(row[x])) x0 = std::min(x0, x), x1 = std::max(x1, x), y0 = std::min(y0, y), y1 = std::max(y1, y);
    }
    return x1 > x0 && y1 > y0 ? img.copy(x0, y0, x1 - x0 + 1, y1 - y0 + 1) : img;
}

// ============================================================================================
Dialog::Dialog(Sheet s, const QString &suggestedPath, QWidget *parent) : QDialog(parent), m_s(std::move(s)), m_path(suggestedPath) {
    setWindowTitle(QStringLiteral("Tezgah Başı Kağıdı"));
    setWindowIcon(art::line(QStringLiteral("printer")));
    auto *lay = new QVBoxLayout(this);
    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    auto *w = new QWidget;
    auto *v = new QVBoxLayout(w);
    v->setSpacing(14);
    constexpr int kW = 760;
    const qreal dpr = devicePixelRatioF();
    const int n = pageCount(m_s);
    for (int i = 0; i < n; ++i) {
        auto *l = new QLabel;
        QPixmap pm = QPixmap::fromImage(pageImage(m_s, i, int(kW * dpr)));
        pm.setDevicePixelRatio(dpr);
        l->setPixmap(pm);
        l->setFrameShape(QFrame::Box);
        l->setAlignment(Qt::AlignCenter);
        l->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        v->addWidget(l, 0, Qt::AlignHCenter);
    }
    v->addStretch();
    scroll->setWidget(w);
    lay->addWidget(scroll, 1);
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Close);
    auto *saveB = bb->addButton(QStringLiteral("PDF kaydet…"), QDialogButtonBox::ActionRole);
    auto *openB = bb->addButton(QStringLiteral("Kaydet ve aç (yazdır)"), QDialogButtonBox::ActionRole);
    saveB->setIcon(art::line(QStringLiteral("save")));
    openB->setIcon(art::line(QStringLiteral("printer")));
    connect(saveB, &QPushButton::clicked, this, [this] { save(); });
    connect(openB, &QPushButton::clicked, this, [this] {
        const QString f = save();
        if (!f.isEmpty()) QDesktopServices::openUrl(QUrl::fromLocalFile(f));
    });
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    lay->addWidget(bb);
    resize(860, 900);
}

QString Dialog::save() {
    const QString f = QFileDialog::getSaveFileName(this, QStringLiteral("PDF kaydet"), m_path, QStringLiteral("PDF (*.pdf)"));
    if (f.isEmpty()) return {};
    if (!writePdf(m_s, f)) {
        QMessageBox::warning(this, QStringLiteral("PDF kaydet"), QStringLiteral("Dosya yazılamadı (başka programda açık olabilir):\n%1").arg(f));
        return {};
    }
    m_path = f;
    return f;
}

}  // namespace sheet

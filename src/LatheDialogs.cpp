// Torna işlem ve takım pencereleri, strateji simgeleri
#include "LatheDialogs.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QPushButton>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPainterPath>
#include <QSpinBox>
#include <QTabWidget>
#include <QVBoxLayout>
#include <cmath>
#include <functional>

using namespace lathe;

namespace {

const QColor kMetal(150, 160, 175), kMetalDark(70, 80, 95), kPath(31, 95, 168), kCut(230, 120, 40), kGold(214, 168, 60);

// Basit kademeli mil çizimi (simgelerde): x sağa alın, y yukarı yarıçap
void drawShaft(QPainter &p, const QRectF &r, bool bore) {
    QPainterPath sh;
    const double w = r.width(), h = r.height();
    const double ax = r.bottom() - h * 0.08;
    sh.moveTo(r.left() + w * 0.05, ax);
    sh.lineTo(r.left() + w * 0.05, ax - h * 0.72);
    sh.lineTo(r.left() + w * 0.45, ax - h * 0.72);
    sh.lineTo(r.left() + w * 0.45, ax - h * 0.48);
    sh.lineTo(r.left() + w * 0.88, ax - h * 0.48);
    sh.lineTo(r.left() + w * 0.92, ax - h * 0.42);
    sh.lineTo(r.left() + w * 0.92, ax);
    sh.closeSubpath();
    p.setPen(QPen(kMetalDark, 1));
    p.setBrush(kMetal);
    p.drawPath(sh);
    if (bore) {
        p.setBrush(Qt::white);
        p.drawRect(QRectF(r.left() + w * 0.55, ax - h * 0.22, w * 0.37, h * 0.22));
    }
    p.setPen(QPen(QColor(200, 60, 60), 1, Qt::DashDotLine));
    p.drawLine(QPointF(r.left(), ax), QPointF(r.right(), ax));
}

void drawInsert(QPainter &p, QPointF tip, double s, double angDeg, double rot, const QColor &c) {
    // tip noktasından iki kenar
    QPolygonF poly;
    const double a1 = (rot)*3.14159265358979323846 / 180, a2 = (rot - angDeg) * 3.14159265358979323846 / 180;
    poly << tip << tip + QPointF(std::cos(a1), -std::sin(a1)) * s << tip + QPointF(std::cos((a1 + a2) / 2), -std::sin((a1 + a2) / 2)) * s * 1.2
         << tip + QPointF(std::cos(a2), -std::sin(a2)) * s;
    p.setPen(QPen(c.darker(160), 1));
    p.setBrush(c);
    p.drawPolygon(poly);
}

}  // namespace

QIcon latheOpIcon(OpKind k, int size) {
    QPixmap pm(size * 2, size * 2);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.scale(2.0 * size / 64.0, 2.0 * size / 64.0);
    const QRectF r(2, 6, 60, 52);
    const double ax = r.bottom() - 52 * 0.08;
    const bool bore = k == OpKind::RoughID || k == OpKind::FinishID || k == OpKind::GrooveID || k == OpKind::ThreadID;
    drawShaft(p, r, bore);
    QPen path(kPath, 2.2);
    path.setCapStyle(Qt::RoundCap);
    p.setPen(path);
    p.setBrush(Qt::NoBrush);
    switch (k) {
    case OpKind::Face:
        p.drawLine(QPointF(58, 8), QPointF(58, ax));
        drawInsert(p, QPointF(58, 24), 9, 80, 85, kGold);
        break;
    case OpKind::RoughOD:
        for (int i = 0; i < 3; ++i) p.drawLine(QPointF(60, 12 + i * 4), QPointF(30, 12 + i * 4));
        drawInsert(p, QPointF(30, 20), 9, 80, 85, kGold);
        break;
    case OpKind::FinishOD: {
        QPolygonF pl;
        pl << QPointF(60, 20) << QPointF(56.5, 25.5) << QPointF(29, 25.5) << QPointF(29, 13) << QPointF(4, 13);
        p.drawPolyline(pl);
        drawInsert(p, QPointF(29, 13), 9, 55, 87, kGold);
        break;
    }
    case OpKind::RoughID: case OpKind::FinishID:
        for (int i = 0; i < (k == OpKind::RoughID ? 3 : 1); ++i) p.drawLine(QPointF(62, ax - 2 - i * 3.5 - 9), QPointF(36, ax - 2 - i * 3.5 - 9));
        p.setPen(QPen(kMetalDark, 1));
        p.setBrush(QColor(120, 120, 130));
        p.drawRect(QRectF(36, ax - 6, 28, 4));
        drawInsert(p, QPointF(36, ax - 11), 7, 80, -85, kGold);
        break;
    case OpKind::GrooveOD: case OpKind::GrooveID: case OpKind::Part: {
        const double x = k == OpKind::Part ? 6 : 34;
        p.setPen(QPen(kMetalDark, 1));
        p.setBrush(k == OpKind::Part ? QColor(255, 255, 255) : QColor(255, 255, 255));
        if (k == OpKind::GrooveOD) p.drawRect(QRectF(x, 30, 6, 6));
        p.setBrush(kGold);
        if (k == OpKind::GrooveID) p.drawRect(QRectF(x, ax - 22, 5, 14));
        else p.drawRect(QRectF(x, k == OpKind::Part ? 4 : 10, 5, k == OpKind::Part ? 40 : 22));
        p.setPen(path);
        p.drawLine(QPointF(x + 2.5, 4), QPointF(x + 2.5, k == OpKind::Part ? ax : 36));
        break;
    }
    case OpKind::ThreadOD: case OpKind::ThreadID: {
        p.setPen(QPen(kMetalDark, 1));
        const double y = k == OpKind::ThreadOD ? 31 : ax - 22;
        for (int i = 0; i < 6; ++i) {
            QPolygonF t;
            t << QPointF(36 + i * 4, y) << QPointF(38 + i * 4, y + (k == OpKind::ThreadOD ? 3 : -3)) << QPointF(40 + i * 4, y);
            p.drawPolyline(t);
        }
        p.setBrush(kGold);
        QPolygonF tri;
        tri << QPointF(30, y) << QPointF(26, y - 12) << QPointF(34, y - 12);
        p.drawPolygon(tri);
        break;
    }
    case OpKind::Drill: case OpKind::CenterDrill: {
        p.setPen(QPen(kMetalDark, 1));
        p.setBrush(QColor(200, 205, 215));
        const double d = k == OpKind::Drill ? 7 : 4;
        QPolygonF dr;
        dr << QPointF(40, ax) << QPointF(44, ax - d) << QPointF(64, ax - d) << QPointF(64, ax + 0) ;
        p.drawPolygon(dr);
        p.setPen(path);
        p.drawLine(QPointF(40, ax - 1), QPointF(20, ax - 1));
        break;
    }
    case OpKind::CDrillAxial: case OpKind::CDrillRadial: {
        p.setPen(QPen(kMetalDark, 1));
        p.setBrush(QColor(80, 170, 90));
        if (k == OpKind::CDrillAxial) p.drawRect(QRectF(46, 20, 16, 4));
        else p.drawRect(QRectF(20, 0, 4, 14));
        p.setPen(QPen(QColor(80, 170, 90), 1.5));
        p.setBrush(Qt::NoBrush);
        p.drawArc(QRectF(40, 30, 18, 18), 30 * 16, 270 * 16);
        p.drawText(QRectF(42, 32, 14, 14), Qt::AlignCenter, QStringLiteral("C"));
        break;
    }
    default: break;
    }
    p.end();
    return QIcon(pm);
}

QIcon latheToolIcon(const Tool &t, int size) {
    QPixmap pm(size * 2, size * 2);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    const Poly sh = t.shape2D();
    double zmin = 1e9, zmax = -1e9, rmin = 1e9, rmax = -1e9;
    for (const QPointF &q : sh) { zmin = std::min(zmin, q.x()); zmax = std::max(zmax, q.x()); rmin = std::min(rmin, q.y()); rmax = std::max(rmax, q.y()); }
    const double span = std::max({zmax - zmin, rmax - rmin, 1.0});
    const double s = size * 2 * 0.85 / span;
    QPolygonF poly;
    for (const QPointF &q : sh) poly << QPointF(size + (q.x() - 0.5 * (zmin + zmax)) * s, size - (q.y() - 0.5 * (rmin + rmax)) * s);
    p.setPen(QPen(QColor(120, 90, 20), 2));
    p.setBrush(t.isLive() ? QColor(80, 170, 90) : kGold);
    p.drawPolygon(poly);
    p.end();
    return QIcon(pm);
}

// ============================================================================
// İşlem penceresi
// ============================================================================

namespace {

// Form satırı yardımcıları
struct Binder {
    std::vector<std::function<void()>> apply;
    QDoubleSpinBox *dbl(QFormLayout *f, const QString &label, double &v, double lo, double hi, int dec, const QString &suffix = QString(), const QString &tip = QString()) {
        auto *s = new QDoubleSpinBox;
        s->setRange(lo, hi);
        s->setDecimals(dec);
        s->setValue(v);
        if (!suffix.isEmpty()) s->setSuffix(QStringLiteral(" ") + suffix);
        s->setSingleStep(dec >= 3 ? 0.01 : dec == 2 ? 0.05 : 1);
        if (!tip.isEmpty()) s->setToolTip(tip);
        f->addRow(label, s);
        apply.push_back([s, &v] { v = s->value(); });
        return s;
    }
    QSpinBox *integer(QFormLayout *f, const QString &label, int &v, int lo, int hi, const QString &suffix = QString()) {
        auto *s = new QSpinBox;
        s->setRange(lo, hi);
        s->setValue(v);
        if (!suffix.isEmpty()) s->setSuffix(QStringLiteral(" ") + suffix);
        f->addRow(label, s);
        apply.push_back([s, &v] { v = s->value(); });
        return s;
    }
    QCheckBox *check(QFormLayout *f, const QString &label, bool &v, const QString &tip = QString()) {
        auto *c = new QCheckBox(label);
        c->setChecked(v);
        if (!tip.isEmpty()) c->setToolTip(tip);
        f->addRow(QString(), c);
        apply.push_back([c, &v] { v = c->isChecked(); });
        return c;
    }
    void run() { for (auto &a : apply) a(); }
};

QWidget *page(QFormLayout *&f) {
    auto *w = new QWidget;
    f = new QFormLayout(w);
    f->setLabelAlignment(Qt::AlignRight);
    f->setFieldGrowthPolicy(QFormLayout::FieldsStayAtSizeHint);
    return w;
}

QString helpFor(OpKind k) {
    switch (k) {
    case OpKind::Face: return QStringLiteral("Kütük alnını Z pasolarıyla sıfıra (Z payına) kadar tornalar. Takım dışarıdan merkeze iner.");
    case OpKind::RoughOD: return QStringLiteral("Boyuna kaba: X pasolarıyla profile pay bırakarak talaş kaldırır. Takımın inme açısı (uç ve tutucuya göre) kopyalamada hesaba katılır; ulaşılamayan kanallar kanal işlemine kalır. İsterseniz G71 çevrimi yazılır.");
    case OpKind::FinishOD: return QStringLiteral("Dış profili uç radyusu telafili tek (veya çok) paso ile bitirir. NC'ye hayali uç noktası yazılır (ofsette R = 0).");
    case OpKind::RoughID: return QStringLiteral("İç (bara) kaba: ön delikten başlayıp iç profile pay bırakarak genişletir.");
    case OpKind::FinishID: return QStringLiteral("İç profili bara ile bitirir. Matkap ucu konisine inilmez.");
    case OpKind::GrooveOD: return QStringLiteral("Profildeki kanalları bulur (veya elle girilen kanalı) dalmalarla açar, sonra dibi bitirir.");
    case OpKind::GrooveID: return QStringLiteral("İç kanal: delik içindeki kanalları dalmalarla açar.");
    case OpKind::Part: return QStringLiteral("Parçayı arka yüzünden keser. Son milimetrelerde ilerleme düşer.");
    case OpKind::ThreadOD: case OpKind::ThreadID: return QStringLiteral("Fanuc G76 diş çevrimi (iki bloklu). Paso derinlikleri sabit talaş alanına göre azalır.");
    case OpKind::Drill: return QStringLiteral("Eksende delme. Gagalama varsa G74 çevrimi, yoksa G01 yazılır.");
    case OpKind::CenterDrill: return QStringLiteral("Punta deliği: G01 ile iner, dipte bekler (G04).");
    case OpKind::CDrillAxial: return QStringLiteral("Tahrikli takımla alından delik: C ekseniyle her açıya döner, fren (M68) takılır, gagalayarak deler. Tahrikli takım M13 / M15.");
    case OpKind::CDrillRadial: return QStringLiteral("Tahrikli takımla yandan (radyal) delik: C ekseniyle döner, fren takılır, X yönünde deler.");
    default: return {};
    }
}

}  // namespace

LatheOpDialog::LatheOpDialog(Operation &op, const Job &job, QWidget *parent) : QDialog(parent), m_op(op), m_work(op) {
    setWindowTitle(QStringLiteral("Torna işlemi: %1").arg(opKindName(op.kind)));
    setWindowIcon(latheOpIcon(op.kind));
    auto *v = new QVBoxLayout(this);
    // başlık: büyük simge + açıklama
    {
        auto *h = new QHBoxLayout;
        auto *pic = new QLabel;
        pic->setPixmap(latheOpIcon(op.kind, 64).pixmap(96, 96));
        pic->setFixedSize(100, 100);
        pic->setStyleSheet(QStringLiteral("QLabel { background: white; border: 1px solid #c9d3e0; border-radius: 4px; }"));
        pic->setAlignment(Qt::AlignCenter);
        h->addWidget(pic);
        auto *txt = new QLabel(QStringLiteral("<b style='font-size:15px'>%1</b><br>%2").arg(opKindName(op.kind), helpFor(op.kind)));
        txt->setWordWrap(true);
        txt->setMinimumWidth(380);
        h->addWidget(txt, 1);
        v->addLayout(h);
    }
    auto *tabs = new QTabWidget;
    v->addWidget(tabs, 1);
    auto *B = new Binder;
    OpParams &p = m_work.p;
    const OpKind k = op.kind;

    // ---- Genel ----
    QFormLayout *f;
    tabs->addTab(page(f), QStringLiteral("Genel"));
    auto *name = new QLineEdit(m_work.name);
    name->setPlaceholderText(opKindName(k));
    f->addRow(QStringLiteral("Ad"), name);
    auto *tool = new QComboBox;
    int ti = -1;
    for (const Tool &t : job.tools) {
        if (!toolFits(k, t.kind)) continue;
        tool->addItem(latheToolIcon(t, 16), QStringLiteral("%1  %2  (%3)").arg(t.tCode(), t.name, t.insert), t.station);
        if (t.station == p.station) ti = tool->count() - 1;
    }
    if (tool->count() == 0) tool->addItem(QStringLiteral("Uygun takım yok: Takımlar sekmesinden ekleyin"), p.station);
    tool->setCurrentIndex(std::max(0, ti));
    f->addRow(QStringLiteral("Takım"), tool);
    const bool live = k == OpKind::CDrillAxial || k == OpKind::CDrillRadial;
    const bool fixedRpm = k == OpKind::ThreadOD || k == OpKind::ThreadID || k == OpKind::Drill || k == OpKind::CenterDrill;
    if (live) {
        B->integer(f, QStringLiteral("Tahrikli devir"), p.liveRpm, 1, 12000, QStringLiteral("dev/dk"));
        B->dbl(f, QStringLiteral("İlerleme"), p.liveFeed, 1, 5000, 1, QStringLiteral("mm/dk"));
    } else {
        QCheckBox *css = nullptr;
        if (!fixedRpm) css = B->check(f, QStringLiteral("Sabit kesme hızı (G96)"), p.css, QStringLiteral("İşaretli değilse G97 sabit devir"));
        B->dbl(f, fixedRpm ? QStringLiteral("Kesme hızı (devir buradan)") : QStringLiteral("Kesme hızı Vc"), p.vc, 1, 2000, 0, QStringLiteral("m/dk"));
        if (!fixedRpm) B->integer(f, QStringLiteral("Sabit devir (G97)"), p.rpm, 1, 10000, QStringLiteral("dev/dk"));
        B->integer(f, QStringLiteral("En yüksek devir (G50)"), p.maxRpm, 100, 10000, QStringLiteral("dev/dk"));
        if (k != OpKind::ThreadOD && k != OpKind::ThreadID)
            B->dbl(f, QStringLiteral("İlerleme"), p.feed, 0.005, 2, 3, QStringLiteral("mm/dev"));
        (void)css;
    }
    B->check(f, QStringLiteral("Soğutma (M08)"), p.coolant);
    auto *comment = new QLineEdit(p.comment);
    f->addRow(QStringLiteral("Açıklama (NC'ye)"), comment);

    // ---- Kesme ----
    tabs->addTab(page(f), QStringLiteral("Kesme"));
    switch (k) {
    case OpKind::Face:
        B->dbl(f, QStringLiteral("Paso (Z)"), p.doc, 0.05, 20, 2, QStringLiteral("mm"));
        B->dbl(f, QStringLiteral("Z payı"), p.allowZ, 0, 5, 2, QStringLiteral("mm"));
        B->dbl(f, QStringLiteral("Bitiş çapı (-1 = merkez)"), p.faceToDia, -1, 1000, 2, QStringLiteral("mm"));
        break;
    case OpKind::RoughOD: case OpKind::RoughID:
        B->dbl(f, QStringLiteral("Paso (yarıçapta)"), p.doc, 0.05, 20, 2, QStringLiteral("mm"));
        B->dbl(f, QStringLiteral("X payı (çapta)"), p.allowX, 0, 10, 2, QStringLiteral("mm"));
        B->dbl(f, QStringLiteral("Z payı"), p.allowZ, 0, 5, 2, QStringLiteral("mm"));
        B->check(f, QStringLiteral("Son paso profili izlesin"), p.profilePass);
        B->check(f, QStringLiteral("G71 çevrimi yaz (Tip I / II)"), p.useCycle, QStringLiteral("Profil Z yönünde tek yönlüyse G71 yazılır; simülasyon açık yolu gösterir"));
        if (k == OpKind::RoughID) B->dbl(f, QStringLiteral("Başlangıç çapı (0 = ön delik)"), p.startDia, 0, 1000, 2, QStringLiteral("mm"));
        break;
    case OpKind::FinishOD: case OpKind::FinishID:
        B->integer(f, QStringLiteral("Paso sayısı"), p.finishPasses, 1, 5);
        B->dbl(f, QStringLiteral("X payı (çapta)"), p.allowX, 0, 5, 3, QStringLiteral("mm"));
        B->dbl(f, QStringLiteral("Z payı"), p.allowZ, 0, 5, 3, QStringLiteral("mm"));
        if (k == OpKind::FinishID) B->dbl(f, QStringLiteral("Ön delik çapı (0 = otomatik)"), p.startDia, 0, 1000, 2, QStringLiteral("mm"));
        break;
    case OpKind::GrooveOD: case OpKind::GrooveID:
        B->check(f, QStringLiteral("Kanalları profilden bul"), p.autoGroove);
        B->dbl(f, QStringLiteral("Kanal sağ kenarı Z (elle)"), p.grooveZ, -2000, 100, 3, QStringLiteral("mm"));
        B->dbl(f, QStringLiteral("Kanal genişliği (elle)"), p.grooveWidth, 0.1, 200, 3, QStringLiteral("mm"));
        B->dbl(f, QStringLiteral("Kanal dip çapı (elle)"), p.grooveDia, 0, 2000, 3, QStringLiteral("mm"));
        B->dbl(f, QStringLiteral("Yan kayma"), p.stepPct, 10, 100, 0, QStringLiteral("% uç genişliği"));
        B->dbl(f, QStringLiteral("Gagalama (0 = yok)"), p.peck, 0, 50, 2, QStringLiteral("mm"));
        B->dbl(f, QStringLiteral("X payı (çapta)"), p.allowX, 0, 5, 3, QStringLiteral("mm"));
        B->dbl(f, QStringLiteral("Z payı"), p.allowZ, 0, 5, 3, QStringLiteral("mm"));
        break;
    case OpKind::Part:
        B->dbl(f, QStringLiteral("Bitiş çapı (-1 = merkez)"), p.partDia, -1, 1000, 2, QStringLiteral("mm"));
        B->dbl(f, QStringLiteral("Gagalama (0 = yok)"), p.peck, 0, 50, 2, QStringLiteral("mm"));
        B->dbl(f, QStringLiteral("Yavaşlama mesafesi"), p.slowDist, 0, 50, 2, QStringLiteral("mm"));
        B->dbl(f, QStringLiteral("Yavaş ilerleme"), p.slowPct, 5, 100, 0, QStringLiteral("%"));
        B->dbl(f, QStringLiteral("Boy payı (Z)"), p.allowZ, 0, 5, 2, QStringLiteral("mm"));
        break;
    case OpKind::ThreadOD: case OpKind::ThreadID:
        B->dbl(f, QStringLiteral("Adım (hatve)"), p.pitch, 0.2, 10, 3, QStringLiteral("mm"));
        B->dbl(f, k == OpKind::ThreadOD ? QStringLiteral("Diş çapı (nominal)") : QStringLiteral("Diş çapı (nominal, dip)"), p.threadDia, 1, 1000, 3, QStringLiteral("mm"));
        B->dbl(f, QStringLiteral("Başlangıç Z"), p.threadZ0, -2000, 100, 3, QStringLiteral("mm"));
        B->dbl(f, QStringLiteral("Bitiş Z"), p.threadZ1, -2000, 100, 3, QStringLiteral("mm"));
        B->dbl(f, QStringLiteral("Diş yüksekliği (0 = ISO)"), p.threadDepth, 0, 10, 3, QStringLiteral("mm"));
        B->dbl(f, QStringLiteral("İlk paso (Q)"), p.firstCut, 0.02, 2, 3, QStringLiteral("mm"));
        B->dbl(f, QStringLiteral("En küçük paso"), p.minCut, 0.005, 1, 3, QStringLiteral("mm"));
        B->dbl(f, QStringLiteral("Bitirme payı (R)"), p.finishAllow, 0, 0.5, 3, QStringLiteral("mm"));
        B->integer(f, QStringLiteral("Boş paso sayısı"), p.springPasses, 0, 5);
        B->dbl(f, QStringLiteral("Çıkış pahı"), p.chamferOut, 0, 9.9, 1, QStringLiteral("x adım"));
        B->integer(f, QStringLiteral("Uç açısı"), p.infeedAngle, 0, 80, QStringLiteral("°"));
        break;
    case OpKind::Drill: case OpKind::CenterDrill:
        B->dbl(f, QStringLiteral("Derinlik (alından)"), p.depth, 0.1, 2000, 2, QStringLiteral("mm"));
        B->check(f, QStringLiteral("Derinlik tam çapta (uç konisi eklenir)"), p.fullDiaDepth);
        if (k == OpKind::Drill) B->dbl(f, QStringLiteral("Gagalama (G74 Q, 0 = yok)"), p.peck, 0, 100, 2, QStringLiteral("mm"));
        B->dbl(f, QStringLiteral("Dipte bekleme"), p.dwell, 0, 10, 2, QStringLiteral("sn"));
        break;
    case OpKind::CDrillAxial: case OpKind::CDrillRadial:
        if (k == OpKind::CDrillAxial) B->dbl(f, QStringLiteral("Delik daire çapı (PCD)"), p.pcd, 0, 2000, 3, QStringLiteral("mm"));
        else B->dbl(f, QStringLiteral("Delik Z konumu"), p.radialZ, -2000, 0, 3, QStringLiteral("mm"));
        B->integer(f, QStringLiteral("Delik sayısı"), p.holeCount, 1, 360);
        B->dbl(f, QStringLiteral("Başlangıç açısı (C)"), p.startAngle, -360, 360, 2, QStringLiteral("°"));
        B->dbl(f, QStringLiteral("Derinlik"), p.depth, 0.1, 500, 2, QStringLiteral("mm"));
        B->dbl(f, QStringLiteral("Gagalama (0 = yok)"), p.peck, 0, 100, 2, QStringLiteral("mm"));
        break;
    default: break;
    }

    // ---- Yaklaşma ----
    tabs->addTab(page(f), QStringLiteral("Yaklaşma / Sınır"));
    B->dbl(f, QStringLiteral("Güvenlik mesafesi"), p.clearance, 0.2, 50, 2, QStringLiteral("mm"));
    if (k == OpKind::Face || k == OpKind::RoughOD || k == OpKind::RoughID || k == OpKind::FinishOD || k == OpKind::FinishID)
        B->dbl(f, QStringLiteral("Geri çekilme (45°)"), p.retract, 0.1, 10, 2, QStringLiteral("mm"));
    if (k == OpKind::RoughOD || k == OpKind::RoughID || k == OpKind::FinishOD || k == OpKind::FinishID) {
        B->check(f, QStringLiteral("İşleme Z aralığını sınırla"), p.limitZ);
        B->dbl(f, QStringLiteral("Başlangıç Z"), p.zFrom, -2000, 100, 3, QStringLiteral("mm"));
        B->dbl(f, QStringLiteral("Bitiş Z"), p.zTo, -2000, 100, 3, QStringLiteral("mm"));
    }

    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    bb->button(QDialogButtonBox::Ok)->setText(QStringLiteral("Tamam"));
    bb->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("İptal"));
    v->addWidget(bb);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(bb, &QDialogButtonBox::accepted, this, [this, B, name, tool, comment] {
        B->run();
        m_work.name = name->text().trimmed();
        m_work.p.station = tool->currentData().toInt();
        m_work.p.comment = comment->text().trimmed();
        m_work.dirty = true;
        m_op = m_work;
        accept();
    });
    connect(this, &QObject::destroyed, [B] { delete B; });
}

// ============================================================================
// Takım penceresi
// ============================================================================

namespace {
class ToolPicture : public QWidget {
public:
    explicit ToolPicture(const Tool *t, QWidget *parent = nullptr) : QWidget(parent), m_t(t) { setMinimumSize(220, 220); }
protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.fillRect(rect(), Qt::white);
        p.setPen(QColor(201, 211, 224));
        p.drawRect(rect().adjusted(0, 0, -1, -1));
        const Poly sh = m_t->shape2D();
        double zmin = 1e9, zmax = -1e9, rmin = 1e9, rmax = -1e9;
        for (const QPointF &q : sh) { zmin = std::min(zmin, q.x()); zmax = std::max(zmax, q.x()); rmin = std::min(rmin, q.y()); rmax = std::max(rmax, q.y()); }
        const double span = std::max({zmax - zmin, rmax - rmin, 1.0});
        const double s = std::min(width(), height()) * 0.7 / span;
        const QPointF c(width() / 2.0, height() / 2.0);
        auto P = [&](const QPointF &q) { return QPointF(c.x() + (q.x() - 0.5 * (zmin + zmax)) * s, c.y() - (q.y() - 0.5 * (rmin + rmax)) * s); };
        QPolygonF poly;
        for (const QPointF &q : sh) poly << P(q);
        p.setPen(QPen(QColor(120, 90, 20), 1.5));
        p.setBrush(m_t->isLive() ? QColor(80, 170, 90) : kGold);
        p.drawPolygon(poly);
        // referans noktası
        const QPointF o = P(QPointF(0, 0));
        p.setPen(QPen(QColor(200, 40, 40), 1.5));
        p.drawLine(o + QPointF(-8, 0), o + QPointF(8, 0));
        p.drawLine(o + QPointF(0, -8), o + QPointF(0, 8));
        p.setPen(QColor(60, 70, 85));
        p.drawText(rect().adjusted(6, 4, -6, -4), Qt::AlignLeft | Qt::AlignBottom,
                   QStringLiteral("Kırmızı artı: NC'ye yazılan nokta\n(hayali uç / ölçü köşesi)"));
        p.drawText(rect().adjusted(6, 4, -6, -4), Qt::AlignLeft | Qt::AlignTop, QStringLiteral("%1  %2").arg(m_t->tCode(), toolKindName(m_t->kind)));
        p.drawText(rect().adjusted(6, 4, -6, -4), Qt::AlignRight | Qt::AlignTop, QStringLiteral("+X ↑   +Z →"));
    }
private:
    const Tool *m_t;
};
}  // namespace

LatheToolDialog::LatheToolDialog(Tool &tool, QWidget *parent) : QDialog(parent), m_tool(tool), m_work(tool) {
    setWindowTitle(QStringLiteral("Torna takımı"));
    auto *h = new QHBoxLayout(this);
    auto *left = new QVBoxLayout;
    h->addLayout(left, 1);
    auto *pic = new ToolPicture(&m_work);
    auto *right = new QVBoxLayout;
    right->addWidget(pic);
    right->addStretch(1);
    h->addLayout(right);
    auto *f = new QFormLayout;
    f->setLabelAlignment(Qt::AlignRight);
    left->addLayout(f);
    auto *st = new QSpinBox; st->setRange(1, 99); st->setValue(m_work.station);
    auto *of = new QSpinBox; of->setRange(0, 99); of->setValue(m_work.offset); of->setSpecialValueText(QStringLiteral("istasyonla aynı"));
    auto *name = new QLineEdit(m_work.name);
    auto *kind = new QComboBox; kind->addItems(toolKindNames()); kind->setCurrentIndex(int(m_work.kind));
    auto *ins = new QLineEdit(m_work.insert);
    auto *holder = new QLineEdit(m_work.holder);
    auto *shape = new QComboBox;
    const QString shapes = QStringLiteral("CDVWTSR");
    const QStringList shapeNames = {QStringLiteral("C (80° eşkenar dörtgen)"), QStringLiteral("D (55°)"), QStringLiteral("V (35°)"),
                                    QStringLiteral("W (80° trigon)"), QStringLiteral("T (60° üçgen)"), QStringLiteral("S (90° kare)"), QStringLiteral("R (yuvarlak)")};
    shape->addItems(shapeNames);
    shape->setCurrentIndex(std::max(0, int(shapes.indexOf(m_work.shape))));
    auto dbl = [](double v, double lo, double hi, int dec, const QString &suf) {
        auto *s = new QDoubleSpinBox; s->setRange(lo, hi); s->setDecimals(dec); s->setValue(v); s->setSuffix(QStringLiteral(" ") + suf); return s;
    };
    auto *rn = dbl(m_work.noseR, 0, 5, 2, QStringLiteral("mm"));
    auto *kap = dbl(m_work.kappa, 30, 120, 1, QStringLiteral("°"));
    auto *w = dbl(m_work.width, 0.2, 30, 2, QStringLiteral("mm"));
    auto *dm = dbl(m_work.depthMax, 1, 200, 1, QStringLiteral("mm"));
    auto *dia = dbl(m_work.dia, 0, 200, 2, QStringLiteral("mm"));
    auto *pa = dbl(m_work.pointAngle, 60, 180, 0, QStringLiteral("°"));
    auto *ref = new QComboBox; ref->addItems({QStringLiteral("Sol köşe (ayna tarafı)"), QStringLiteral("Sağ köşe (alın tarafı)")});
    ref->setCurrentIndex(m_work.refLeft ? 0 : 1);
    auto *vc = dbl(m_work.vc, 1, 2000, 0, QStringLiteral("m/dk"));
    auto *fd = dbl(m_work.feed, 0, 2, 3, QStringLiteral("mm/dev"));
    auto *doc = dbl(m_work.doc, 0, 20, 2, QStringLiteral("mm"));
    f->addRow(QStringLiteral("İstasyon (T)"), st);
    f->addRow(QStringLiteral("Ofset no"), of);
    f->addRow(QStringLiteral("Ad"), name);
    f->addRow(QStringLiteral("Tip"), kind);
    f->addRow(QStringLiteral("Kesici uç"), ins);
    f->addRow(QStringLiteral("Tutucu"), holder);
    f->addRow(QStringLiteral("Uç şekli"), shape);
    f->addRow(QStringLiteral("Uç radyusu"), rn);
    f->addRow(QStringLiteral("Yaklaşma açısı (κ)"), kap);
    f->addRow(QStringLiteral("Kanal / kesme genişliği"), w);
    f->addRow(QStringLiteral("En büyük derinlik"), dm);
    f->addRow(QStringLiteral("Çap (matkap / bara en küçük delik)"), dia);
    f->addRow(QStringLiteral("Matkap uç açısı"), pa);
    f->addRow(QStringLiteral("Ölçü köşesi (kanal)"), ref);
    f->addRow(QStringLiteral("Önerilen Vc"), vc);
    f->addRow(QStringLiteral("Önerilen ilerleme"), fd);
    f->addRow(QStringLiteral("Önerilen paso"), doc);
    auto *descent = new QLabel;
    f->addRow(QStringLiteral("Kopyalama inme açısı"), descent);
    auto sync = [=] {
        m_work.station = st->value(); m_work.offset = of->value(); m_work.name = name->text().trimmed();
        m_work.kind = ToolKind(kind->currentIndex()); m_work.insert = ins->text().trimmed(); m_work.holder = holder->text().trimmed();
        m_work.shape = shapes[std::clamp(shape->currentIndex(), 0, int(shapes.size()) - 1)];
        m_work.noseR = rn->value(); m_work.kappa = kap->value(); m_work.width = w->value(); m_work.depthMax = dm->value();
        m_work.dia = dia->value(); m_work.pointAngle = pa->value(); m_work.refLeft = ref->currentIndex() == 0;
        m_work.vc = vc->value(); m_work.feed = fd->value(); m_work.doc = doc->value();
        const bool turn = m_work.isTurning(), groove = m_work.kind == ToolKind::ODGroove || m_work.kind == ToolKind::IDGroove || m_work.kind == ToolKind::Parting;
        const bool hole = m_work.kind == ToolKind::Drill || m_work.kind == ToolKind::CenterDrill || m_work.isLive();
        shape->setEnabled(turn); kap->setEnabled(turn); rn->setEnabled(turn || groove);
        w->setEnabled(groove); dm->setEnabled(groove); ref->setEnabled(groove);
        dia->setEnabled(hole || m_work.kind == ToolKind::IDTurn || m_work.kind == ToolKind::IDThread);
        pa->setEnabled(m_work.kind == ToolKind::Drill || m_work.kind == ToolKind::CenterDrill);
        descent->setText(turn ? QStringLiteral("%1°").arg(m_work.maxDescentDeg(), 0, 'f', 0) : QStringLiteral("-"));
        pic->update();
    };
    for (auto *s : {st, of}) connect(s, qOverload<int>(&QSpinBox::valueChanged), this, sync);
    for (auto *s : {rn, kap, w, dm, dia, pa, vc, fd, doc}) connect(s, qOverload<double>(&QDoubleSpinBox::valueChanged), this, sync);
    for (auto *c : {kind, shape, ref}) connect(c, qOverload<int>(&QComboBox::currentIndexChanged), this, sync);
    for (auto *e : {name, ins, holder}) connect(e, &QLineEdit::textChanged, this, sync);
    sync();
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    bb->button(QDialogButtonBox::Ok)->setText(QStringLiteral("Tamam"));
    bb->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("İptal"));
    left->addWidget(bb);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(bb, &QDialogButtonBox::accepted, this, [this, sync] {
        sync();
        m_tool = m_work;
        accept();
    });
}

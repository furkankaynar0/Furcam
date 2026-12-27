// Unsur Bul penceresi (torna)
#include "OpForm.h"
#include "DialogUndo.h"
#include "LatheDialogs.h"
#include "Art.h"
#include "Theme.h"

#include <QJsonObject>
#include <QJsonDocument>
#include <QJsonArray>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QTabWidget>
#include <QVBoxLayout>

using namespace lathe;

namespace {

// Kesit resmi: çelik gövde, programın renginde unsur çizgileri (dış profil, yüzeyler, iç çap)
class FeaturePicture : public QWidget {
public:
    int kind = 0;  // 0 Unsur Bul ana resim, 1 Z sınırı yok, 2 kanallar profile dahil
    explicit FeaturePicture(int k, QSize sz) : kind(k) { setFixedSize(sz); }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const double W = width(), H = height();
        auto P = [&](double x, double y) { return QPointF(W * x, H * y); };
        // gövde (eksen ortada)
        QPolygonF body;
        if (kind == 0)
            body = {P(0.06, 0.18), P(0.22, 0.18), P(0.24, 0.08), P(0.68, 0.08), P(0.82, 0.2), P(0.86, 0.2), P(0.86, 0.8), P(0.82, 0.8),
                    P(0.68, 0.92), P(0.24, 0.92), P(0.22, 0.82), P(0.06, 0.82)};
        else
            body = {P(0.06, 0.15), P(0.62, 0.15), P(0.62, 0.3), P(0.9, 0.3), P(0.9, 0.7), P(0.62, 0.7), P(0.62, 0.85), P(0.06, 0.85)};
        QLinearGradient g(0, 0, 0, H);
        g.setColorAt(0, QColor(168, 178, 186));
        g.setColorAt(0.35, QColor(236, 240, 243));
        g.setColorAt(0.5, QColor(196, 204, 210));
        g.setColorAt(0.65, QColor(236, 240, 243));
        g.setColorAt(1, QColor(150, 160, 168));
        p.setPen(QPen(QColor(90, 110, 130), 1));
        p.setBrush(g);
        p.drawPolygon(body);
        // iç delik
        QRectF bore = kind == 0 ? QRectF(P(0.06, 0.38), P(0.58, 0.62)) : QRectF(P(0.5, 0.42), P(0.9, 0.58));
        QLinearGradient gb(0, bore.top(), 0, bore.bottom());
        gb.setColorAt(0, QColor(70, 82, 92));
        gb.setColorAt(0.5, QColor(176, 186, 194));
        gb.setColorAt(1, QColor(70, 82, 92));
        p.setBrush(gb);
        p.drawRect(bore);
        if (kind == 0) p.drawRect(QRectF(P(0.58, 0.44), P(0.86, 0.56)));
        // eksen
        p.setPen(QPen(QColor(40, 40, 40), 1, Qt::DashDotLine));
        p.drawLine(P(0.02, 0.5), P(0.96, 0.5));
        p.setBrush(QColor(240, 240, 240));
        p.setPen(QPen(Qt::black, 1));
        p.drawEllipse(kind == 0 ? P(0.04, 0.5) : P(0.9, 0.5), 4, 4);
        // unsurlar
        p.setPen(QPen(currentTheme().ribbon.accentBright, 3));
        p.setBrush(Qt::NoBrush);
        if (kind == 0) {
            p.drawPolyline(QPolygonF{P(0.06, 0.38), P(0.06, 0.18), P(0.22, 0.18), P(0.24, 0.08), P(0.68, 0.08), P(0.82, 0.2), P(0.86, 0.2)});
            p.drawPolyline(QPolygonF{P(0.06, 0.62), P(0.06, 0.82), P(0.22, 0.82), P(0.24, 0.92), P(0.68, 0.92), P(0.82, 0.8), P(0.86, 0.8)});
            p.drawPolyline(QPolygonF{P(0.06, 0.38), P(0.58, 0.38), P(0.58, 0.44)});
            p.drawPolyline(QPolygonF{P(0.06, 0.62), P(0.58, 0.62), P(0.58, 0.56)});
        } else if (kind == 1) {
            p.drawPolyline(QPolygonF{P(0.2, 0.15), P(0.62, 0.15), P(0.62, 0.3), P(0.9, 0.3)});
            p.drawPolyline(QPolygonF{P(0.2, 0.85), P(0.62, 0.85), P(0.62, 0.7), P(0.9, 0.7)});
            p.fillRect(QRectF(P(0.4, 0.1), P(0.44, 0.2)), palette().color(QPalette::Window));
        } else {
            p.drawPolyline(QPolygonF{P(0.06, 0.15), P(0.4, 0.15), P(0.4, 0.22), P(0.46, 0.22), P(0.46, 0.15), P(0.62, 0.15), P(0.62, 0.3), P(0.9, 0.3)});
            p.drawPolyline(QPolygonF{P(0.06, 0.85), P(0.4, 0.85), P(0.4, 0.78), P(0.46, 0.78), P(0.46, 0.85), P(0.62, 0.85), P(0.62, 0.7), P(0.9, 0.7)});
        }
    }
};

QCheckBox *chk(bool v) {
    auto *c = new QCheckBox;
    c->setChecked(v);
    return c;
}

}  // namespace

LatheFeatureDialog::LatheFeatureDialog(LatheFeatureOptions &opt, QWidget *parent) : QDialog(parent), m_opt(opt), m_work(opt) {
    setWindowTitle(QStringLiteral("Unsur Bul"));
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    auto *title = new QLabel(QStringLiteral("Unsur bul"));
    QFont tf = title->font();
    tf.setPointSizeF(tf.pointSizeF() * 1.6);
    title->setFont(tf);
    title->setMinimumHeight(40);
    title->setIndent(14);
    v->addWidget(title);
    auto *tabs = new QTabWidget;
    v->addWidget(tabs, 1);
    LatheFeatureOptions &w = m_work;

    // ---------- Torna ----------
    auto *tp = new QWidget;
    auto *tl = new QVBoxLayout(tp);
    auto *pic = new FeaturePicture(0, QSize(300, 150));
    auto *pr = new QHBoxLayout;
    pr->addStretch(1);
    pr->addWidget(pic);
    pr->addStretch(1);
    tl->addLayout(pr);
    auto *top = new QGridLayout;
    auto *cFind = chk(w.findTurn), *cFront = chk(w.onlyFront), *cBack = chk(w.onlyBack);
    top->addWidget(new QLabel(sentenceCase(QStringLiteral("Torna Unsurlarını Bul"))), 0, 0, Qt::AlignLeft | Qt::AlignVCenter);
    top->addWidget(cFind, 0, 1);
    top->addWidget(new QLabel(sentenceCase(QStringLiteral("Sadece Ön Unsurlar"))), 0, 2, Qt::AlignLeft | Qt::AlignVCenter);
    top->addWidget(cFront, 0, 3);
    top->addWidget(new QLabel(sentenceCase(QStringLiteral("Sadece Arka Unsur"))), 1, 2, Qt::AlignLeft | Qt::AlignVCenter);
    top->addWidget(cBack, 1, 3);
    tl->addLayout(top);
    QObject::connect(cFront, &QCheckBox::toggled, this, [cBack](bool on) { if (on) cBack->setChecked(false); });
    QObject::connect(cBack, &QCheckBox::toggled, this, [cFront](bool on) { if (on) cFront->setChecked(false); });

    auto *g1 = new QGroupBox(QStringLiteral("Torna ve Yüzey Seçenekleri"));
    auto *gl = new QGridLayout(g1);
    auto *cProf = chk(w.profile), *cFF = chk(w.frontFace), *cBF = chk(w.backFace), *cGr = chk(w.groove), *cTh = chk(w.thread);
    cTh->setToolTip(QStringLiteral("STEP modelinde diş geometrisi yoktur: standart metrik çaptaki, önünde pah veya arkasında çıkış kanalı olan silindir diş sayılır (tahmini)"));
    const QStringList left = {QStringLiteral("Torna Profili"), QStringLiteral("Ön Yüzey Profili"), QStringLiteral("Arka Yüzey Profili"), QStringLiteral("Kanal"), QStringLiteral("Diş")};
    QCheckBox *lc[5] = {cProf, cFF, cBF, cGr, cTh};
    for (int i = 0; i < 5; ++i) {
        gl->addWidget(new QLabel(sentenceCase(left[i])), i, 0, Qt::AlignLeft | Qt::AlignVCenter);
        gl->addWidget(lc[i], i, 1);
    }
    auto combo = [](const QStringList &items, int cur) {
        auto *c = new QComboBox;
        c->addItems(items);
        c->setCurrentIndex(std::clamp(cur, 0, int(items.size()) - 1));
        return c;
    };
    auto *fs = combo({QStringLiteral("Otomatik"), QStringLiteral("Merkezçizgisi")}, w.frontStart);
    auto *fe = combo({QStringLiteral("Max X Bitir"), QStringLiteral("Sonuna Kadar")}, w.frontEnd);
    auto *ffe = combo({QStringLiteral("Merkezçizgisi"), QStringLiteral("Delik Çapı")}, w.frontFaceEnd);
    auto *bs = combo({QStringLiteral("Otomatik"), QStringLiteral("Merkezçizgisi")}, w.backStart);
    auto *bsf = combo({QStringLiteral("Max X Bitir")}, 0);
    bsf->setEnabled(false);
    auto *bfe = combo({QStringLiteral("Merkezçizgisi"), QStringLiteral("Delik Çapı")}, w.backFaceEnd);
    fe->setToolTip(QStringLiteral("Max X Bitir: ön profil en büyük çapta biter (gerisi arka bağlamada)\nSonuna Kadar: parçanın sonuna kadar"));
    const QStringList right = {QStringLiteral("Ön Başlangıcı"), QStringLiteral("Ön Bitimi"), QStringLiteral("Ön Yüzey Bitimi"), QStringLiteral("Arka Başlangıcı"),
                               QStringLiteral("Arka Yüzey"), QStringLiteral("Arka Yüzey Bitimi")};
    QComboBox *rc[6] = {fs, fe, ffe, bs, bsf, bfe};
    for (int i = 0; i < 6; ++i) {
        gl->addWidget(new QLabel(sentenceCase(right[i])), i, 2, Qt::AlignLeft | Qt::AlignVCenter);
        gl->addWidget(rc[i], i, 3);
    }
    tl->addWidget(g1);

    auto *g2 = new QGroupBox(QStringLiteral("İç Çap Seçenekleri"));
    auto *g2l = new QGridLayout(g2);
    auto *cIn = chk(w.innerProfile);
    auto *minD = new QDoubleSpinBox;
    minD->setRange(0, 2000);
    minD->setDecimals(2);
    minD->setValue(w.minDia);
    minD->setSuffix(QStringLiteral(" mm"));
    minD->setToolTip(QStringLiteral("Bu çaptan küçük eksen delikleri matkapla delinir (Eksen deliği unsuru), büyükler iç çap profili olur"));
    auto *ifs = combo({QStringLiteral("Min X"), QStringLiteral("Max X")}, w.innerFrontStart);
    auto *ife = combo({QStringLiteral("Min X Bitir"), QStringLiteral("Sonuna Kadar")}, w.innerFrontEnd);
    auto *ibs = combo({QStringLiteral("Min X")}, 0);
    auto *ibf = combo({QStringLiteral("Min X Bitir")}, 0);
    ibs->setEnabled(false);
    ibf->setEnabled(false);
    g2l->addWidget(new QLabel(sentenceCase(QStringLiteral("İç Çap Profili"))), 0, 0, Qt::AlignLeft | Qt::AlignVCenter);
    g2l->addWidget(cIn, 0, 1);
    g2l->addWidget(new QLabel(sentenceCase(QStringLiteral("Minimum Çap"))), 0, 2, Qt::AlignLeft | Qt::AlignVCenter);
    g2l->addWidget(minD, 0, 3);
    g2l->addWidget(new QLabel(sentenceCase(QStringLiteral("Ön Başlangıcı"))), 1, 0, Qt::AlignLeft | Qt::AlignVCenter);
    g2l->addWidget(ifs, 1, 1);
    g2l->addWidget(new QLabel(sentenceCase(QStringLiteral("Arka Başlangıcı"))), 1, 2, Qt::AlignLeft | Qt::AlignVCenter);
    g2l->addWidget(ibs, 1, 3);
    g2l->addWidget(new QLabel(sentenceCase(QStringLiteral("Ön Bitimi"))), 2, 0, Qt::AlignLeft | Qt::AlignVCenter);
    g2l->addWidget(ife, 2, 1);
    g2l->addWidget(new QLabel(sentenceCase(QStringLiteral("Arka Yüzey"))), 2, 2, Qt::AlignLeft | Qt::AlignVCenter);
    g2l->addWidget(ibf, 2, 3);
    tl->addWidget(g2);
    auto *edRow = new QHBoxLayout;
    edRow->addStretch(1);
    edRow->addWidget(new QLabel(QStringLiteral("Torna Seçenekleri")));
    auto *ed = new QPushButton(QStringLiteral("Düzenle..."));
    ed->setMinimumWidth(120);
    edRow->addWidget(ed);
    tl->addLayout(edRow);
    tl->addStretch(1);
    tabs->addTab(tp, QStringLiteral("Torna"));
    connect(ed, &QPushButton::clicked, this, [this] { showTornaOptions(); });
    auto syncTurn = [=] {
        const bool on = cFind->isChecked();
        for (QWidget *x : std::initializer_list<QWidget *>{cFront, cBack, g1, g2}) x->setEnabled(on);
    };
    connect(cFind, &QCheckBox::toggled, this, syncTurn);
    syncTurn();
    m_apply.push_back([=, &w] {
        w.findTurn = cFind->isChecked(); w.onlyFront = cFront->isChecked(); w.onlyBack = cBack->isChecked();
        w.profile = cProf->isChecked(); w.frontFace = cFF->isChecked(); w.backFace = cBF->isChecked(); w.groove = cGr->isChecked(); w.thread = cTh->isChecked();
        w.frontStart = fs->currentIndex(); w.frontEnd = fe->currentIndex(); w.frontFaceEnd = ffe->currentIndex();
        w.backStart = bs->currentIndex(); w.backFaceEnd = bfe->currentIndex();
        w.innerProfile = cIn->isChecked(); w.minDia = minD->value(); w.innerFrontStart = ifs->currentIndex(); w.innerFrontEnd = ife->currentIndex();
    });

    // ---------- Freze ----------
    auto *fp = new QWidget;
    auto *ff = new QFormLayout(fp);
    ff->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    auto *cMill = chk(w.findMill), *cAx = chk(w.axialHoles), *cRad = chk(w.radialHoles);
    auto *maxH = new QDoubleSpinBox;
    maxH->setRange(0.5, 500);
    maxH->setDecimals(2);
    maxH->setValue(w.maxHoleDia);
    maxH->setSuffix(QStringLiteral(" mm"));
    ff->addRow(QStringLiteral("C Ekseni Unsurlarını Bul"), cMill);
    ff->addRow(QStringLiteral("Eksenel Delikler (alında)"), cAx);
    ff->addRow(QStringLiteral("Radyal Delikler (çevrede)"), cRad);
    ff->addRow(QStringLiteral("Maksimum Delik Çapı"), maxH);
    auto *cFm = chk(w.faceMill), *cSm = chk(w.sideMill);
    ff->addRow(QStringLiteral("Alından Freze (cep, anahtar ağzı, altıgen)"), cFm);
    ff->addRow(QStringLiteral("Yandan Freze (kama kanalı, çevre cebi)"), cSm);
    auto *fnote = new QLabel(QStringLiteral("Delikler STEP / IGES modelinin silindir yüzeylerinden bulunur (STL'de bulunmaz). "
                                            "Torna eksenine açılı delikler listelenir ama işlenemez (tezgahta B ekseni yok). "
                                            "Freze unsurları modelin eksene dik kesitlerinin tornalanmış profille farkından bulunur: "
                                            "üstü açık olanlar alından (G12.1, eksenel freze), çevreye açık olanlar yandan (G07.1, radyal freze) işlenir."));
    fnote->setWordWrap(true);
    fnote->setStyleSheet(QStringLiteral("color: palette(dark);"));
    ff->addRow(fnote);
    tabs->addTab(fp, QStringLiteral("Freze"));
    m_apply.push_back([=, &w] { w.findMill = cMill->isChecked(); w.axialHoles = cAx->isChecked(); w.radialHoles = cRad->isChecked(); w.maxHoleDia = maxH->value(); w.faceMill = cFm->isChecked(); w.sideMill = cSm->isChecked(); });

    // ---------- Seçenekler ----------
    auto *sp = new QWidget;
    auto *sf = new QFormLayout(sp);
    sf->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    auto *snote = new QLabel(QStringLiteral("Bulunan unsurlar soldaki Unsurlar sekmesinde listelenir. Unsura çift tıklayınca önerilen işlem, "
                                            "sağ tıklayınca diğer işlemler eklenir; işlem unsurun Z aralığı ve ölçüleriyle açılır. "
                                            "Profil değişince (eksen, ters çevirme, döndürme) unsurlar kendiliğinden yeniden bulunur."));
    snote->setWordWrap(true);
    snote->setStyleSheet(QStringLiteral("color: palette(dark);"));
    sf->addRow(snote);
    tabs->addTab(sp, QStringLiteral("Seçenekler"));

    for (QLabel *l : findChildren<QLabel *>()) l->setText(sentenceCase(l->text()));
    for (QGroupBox *b : findChildren<QGroupBox *>()) b->setTitle(sentenceCase(b->title()));

    // alt şerit
    auto *band = new QWidget;
    band->setObjectName(QStringLiteral("fcBottom"));
    band->setAttribute(Qt::WA_StyledBackground);
    band->setStyleSheet(dialogFootStyle());
    auto *bl = new QHBoxLayout(band);
    bl->addStretch(1);
    auto *ok = new QPushButton(QStringLiteral("Tamam"));
    auto *cancel = new QPushButton(QStringLiteral("Vazgeç"));
    ok->setObjectName(QStringLiteral("ok"));
    bl->addWidget(cancel);
    bl->addWidget(ok);
    v->addWidget(band);
    connect(ok, &QPushButton::clicked, this, [this] {
        for (auto &a : m_apply) a();
        m_opt = m_work;
        accept();
    });
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    resize(640, 720);
    dialogundo::keep(this, &m_work, [this] { return QJsonDocument(m_work.toJson()).toJson(QJsonDocument::Compact); });  // Torna Seçenekleri penceresi
}

void LatheFeatureDialog::showTornaOptions() {
    LatheFeatureOptions &w = m_work;
    QDialog d(this);
    d.setWindowTitle(QStringLiteral("Torna Seçenekleri"));
    auto *v = new QVBoxLayout(&d);
    auto *tabs = new QTabWidget;
    auto *pg = new QWidget;
    auto *g = new QGridLayout(pg);
    auto *pics = new QHBoxLayout;
    pics->addStretch(1);
    pics->addWidget(new FeaturePicture(1, QSize(170, 130)));
    pics->addSpacing(30);
    pics->addWidget(new FeaturePicture(2, QSize(170, 130)));
    pics->addStretch(1);
    g->addLayout(pics, 0, 0, 1, 4);
    auto dsb = [](double val, double hi) {
        auto *s = new QDoubleSpinBox;
        s->setRange(0, hi);
        s->setDecimals(2);
        s->setValue(val);
        s->setSpecialValueText(QStringLiteral("0"));
        return s;
    };
    auto *tz = dsb(w.turnZLimit, 5000), *btz = dsb(w.backTurnZLimit, 5000), *iz = dsb(w.innerZLimit, 5000), *bbz = dsb(w.backBarZLimit, 5000);
    tz->setToolTip(QStringLiteral("0 = sınır yok. Ör. 50: dış profil alından 50 mm geriye kadar"));
    auto *full = chk(w.fullLimit), *depthDrill = chk(w.innerDepthToDrill), *cl = chk(w.removeHoleCenterline), *pat = chk(w.matchPatterns);
    auto *pg1 = chk(w.profileIncludesGrooves), *fg = chk(w.faceIncludesGrooves), *ig = chk(w.innerIncludesGrooves), *ptf = chk(w.includePatternFeatures);
    pg1->setToolTip(QStringLiteral("İşaretli: torna profili kanalların içinden geçer (işlemde Terskesimleri Yoksay kapanır)"));
    struct Row { const char *l; QWidget *a; const char *r; QWidget *b; };
    const Row rows[] = {{"Torna Z Sınırı", tz, "İç Çap Z Sınırı", iz},
                        {"Arka Torna Z Sınırlaması", btz, "Ters Bara Z Sınırlaması", bbz},
                        {"Tam Sınır", full, "Torna Profili Kanalları içerir", pg1},
                        {"İç Çap Derinliği Matkap Çapına Kadar", depthDrill, "Yüzey Profili Kanalları içerir", fg},
                        {"Delik Merkezçizgisini Kaldır", cl, "İç Çap Unsuru Kanalları içerir", ig},
                        {"Şablonları Eşleştir", pat, "Profillerdeki Şablon Unsurları Dahil", ptf}};
    int r = 1;
    for (const Row &x : rows) {
        g->addWidget(new QLabel(sentenceCase(QString::fromUtf8(x.l))), r, 0, Qt::AlignLeft | Qt::AlignVCenter);
        g->addWidget(x.a, r, 1);
        g->addWidget(new QLabel(sentenceCase(QString::fromUtf8(x.r))), r, 2, Qt::AlignLeft | Qt::AlignVCenter);
        g->addWidget(x.b, r, 3);
        ++r;
    }
    auto *kg = new QGroupBox(QStringLiteral("Kanal Seçenekleri"));
    auto *kl = new QGridLayout(kg);
    auto *mw = dsb(w.grooveMaxWidth, 1000), *md = dsb(w.grooveMinDepth, 500);
    auto *merge = chk(w.mergeStepGrooves);
    mw->setToolTip(QStringLiteral("Bundan geniş girintiler kanal sayılmaz (ters kesim / profil)"));
    kl->addWidget(new QLabel(sentenceCase(QStringLiteral("Maksimum Genişlik"))), 0, 0, Qt::AlignLeft | Qt::AlignVCenter);
    kl->addWidget(mw, 0, 1);
    kl->addWidget(new QLabel(sentenceCase(QStringLiteral("Minimum Derinlik"))), 0, 2, Qt::AlignLeft | Qt::AlignVCenter);
    kl->addWidget(md, 0, 3);
    kl->addWidget(new QLabel(sentenceCase(QStringLiteral("Kademeli Kanal Unsurlarını Birleştir"))), 1, 0, Qt::AlignLeft | Qt::AlignVCenter);
    kl->addWidget(merge, 1, 1);
    g->addWidget(kg, r, 0, 1, 4);
    for (QLabel *l : pg->findChildren<QLabel *>()) l->setText(sentenceCase(l->text()));
    for (QGroupBox *b : pg->findChildren<QGroupBox *>()) b->setTitle(sentenceCase(b->title()));
    tabs->addTab(pg, QStringLiteral("Genel"));
    v->addWidget(tabs);
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel | QDialogButtonBox::Help);
    bb->button(QDialogButtonBox::Ok)->setText(QStringLiteral("TAMAM"));
    bb->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("İptal"));
    bb->button(QDialogButtonBox::Help)->setText(QStringLiteral("Yardım"));
    v->addWidget(bb);
    connect(bb, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    if (qEnvironmentVariableIsSet("FURCAM_SHOT_DIALOG")) {
        d.resize(760, 560);
        d.show();
        d.grab().save(qEnvironmentVariable("FURCAM_SHOT_DIALOG"));
        return;
    }
    if (d.exec() != QDialog::Accepted) return;
    w.turnZLimit = tz->value(); w.backTurnZLimit = btz->value(); w.innerZLimit = iz->value(); w.backBarZLimit = bbz->value();
    w.fullLimit = full->isChecked(); w.innerDepthToDrill = depthDrill->isChecked(); w.removeHoleCenterline = cl->isChecked(); w.matchPatterns = pat->isChecked();
    w.profileIncludesGrooves = pg1->isChecked(); w.faceIncludesGrooves = fg->isChecked(); w.innerIncludesGrooves = ig->isChecked(); w.includePatternFeatures = ptf->isChecked();
    w.grooveMaxWidth = mw->value(); w.grooveMinDepth = md->value(); w.mergeStepGrooves = merge->isChecked();
}

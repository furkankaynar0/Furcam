#include "OperationDialog.h"

#include "ToolLibraryDialog.h"
#include "ToolPictures.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace {
QDoubleSpinBox *dspin(double v, double lo, double hi, const QString &suffix, int dec = 3) {
    auto *s = new QDoubleSpinBox;
    s->setRange(lo, hi);
    s->setDecimals(dec);
    s->setValue(v);
    s->setSuffix(suffix);
    s->setAccelerated(true);
    return s;
}
}  // namespace

OperationDialog::OperationDialog(const Operation &op, const MachiningContext &ctx, MaterialGroup material, int maxRpm, QWidget *parent)
    : QDialog(parent), m_op(op), m_ctx(ctx), m_material(material), m_maxRpm(maxRpm) {
    setWindowTitle(op.typeName());
    const OpParams &p = op.p;
    const OpType t = op.type;
    const bool troch = t == OpType::TrochoidalSlot, adaptive = t == OpType::AdaptiveRough;
    const bool gun = t == OpType::GunDrill, thread = t == OpType::ThreadMill, engr = t == OpType::Engrave, txt = t == OpType::TextEngrave;
    const bool drillLike = t == OpType::Drilling || gun;
    const bool proj = t == OpType::ProjectCurve || t == OpType::ProjectBoundary || t == OpType::ProjectFlow || t == OpType::ProjectCircular;
    const bool extra3D = t == OpType::FloorFinish || t == OpType::CornerClean || t == OpType::SpringPass || t == OpType::Scallop ||
                         t == OpType::PlungeRough || t == OpType::SurfaceForm || proj;
    const bool is2D = t == OpType::Facing || t == OpType::Contour2D || t == OpType::Pocket2D || drillLike || t == OpType::Chamfer2D || troch ||
                      thread || engr || txt;
    const bool needsGeom = t == OpType::Contour2D || t == OpType::Pocket2D || drillLike || t == OpType::Chamfer2D || troch || thread || engr ||
                           t == OpType::ProjectCurve || t == OpType::ProjectFlow || t == OpType::ProjectBoundary || t == OpType::ProjectCircular;
    const bool is3D = t == OpType::ZLevelRough || t == OpType::ParallelFinish || t == OpType::ZConstFinish || t == OpType::RestRough || adaptive ||
                      extra3D;
    const bool isRough3D = t == OpType::ZLevelRough || t == OpType::RestRough || adaptive || t == OpType::PlungeRough;
    const QString mm = QStringLiteral(" mm");

    // Genel
    auto *gen = new QGroupBox(QStringLiteral("Takım ve kesme değerleri"));
    auto *gf = new QFormLayout(gen);
    m_name = new QLineEdit(op.name);
    gf->addRow(QStringLiteral("İşlem adı"), m_name);
    m_tool = new QComboBox;
    m_tool->setIconSize(QSize(20, 20));
    fillToolCombo(m_tool, p.toolNumber);
    auto *libBtn = new QPushButton(QStringLiteral("Kütüphane…"));
    libBtn->setToolTip(QStringLiteral("Takım deposunu aç: takım seç, yeni takım oluştur veya düzenle."));
    connect(libBtn, &QPushButton::clicked, this, &OperationDialog::openLibrary);
    auto *toolRow = new QHBoxLayout;
    toolRow->addWidget(m_tool, 1);
    toolRow->addWidget(libBtn);
    gf->addRow(QStringLiteral("Takım"), toolRow);
    m_rpm = new QSpinBox;
    m_rpm->setRange(50, 30000);
    m_rpm->setValue(p.rpm);
    m_rpm->setSuffix(QStringLiteral(" dev/dk"));
    m_feed = dspin(p.feed, 1, 20000, QStringLiteral(" mm/dk"), 0);
    m_plunge = dspin(p.plungeFeed, 1, 20000, QStringLiteral(" mm/dk"), 0);
    auto *sug = new QPushButton(QStringLiteral("Malzemeye göre öner"));
    connect(sug, &QPushButton::clicked, this, &OperationDialog::suggest);
    auto *rpmRow = new QHBoxLayout;
    rpmRow->addWidget(m_rpm, 1);
    rpmRow->addWidget(sug);
    gf->addRow(QStringLiteral("Devir (S)"), rpmRow);
    gf->addRow(QStringLiteral("İlerleme (F)"), m_feed);
    if (!drillLike) gf->addRow(QStringLiteral("Dalma ilerlemesi"), m_plunge);
    m_coolant = new QCheckBox(QStringLiteral("Soğutma sıvısı (M08)"));
    m_coolant->setChecked(p.coolant);
    gf->addRow(m_coolant);

    // Strateji
    auto *str = new QGroupBox(QStringLiteral("Strateji"));
    auto *sf = new QFormLayout(str);
    m_safeZ = dspin(p.safeZ, 1, 200, mm, 2);
    sf->addRow(QStringLiteral("Güvenli yükseklik (ham parça üstü +)"), m_safeZ);
    if (is2D) {
        m_topZ = dspin(p.topZ, -1000, 1000, mm);
        m_bottomZ = dspin(p.bottomZ, -1000, 1000, mm);
        sf->addRow(QStringLiteral("Üst Z (model koordinatı)"), m_topZ);
        if (t != OpType::Chamfer2D)
            sf->addRow(drillLike ? QStringLiteral("Delik dibi Z (takım ucu)") : QStringLiteral("Alt Z (model koordinatı)"), m_bottomZ);
    }
    if (!drillLike && !thread && t != OpType::ParallelFinish && t != OpType::ZConstFinish && t != OpType::Chamfer2D && t != OpType::FloorFinish &&
        t != OpType::CornerClean && t != OpType::SpringPass && t != OpType::Scallop && t != OpType::SurfaceForm && !proj) {
        m_stepDown = dspin(p.stepDown, 0.01, 100, mm);
        sf->addRow(QStringLiteral("Paso derinliği"), m_stepDown);
    }
    if (t == OpType::Facing || t == OpType::Pocket2D || isRough3D || t == OpType::ParallelFinish || t == OpType::FloorFinish ||
        t == OpType::Scallop || t == OpType::SurfaceForm || proj) {
        m_stepOver = dspin(p.stepOverPct, 1, 100, QStringLiteral(" % (takım çapının)"), 1);
        sf->addRow(QStringLiteral("Yan paso"), m_stepOver);
    }
    if (adaptive || troch) {
        m_stepOver = dspin(p.stepOverPct, 2, 50, QStringLiteral(" % (takım çapının)"), 1);
        m_stepOver->setToolTip(QStringLiteral("Takımın yandan en fazla ne kadar malzemeye gireceği. Adaptif işlemede %8–15 önerilir; "
                                              "küçük kavramayla paso derinliği takım boyuna kadar artırılabilir ve ilerleme yükseltilir."));
        sf->addRow(QStringLiteral("Radyal kavrama (ae)"), m_stepOver);
        connect(m_stepOver, &QDoubleSpinBox::valueChanged, this, &OperationDialog::suggest);
    }
    if (troch) {
        m_slotWidth = dspin(p.slotWidth, 1, 200, mm, 2);
        m_slotWidth->setToolTip(QStringLiteral("Kanal genişliği takım çapından büyük olmalı (öneri: çapın 1,3–1,8 katı)."));
        sf->addRow(QStringLiteral("Kanal genişliği"), m_slotWidth);
    }
    if (t == OpType::Contour2D || t == OpType::Pocket2D || is3D || troch || thread) {
        m_allow = dspin(p.allowance, -5, 20, mm);
        sf->addRow(QStringLiteral("Bırakılacak pay"), m_allow);
    }
    if (t == OpType::Contour2D || t == OpType::Pocket2D || isRough3D || troch) {
        m_ramp = dspin(p.rampAngle, 0.5, 45, QStringLiteral("°"), 1);
        sf->addRow(adaptive || troch ? QStringLiteral("Helis açısı") : QStringLiteral("Rampa açısı"), m_ramp);
    }
    if (t == OpType::Contour2D || t == OpType::Chamfer2D) {
        m_side = new QComboBox;
        m_side->addItems({QStringLiteral("Dış (takım konturun dışında)"), QStringLiteral("İç (takım konturun içinde)")});
        if (t == OpType::Contour2D) m_side->addItem(QStringLiteral("Çizgi üzerinde"));
        m_side->setCurrentIndex(static_cast<int>(p.side));
        sf->addRow(QStringLiteral("Taraf"), m_side);
    }
    if (t == OpType::Chamfer2D) {
        m_chamferW = dspin(p.chamferWidth, 0.05, 20, mm);
        sf->addRow(QStringLiteral("Pah genişliği"), m_chamferW);
        m_chamferTip = dspin(p.chamferTipClear, 0, 5, mm);
        m_chamferTip->setToolTip(QStringLiteral("Takımın sivri ucu kesmesin diye pahın altına inilen ek derinlik."));
        sf->addRow(QStringLiteral("Uç payı"), m_chamferTip);
    }
    if (t == OpType::Contour2D || t == OpType::Pocket2D || t == OpType::Chamfer2D || adaptive || troch || thread || t == OpType::Scallop || proj) {
        m_climb = new QCheckBox(QStringLiteral("Tırmanma frezeleme (önerilen)"));
        m_climb->setChecked(p.climb);
        sf->addRow(m_climb);
    }
    if (thread) {
        m_threadDia = dspin(p.threadDia, 1, 200, mm, 2);
        sf->addRow(QStringLiteral("Diş nominal çapı"), m_threadDia);
        m_threadPitch = dspin(p.threadPitch, 0.1, 10, mm, 3);
        sf->addRow(QStringLiteral("Diş adımı"), m_threadPitch);
        m_threadInt = new QComboBox;
        m_threadInt->addItems({QStringLiteral("İç diş (delik)"), QStringLiteral("Dış diş (zımba)")});
        m_threadInt->setCurrentIndex(p.threadInternal ? 0 : 1);
        sf->addRow(QStringLiteral("Diş tipi"), m_threadInt);
    }
    if (txt) {
        m_text = new QLineEdit(p.text);
        sf->addRow(QStringLiteral("Yazı"), m_text);
        m_textFont = new QLineEdit(p.textFont);
        sf->addRow(QStringLiteral("Yazı tipi"), m_textFont);
        m_textHeight = dspin(p.textHeight, 0.5, 200, mm, 2);
        sf->addRow(QStringLiteral("Büyük harf yüksekliği"), m_textHeight);
        m_textX = dspin(p.textX, -2000, 2000, mm, 2);
        sf->addRow(QStringLiteral("Başlangıç X"), m_textX);
        m_textY = dspin(p.textY, -2000, 2000, mm, 2);
        sf->addRow(QStringLiteral("Başlangıç Y"), m_textY);
        m_textAngle = dspin(p.textAngle, -360, 360, QStringLiteral("°"), 1);
        sf->addRow(QStringLiteral("Açı"), m_textAngle);
    }
    if (t == OpType::Scallop || t == OpType::ProjectBoundary || t == OpType::ProjectFlow || t == OpType::ProjectCircular) {
        m_passes = new QSpinBox;
        m_passes->setRange(0, 5000);
        m_passes->setSpecialValueText(QStringLiteral("Otomatik (tamamı)"));
        m_passes->setValue(p.passes);
        sf->addRow(QStringLiteral("Paso sayısı"), m_passes);
        m_insideOut = new QCheckBox(t == OpType::ProjectCircular ? QStringLiteral("İçten dışa") : QStringLiteral("İçten dışa (aksi halde dıştan içe)"));
        m_insideOut->setChecked(p.insideOut);
        sf->addRow(m_insideOut);
    }
    if (t == OpType::FloorFinish) {
        m_slopeLimit = dspin(p.slopeLimitDeg, 0.5, 20, QStringLiteral("°"), 1);
        m_slopeLimit->setToolTip(QStringLiteral("Bu açıdan yatık olan alanlar 'taban' sayılır."));
        sf->addRow(QStringLiteral("Taban eğim sınırı"), m_slopeLimit);
    }
    if (t == OpType::SpringPass || t == OpType::SurfaceForm) {
        m_zStep = dspin(p.zStep, 0.01, 10, mm);
        sf->addRow(QStringLiteral("Z adımı"), m_zStep);
    }
    if (drillLike) {
        m_cycle = new QComboBox;
        m_cycle->addItems({QStringLiteral("G81 / G82 normal delme"), QStringLiteral("G83 gagalama"), QStringLiteral("G84 kılavuz çekme")});
        m_cycle->setCurrentIndex(static_cast<int>(p.cycle));
        sf->addRow(QStringLiteral("Çevrim"), m_cycle);
        m_peck = dspin(p.peck, 0.1, 50, mm);
        sf->addRow(QStringLiteral("Gagalama derinliği (Q)"), m_peck);
        m_dwell = dspin(p.dwell, 0, 10, QStringLiteral(" sn"), 2);
        sf->addRow(QStringLiteral("Dipte bekleme"), m_dwell);
    }
    if (t == OpType::RestRough) {
        m_refTool = new QComboBox;
        m_refTool->setIconSize(QSize(20, 20));
        fillToolCombo(m_refTool, p.refToolNumber);
        sf->addRow(QStringLiteral("Önceki kaba takım"), m_refTool);
        m_refAllow = dspin(p.refAllowance, 0, 10, mm);
        sf->addRow(QStringLiteral("Önceki işlemin payı"), m_refAllow);
    }
    if (t == OpType::ZConstFinish) {
        m_zStep = dspin(p.zStep, 0.01, 10, mm);
        m_zStep->setToolTip(QStringLiteral("Z seviyeleri arası mesafe. Küre uçta 0.2–0.4 mm iyi yüzey verir."));
        sf->addRow(QStringLiteral("Z adımı"), m_zStep);
    }
    if (t == OpType::ParallelFinish || t == OpType::ZConstFinish) {
        m_slopeMode = new QComboBox;
        m_slopeMode->addItems({QStringLiteral("Tüm yüzey"), QStringLiteral("Yalnız yatık alanlar"), QStringLiteral("Yalnız dik alanlar")});
        m_slopeMode->setCurrentIndex(p.slopeMode);
        sf->addRow(QStringLiteral("Alan seçimi (eğime göre)"), m_slopeMode);
        m_slopeLimit = dspin(p.slopeLimitDeg, 1, 89, QStringLiteral("°"), 1);
        m_slopeLimit->setToolTip(QStringLiteral("Yataydan bu açıdan dik yüzeyler 'dik' sayılır. Paralel bitirmeyi yatık, Z-sabiti dik alanlara verin."));
        sf->addRow(QStringLiteral("Dik / yatık sınırı"), m_slopeLimit);
    }
    if (is3D) {
        m_res = dspin(p.resolution, 0.02, 2, mm, 3);
        m_res->setToolTip(QStringLiteral("Küçük değer daha hassas ama daha yavaş hesap. Bitirmede 0.05–0.1 mm önerilir."));
        sf->addRow(QStringLiteral("Hesap hassasiyeti"), m_res);
    }
    if (t == OpType::ParallelFinish) {
        m_dir = new QComboBox;
        m_dir->addItems({QStringLiteral("X yönünde"), QStringLiteral("Y yönünde")});
        m_dir->setCurrentIndex(std::abs(p.angleDeg - 90) < 1 ? 1 : 0);
        sf->addRow(QStringLiteral("Paso yönü"), m_dir);
    }

    auto *lay = new QVBoxLayout(this);
    auto *cols = new QHBoxLayout;
    auto *left = new QVBoxLayout;
    left->addWidget(gen);
    left->addWidget(str);
    left->addStretch();
    cols->addLayout(left, 1);

    const bool hasFeatures = ctx.features && !ctx.features->empty() && t != OpType::Facing;
    const bool hasDrawing = ctx.drawing && !ctx.drawing->items.empty();
    if (needsGeom && (hasDrawing || !hasFeatures)) {
        auto *geo = new QGroupBox((drillLike || thread) ? QStringLiteral("Delikler (daireler)") : troch ? QStringLiteral("Kanal orta çizgisi") : QStringLiteral("Konturlar"));
        auto *gl = new QVBoxLayout(geo);
        m_geom = new QListWidget;
        if (ctx.drawing) {
            for (int i = 0; i < static_cast<int>(ctx.drawing->items.size()); ++i) {
                const Polyline2D &pl = ctx.drawing->items[static_cast<size_t>(i)];
                if ((drillLike || thread) && !pl.isCircle) continue;
                if ((t == OpType::Pocket2D || t == OpType::Chamfer2D) && !pl.closed) continue;
                auto *it = new QListWidgetItem(QStringLiteral("%1. %2").arg(i + 1).arg(pl.describe()), m_geom);
                it->setData(Qt::UserRole, i);
                it->setFlags(it->flags() | Qt::ItemIsUserCheckable);
                const bool on = std::find(p.geometry.begin(), p.geometry.end(), i) != p.geometry.end();
                it->setCheckState(on ? Qt::Checked : Qt::Unchecked);
            }
        }
        if (m_geom->count() == 0)
            gl->addWidget(new QLabel(QStringLiteral("Uygun çizim yok. Önce Dosya > DXF içe aktar ile çizim açın.")));
        auto *all = new QPushButton(QStringLiteral("Tümünü seç"));
        connect(all, &QPushButton::clicked, this, [this] {
            for (int i = 0; i < m_geom->count(); ++i) m_geom->item(i)->setCheckState(Qt::Checked);
        });
        gl->addWidget(m_geom);
        gl->addWidget(all);
        cols->addWidget(geo, 1);
    }
    if (hasFeatures) {
        auto *fg = new QGroupBox(QStringLiteral("Unsurlar (hiçbiri seçilmezse tüm parça)"));
        auto *fl = new QVBoxLayout(fg);
        m_feat = new QListWidget;
        for (int i = 0; i < static_cast<int>(ctx.features->size()); ++i) {
            const Feature &f = (*ctx.features)[static_cast<size_t>(i)];
            if ((drillLike || thread) && f.type != Feature::Hole) continue;
            if ((t == OpType::Pocket2D || troch) && f.type == Feature::Flat) continue;
            auto *it = new QListWidgetItem(QStringLiteral("%1. %2").arg(i + 1).arg(f.describe()), m_feat);
            it->setData(Qt::UserRole, i);
            it->setFlags(it->flags() | Qt::ItemIsUserCheckable);
            const bool on = std::find(p.features.begin(), p.features.end(), i) != p.features.end();
            it->setCheckState(on ? Qt::Checked : Qt::Unchecked);
        }
        fl->addWidget(m_feat);
        auto *row = new QHBoxLayout;
        auto *all = new QPushButton(QStringLiteral("Tümü"));
        auto *none = new QPushButton(QStringLiteral("Hiçbiri"));
        connect(all, &QPushButton::clicked, this, [this] {
            for (int i = 0; i < m_feat->count(); ++i) m_feat->item(i)->setCheckState(Qt::Checked);
        });
        connect(none, &QPushButton::clicked, this, [this] {
            for (int i = 0; i < m_feat->count(); ++i) m_feat->item(i)->setCheckState(Qt::Unchecked);
        });
        row->addWidget(all);
        row->addWidget(none);
        fl->addLayout(row);
        if (is2D) {
            m_zFromFeat = new QCheckBox(QStringLiteral("Üst/alt Z'yi unsurdan al"));
            m_zFromFeat->setChecked(p.zFromFeatures);
            m_zFromFeat->setToolTip(QStringLiteral("İşaretliyse delik/cep ağzı ve tabanı modelden alınır; yukarıdaki Z değerleri kullanılmaz."));
            fl->addWidget(m_zFromFeat);
        }
        cols->addWidget(fg, 1);
    }
    lay->addLayout(cols);

    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    bb->button(QDialogButtonBox::Ok)->setText(QStringLiteral("Hesapla"));
    bb->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("İptal"));
    connect(bb, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    lay->addWidget(bb);

    // Yeni işlemde devir/ilerleme öner
    if (op.name.isEmpty()) {
        m_name->setText(op.typeName());
        suggest();
    }
    connect(m_tool, &QComboBox::currentIndexChanged, this, &OperationDialog::suggest);
}

void OperationDialog::fillToolCombo(QComboBox *c, int selectNumber) {
    const QSignalBlocker b(c);
    c->clear();
    int sel = 0;
    if (m_ctx.tools) {
        std::vector<const Tool *> list;
        for (const Tool &tl : m_ctx.tools->tools) list.push_back(&tl);
        std::sort(list.begin(), list.end(), [](const Tool *a, const Tool *b) { return a->number < b->number; });
        for (const Tool *tl : list) {
            if (tl->number == selectNumber) sel = c->count();
            c->addItem(toolTypeIcon(tl->type, 20), QStringLiteral("T%1  %2").arg(tl->number).arg(tl->name), tl->number);
            c->setItemData(c->count() - 1, QStringLiteral("%1, Ø%2 mm, kesme boyu %3 mm, taşma %4 mm")
                                                   .arg(toolTypeName(tl->type))
                                                   .arg(tl->diameter)
                                                   .arg(tl->fluteLength)
                                                   .arg(tl->stickout),
                           Qt::ToolTipRole);
        }
    }
    c->setCurrentIndex(sel);
}

void OperationDialog::openLibrary() {
    if (!m_ctx.tools) return;
    const bool hole = m_op.type == OpType::Drilling || m_op.type == OpType::GunDrill;
    int cur = m_tool->currentData().toInt();
    ToolCategory cat = hole ? ToolCategory::Hole : ToolCategory::Milling;
    if (const Tool *t = m_ctx.tools->find(cur)) cat = t->category();
    ToolLibraryDialog dlg(*m_ctx.tools, this, ToolLibraryDialog::Mode::Select, cat, cur);
    dlg.setMachine(m_material, m_maxRpm, 24);
    if (!m_editLib) dlg.setReadOnly(true);
    const bool ok = dlg.exec() == QDialog::Accepted;
    if (m_editLib && dlg.modified()) {
        *m_editLib = dlg.library();
        m_ctx.tools = m_editLib;
        m_libChanged = true;
        const int ref = m_refTool ? m_refTool->currentData().toInt() : 0;
        fillToolCombo(m_tool, cur);
        if (m_refTool) fillToolCombo(m_refTool, ref);
    }
    if (ok && dlg.selectedNumber() > 0) {
        const int i = m_tool->findData(dlg.selectedNumber());
        if (i >= 0) {
            if (i == m_tool->currentIndex()) suggest();
            m_tool->setCurrentIndex(i);
        }
    } else if (m_libChanged) {
        suggest();
    }
}

void OperationDialog::suggest() {
    if (!m_ctx.tools) return;
    const int num = m_tool->currentData().toInt();
    for (const Tool &t : m_ctx.tools->tools)
        if (t.number == num) {
            CuttingData c = suggestCutting(t, m_material, m_maxRpm);
            // Bitirmede ilerlemeyi biraz artır, kaba işlemede aynı bırak
            m_rpm->setValue(c.rpm);
            double feed = c.feed;
            // Küçük radyal kavramada talaş incelir: aynı talaş kalınlığı için ilerleme artırılır (en fazla 2 kat)
            if ((m_op.type == OpType::AdaptiveRough || m_op.type == OpType::TrochoidalSlot) && m_stepOver) {
                const double ae = std::clamp(m_stepOver->value() / 100.0, 0.02, 0.5);
                const double k = 1.0 - 2.0 * ae;
                feed *= std::min(2.0, 1.0 / std::sqrt(std::max(1e-6, 1.0 - k * k)));
            }
            m_feed->setValue(std::round(feed));
            m_plunge->setValue(c.plungeFeed);
            if (m_coolant) m_coolant->setChecked(t.coolant == Coolant::Flood || t.coolant == Coolant::Through);
            if ((m_op.type == OpType::Drilling || m_op.type == OpType::GunDrill) && t.type == ToolType::Tap && m_cycle) m_cycle->setCurrentIndex(2);
            return;
        }
}

Operation OperationDialog::result() const {
    Operation op = m_op;
    OpParams &p = op.p;
    op.name = m_name->text().trimmed().isEmpty() ? op.typeName() : m_name->text().trimmed();
    p.toolNumber = m_tool->currentData().toInt();
    p.rpm = m_rpm->value();
    p.feed = m_feed->value();
    p.plungeFeed = m_plunge->value();
    p.coolant = m_coolant->isChecked();
    p.safeZ = m_safeZ->value();
    if (m_topZ) p.topZ = m_topZ->value();
    if (m_bottomZ) p.bottomZ = m_bottomZ->value();
    if (m_stepDown) p.stepDown = m_stepDown->value();
    if (m_stepOver) p.stepOverPct = m_stepOver->value();
    if (m_allow) p.allowance = m_allow->value();
    if (m_ramp) p.rampAngle = m_ramp->value();
    if (m_side) p.side = static_cast<ContourSide>(m_side->currentIndex());
    if (m_climb) p.climb = m_climb->isChecked();
    if (m_cycle) p.cycle = static_cast<DrillCycle::Kind>(m_cycle->currentIndex());
    if (m_peck) p.peck = m_peck->value();
    if (m_dwell) p.dwell = m_dwell->value();
    if (m_res) p.resolution = m_res->value();
    if (m_dir) p.angleDeg = m_dir->currentIndex() == 1 ? 90 : 0;
    if (m_slopeMode) p.slopeMode = m_slopeMode->currentIndex();
    if (m_slopeLimit) p.slopeLimitDeg = m_slopeLimit->value();
    if (m_zStep) p.zStep = m_zStep->value();
    if (m_refTool) p.refToolNumber = m_refTool->currentData().toInt();
    if (m_refAllow) p.refAllowance = m_refAllow->value();
    if (m_chamferW) p.chamferWidth = m_chamferW->value();
    if (m_chamferTip) p.chamferTipClear = m_chamferTip->value();
    if (m_slotWidth) p.slotWidth = m_slotWidth->value();
    if (m_threadDia) p.threadDia = m_threadDia->value();
    if (m_threadPitch) p.threadPitch = m_threadPitch->value();
    if (m_threadInt) p.threadInternal = m_threadInt->currentIndex() == 0;
    if (m_text) p.text = m_text->text();
    if (m_textFont) p.textFont = m_textFont->text();
    if (m_textHeight) p.textHeight = m_textHeight->value();
    if (m_textX) p.textX = m_textX->value();
    if (m_textY) p.textY = m_textY->value();
    if (m_textAngle) p.textAngle = m_textAngle->value();
    if (m_passes) p.passes = m_passes->value();
    if (m_insideOut) p.insideOut = m_insideOut->isChecked();
    if (m_geom) {
        p.geometry.clear();
        for (int i = 0; i < m_geom->count(); ++i)
            if (m_geom->item(i)->checkState() == Qt::Checked) p.geometry.push_back(m_geom->item(i)->data(Qt::UserRole).toInt());
    }
    if (m_feat) {
        p.features.clear();
        for (int i = 0; i < m_feat->count(); ++i)
            if (m_feat->item(i)->checkState() == Qt::Checked) p.features.push_back(m_feat->item(i)->data(Qt::UserRole).toInt());
    }
    if (m_zFromFeat) p.zFromFeatures = m_zFromFeat->isChecked();
    op.dirty = true;
    return op;
}

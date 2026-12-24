// Geri al / yinele, Del ile silme, işlem kısayolları ve soldaki "Kısayollar" sekmesi
#include "MainWindow.h"
#include "ModelWorkspace.h"
#include "Ribbon.h"
#include "RibbonIcons.h"
#include "Art.h"
#include "Pictograms.h"
#include "OpDialogBase.h"
#include <QTimer>
#include <QCoreApplication>
#include <QFile>
#include <memory>
#include <QRegularExpression>
#include <QMessageBox>

#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QPushButton>
#include <QSpinBox>
#include <QStackedWidget>
#include <QDockWidget>
#include <QHeaderView>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPainterPath>
#include <QStatusBar>
#include <QToolBar>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace {
constexpr size_t kUndoLimit = 60;

}  // namespace

// ============================================================================================
// Geri al / yinele
// ============================================================================================
MainWindow::UndoState MainWindow::snapshot(const QString &label) const {
    UndoState s;
    s.ops = m_ops;
    s.tools = m_tools;
    s.activeTool = m_activeTool;
    s.selectedOp = m_selectedOp;
    s.label = label;
    for (const MillSetup &o : m_setups) {
        s.otherTools.emplace_back();
        for (const Operation &op : o.ops) s.otherTools.back().emplace_back(op.p.toolNumber, op.p.refToolNumber);
    }
    return s;
}

void MainWindow::commitUndo(UndoState s) {
    settleJobs(s.ops);  // pencere açıkken biten arka plan hesapları
    m_undo.push_back(std::move(s));
    if (m_undo.size() > kUndoLimit) m_undo.erase(m_undo.begin());
    m_redo.clear();
    updateUndoActions();
}

void MainWindow::clearUndo() {
    m_undo.clear();
    m_redo.clear();
    updateUndoActions();
}

void MainWindow::restoreState(UndoState &s) {
    settleJobs(s.ops);
    std::swap(m_ops, s.ops);
    if (std::any_of(m_ops.begin(), m_ops.end(), [](const Operation &o) { return o.queued; })) QTimer::singleShot(0, this, &MainWindow::pumpBackground);
    for (size_t i = 0; i < std::min(m_setups.size(), s.otherTools.size()); ++i)
        for (size_t k = 0; k < std::min(m_setups[i].ops.size(), s.otherTools[i].size()); ++k) {
            std::swap(m_setups[i].ops[k].p.toolNumber, s.otherTools[i][k].first);
            std::swap(m_setups[i].ops[k].p.refToolNumber, s.otherTools[i][k].second);
        }
    std::swap(m_tools, s.tools);
    std::swap(m_activeTool, s.activeTool);
    std::swap(m_selectedOp, s.selectedOp);
    if (m_selectedOp >= static_cast<int>(m_ops.size())) m_selectedOp = -1;
    refreshTree();
    refreshOverlay();
    updateInfo();
}

void MainWindow::undo() {
    if (modelActive()) return m_modeler->undo();
    if (m_undo.empty()) {
        statusBar()->showMessage(QStringLiteral("Geri alınacak bir şey yok."), 3000);
        return;
    }
    UndoState s = std::move(m_undo.back());
    m_undo.pop_back();
    const QString label = s.label;
    restoreState(s);  // s artık geri almadan önceki durumu tutar
    s.label = label;
    m_redo.push_back(std::move(s));
    updateUndoActions();
    statusBar()->showMessage(QStringLiteral("Geri alındı: %1  (Ctrl+Y ile yinele)").arg(label), 5000);
}

void MainWindow::redo() {
    if (modelActive()) return m_modeler->redo();
    if (m_redo.empty()) {
        statusBar()->showMessage(QStringLiteral("Yinelenecek bir şey yok."), 3000);
        return;
    }
    UndoState s = std::move(m_redo.back());
    m_redo.pop_back();
    const QString label = s.label;
    restoreState(s);
    s.label = label;
    m_undo.push_back(std::move(s));
    updateUndoActions();
    statusBar()->showMessage(QStringLiteral("Yinelendi: %1").arg(label), 5000);
}

void MainWindow::updateUndoActions() {
    if (modelActive()) {
        for (auto &k : {std::pair{m_aUndo, m_modeler->canUndo()}, std::pair{m_aRedo, m_modeler->canRedo()}})
            if (k.first) k.first->setEnabled(k.second);
        if (m_aUndo) m_aUndo->setToolTip(QStringLiteral("Geri al (Ctrl+Z)"));
        if (m_aRedo) m_aRedo->setToolTip(QStringLiteral("Yinele (Ctrl+Y)"));
        return;
    }
    if (m_aUndo) {
        m_aUndo->setEnabled(!m_undo.empty());
        m_aUndo->setToolTip(m_undo.empty() ? QStringLiteral("Geri al (Ctrl+Z)")
                                           : QStringLiteral("Geri al: %1 (Ctrl+Z)").arg(m_undo.back().label));
    }
    if (m_aRedo) {
        m_aRedo->setEnabled(!m_redo.empty());
        m_aRedo->setToolTip(m_redo.empty() ? QStringLiteral("Yinele (Ctrl+Y)")
                                           : QStringLiteral("Yinele: %1 (Ctrl+Y)").arg(m_redo.back().label));
    }
}

// ============================================================================================
// Seçili işlem: sil, kopyala, taşı
// ============================================================================================
void MainWindow::deleteSelectedOp() {
    if (modelActive()) return m_modeler->deleteKey();
    const int idx = m_selectedOp;
    if (idx < 0 || idx >= static_cast<int>(m_ops.size())) {
        statusBar()->showMessage(QStringLiteral("Silmek için İşlem panelinde bir işlem seçin."), 3000);
        return;
    }
    const QString name = m_ops[static_cast<size_t>(idx)].name;
    pushUndo(QStringLiteral("\"%1\" silindi").arg(name));
    m_ops.erase(m_ops.begin() + idx);
    m_selectedOp = m_ops.empty() ? -1 : std::min(idx, static_cast<int>(m_ops.size()) - 1);
    refreshTree();
    refreshOverlay();
    updateInfo();
    statusBar()->showMessage(QStringLiteral("\"%1\" silindi. Geri almak için Ctrl+Z.").arg(name), 6000);
}

void MainWindow::duplicateSelectedOp() {
    const int idx = m_selectedOp;
    if (idx < 0 || idx >= static_cast<int>(m_ops.size())) return;
    pushUndo(QStringLiteral("\"%1\" kopyalandı").arg(m_ops[static_cast<size_t>(idx)].name));
    Operation c = m_ops[static_cast<size_t>(idx)];
    c.name += QStringLiteral(" (kopya)");
    m_ops.insert(m_ops.begin() + idx + 1, c);
    m_selectedOp = idx + 1;
    refreshTree();
    refreshOverlay();
    updateInfo();
}

// Takım yolunu dönüştür (Taşı / Döndür / Aynala): ayarlar işlemde saklanır, her hesapta yeniden uygulanır.
// Pencerede koordinatlar G54 sıfırına göre gösterilir, işlemde model koordinatı tutulur.
void MainWindow::transformSelectedOp() {
    const int idx = m_selectedOp;
    if (idx < 0 || idx >= static_cast<int>(m_ops.size())) {
        statusBar()->showMessage(QStringLiteral("Önce işlem ağacından bir işlem seçin."), 4000);
        return;
    }
    Operation &op = m_ops[static_cast<size_t>(idx)];
    const Bounds mb = modelBounds();
    const QVector3D g54 = mb.valid ? m_stock.originPoint(mb) : QVector3D();
    const Bounds sb = m_stock.box(mb);
    const QVector3D sc = sb.valid ? sb.center() : QVector3D();

    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("Takım Yolunu Dönüştür · %1").arg(op.name));
    auto *lay = new QVBoxLayout(&dlg);
    auto *top = new QFormLayout;
    auto *mode = new QComboBox;
    mode->addItems({QStringLiteral("Yok (asıl yol)"), QStringLiteral("Taşı"), QStringLiteral("Döndür"), QStringLiteral("Aynala")});
    mode->setCurrentIndex(std::clamp(op.p.xfMode, 0, 3));
    top->addRow(QStringLiteral("Dönüşüm"), mode);
    lay->addLayout(top);
    auto num = [](double v, double lo, double hi, int dec, const QString &suf) {
        auto *b = new QDoubleSpinBox;
        b->setRange(lo, hi);
        b->setDecimals(dec);
        b->setSuffix(suf);
        b->setValue(v);
        return b;
    };
    const QString mm = QStringLiteral(" mm");
    auto *stack = new QStackedWidget;
    stack->addWidget(new QLabel(QStringLiteral("Takım yolu hesaplandığı gibi kullanılır.")));
    // Taşı
    auto *wMove = new QWidget;
    auto *fMove = new QFormLayout(wMove);
    auto *dx = num(op.p.xfDx, -5000, 5000, 3, mm), *dy = num(op.p.xfDy, -5000, 5000, 3, mm), *dz = num(op.p.xfDz, -1000, 1000, 3, mm);
    fMove->addRow(QStringLiteral("X adımı"), dx);
    fMove->addRow(QStringLiteral("Y adımı"), dy);
    fMove->addRow(QStringLiteral("Z adımı"), dz);
    stack->addWidget(wMove);
    // Döndür
    auto *wRot = new QWidget;
    auto *fRot = new QFormLayout(wRot);
    const bool newCenter = op.p.xfMode != 2 && op.p.xfMode != 3;
    auto *ang = num(op.p.xfAngle, -360, 360, 3, QStringLiteral("°"));
    auto *cx = num((newCenter ? sc.x() : op.p.xfCx) - g54.x(), -5000, 5000, 3, mm);
    auto *cy = num((newCenter ? sc.y() : op.p.xfCy) - g54.y(), -5000, 5000, 3, mm);
    fRot->addRow(QStringLiteral("Açı adımı (saat tersi +)"), ang);
    fRot->addRow(QStringLiteral("Merkez X (G54)"), cx);
    fRot->addRow(QStringLiteral("Merkez Y (G54)"), cy);
    stack->addWidget(wRot);
    // Aynala
    auto *wMir = new QWidget;
    auto *fMir = new QFormLayout(wMir);
    auto *axis = new QComboBox;
    axis->addItems({QStringLiteral("X eksenine göre (Y ters döner)"), QStringLiteral("Y eksenine göre (X ters döner)")});
    axis->setCurrentIndex(std::clamp(op.p.xfMirror, 0, 1));
    auto *mx = num((newCenter ? sc.x() : op.p.xfCx) - g54.x(), -5000, 5000, 3, mm);
    auto *my = num((newCenter ? sc.y() : op.p.xfCy) - g54.y(), -5000, 5000, 3, mm);
    fMir->addRow(QStringLiteral("Aynalama"), axis);
    fMir->addRow(QStringLiteral("Çizgi X (G54)"), mx);
    fMir->addRow(QStringLiteral("Çizgi Y (G54)"), my);
    fMir->addRow(new QLabel(QStringLiteral("Not: aynalanan yolda kesim yönü tersine döner.")));
    stack->addWidget(wMir);
    lay->addWidget(stack);

    auto *common = new QFormLayout;
    auto *copies = new QSpinBox;
    copies->setRange(1, 500);
    copies->setValue(std::max(1, op.p.xfCopies));
    auto *keep = new QCheckBox(QStringLiteral("Asıl yolu da işle"));
    keep->setChecked(op.p.xfKeepOrig);
    common->addRow(QStringLiteral("Kopya sayısı"), copies);
    common->addRow(QString(), keep);
    auto *centerBtns = new QHBoxLayout;
    auto *bStock = new QPushButton(QStringLiteral("Kütük merkezi"));
    auto *bZero = new QPushButton(QStringLiteral("G54 sıfırı"));
    centerBtns->addWidget(bStock);
    centerBtns->addWidget(bZero);
    centerBtns->addStretch();
    common->addRow(QStringLiteral("Merkez"), centerBtns);
    lay->addLayout(common);
    connect(bStock, &QPushButton::clicked, &dlg, [=] {
        cx->setValue(sc.x() - g54.x());
        cy->setValue(sc.y() - g54.y());
        mx->setValue(sc.x() - g54.x());
        my->setValue(sc.y() - g54.y());
    });
    connect(bZero, &QPushButton::clicked, &dlg, [=] {
        for (QDoubleSpinBox *b : {cx, cy, mx, my}) b->setValue(0);
    });
    auto sync = [=](int m) {
        stack->setCurrentIndex(m);
        copies->setEnabled(m == 1 || m == 2);
        keep->setEnabled(m != 0);
        bStock->setEnabled(m >= 2);
        bZero->setEnabled(m >= 2);
    };
    connect(mode, qOverload<int>(&QComboBox::currentIndexChanged), &dlg, sync);
    sync(mode->currentIndex());
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(bb, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    lay->addWidget(bb);
    if (qEnvironmentVariableIsSet("FURCAM_XFSHOT")) {
        mode->setCurrentIndex(2);
        copies->setValue(3);
        dlg.show();
        dlg.adjustSize();
        dlg.grab().save(qEnvironmentVariable("FURCAM_XFSHOT"));
        dlg.accept();
    } else if (dlg.exec() != QDialog::Accepted)
        return;

    pushUndo(QStringLiteral("\"%1\" dönüştürüldü").arg(op.name));
    op.p.xfMode = mode->currentIndex();
    op.p.xfDx = dx->value();
    op.p.xfDy = dy->value();
    op.p.xfDz = dz->value();
    op.p.xfAngle = ang->value();
    op.p.xfMirror = axis->currentIndex();
    const bool mir = op.p.xfMode == 3;
    op.p.xfCx = (mir ? mx->value() : cx->value()) + g54.x();
    op.p.xfCy = (mir ? my->value() : cy->value()) + g54.y();
    op.p.xfCopies = copies->value();
    op.p.xfKeepOrig = keep->isChecked();
    computeOp(op);
    refreshTree();
    refreshOverlay();
    updateInfo();
    statusBar()->showMessage(QStringLiteral("\"%1\" takım yolu dönüştürüldü.").arg(op.name), 4000);
}

Pic opPicFor(OpType t);  // MainWindowRibbon.cpp

// 4. eksen (A): seçili işlemi endeksli (3+1) ya da silindire sarma yap. Sade pencere: yalnız seçili moda ait alan görünür.
void MainWindow::axis4SelectedOp() {
    const int idx = m_selectedOp;
    if (idx < 0 || idx >= static_cast<int>(m_ops.size())) {
        statusBar()->showMessage(QStringLiteral("Önce işlem ağacından bir işlem seçin."), 4000);
        return;
    }
    Operation &op = m_ops[static_cast<size_t>(idx)];
    if (isRotaryType(op.type)) {
        onEditOperation(idx);
        return;
    }
    const Bounds mb = modelBounds();
    const QVector3D g54 = mb.valid ? m_stock.originPoint(mb) : QVector3D();
    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("4. Eksen (A) · %1").arg(op.name));
    dlg.setWindowIcon(strategyIcon(Pic::RotIndex, 32));
    auto *lay = new QVBoxLayout(&dlg);
    auto *f = new QFormLayout;
    auto *mode = new QComboBox;
    mode->addItem(strategyIcon(Pic::Contour, 24), QStringLiteral("Yok (3 eksen)"));
    mode->addItem(strategyIcon(Pic::RotIndex, 24), QStringLiteral("Endeksli 3+1 (A açısında)"));
    mode->addItem(strategyIcon(Pic::RotWrap, 24), QStringLiteral("Silindire sar"));
    if (op.p.axis4Mode == 3) mode->addItem(strategyIcon(Pic::RotFinish, 24), QStringLiteral("Döner bitirme (eski)"));
    mode->setCurrentIndex(std::clamp(op.p.axis4Mode, 0, mode->count() - 1));
    f->addRow(QStringLiteral("Mod"), mode);
    auto *angRow = new QHBoxLayout;
    auto *ang = new QDoubleSpinBox;
    ang->setRange(-360, 360);
    ang->setDecimals(3);
    ang->setSuffix(QStringLiteral("°"));
    ang->setValue(op.p.indexA);
    ang->setToolTip(QStringLiteral("Parça A ekseni etrafında bu açıya döner, işlem o yüzde üstten 3 eksen yapılır."));
    angRow->addWidget(ang, 1);
    for (int v : {0, 90, 180, 270}) {
        auto *b = new QPushButton(QStringLiteral("%1°").arg(v));
        b->setMaximumWidth(48);
        connect(b, &QPushButton::clicked, ang, [ang, v] { ang->setValue(v); });
        angRow->addWidget(b);
    }
    auto *angW = new QWidget;
    angW->setLayout(angRow);
    angRow->setContentsMargins(0, 0, 0, 0);
    f->addRow(QStringLiteral("A açısı"), angW);
    auto *dia = new QDoubleSpinBox;
    dia->setRange(0, 2000);
    dia->setDecimals(3);
    dia->setSuffix(QStringLiteral(" mm"));
    dia->setSpecialValueText(QStringLiteral("Otomatik (kütük)"));
    dia->setValue(op.p.wrapDia);
    dia->setToolTip(QStringLiteral("Sarılacak silindirin çapı. Çizimin Y'si bu çevreye sarılır, derinlik yüzeyden ölçülür."));
    f->addRow(QStringLiteral("Silindir çapı"), dia);
    auto *y0 = new QDoubleSpinBox;
    y0->setRange(-5000, 5000);
    y0->setDecimals(3);
    y0->setSuffix(QStringLiteral(" mm"));
    y0->setValue(op.p.wrapY0 - g54.y());
    y0->setToolTip(QStringLiteral("A0 konumuna gelen çizim Y'si (G54'e göre)."));
    f->addRow(QStringLiteral("A0'daki Y (G54)"), y0);
    lay->addLayout(f);
    auto *note = new QLabel;
    note->setWordWrap(true);
    lay->addWidget(note);
    QDialog *pd = &dlg;
    auto sync = [=](int m) {
        f->setRowVisible(angW, m == 1);
        f->setRowVisible(dia, m == 2);
        f->setRowVisible(y0, m == 2);
        note->setText(m == 1   ? QStringLiteral("Birden çok yüz için 4 EKSEN > Çok Yüzlü kullanın: işlemi seçilen açılara kopyalar.")
                      : m == 2 ? QStringLiteral("Düz çizimdeki kontur / cep / kanal / gravür, Y'si A dönüşüne çevrilerek silindir yüzeyine sarılır.")
                      : m == 3 ? QStringLiteral("Eski döner bitirme ayarı. Yeni işlemler için 4 EKSEN > Döner Bitirme kullanın.")
                               : QString());
        pd->adjustSize();
    };
    connect(mode, qOverload<int>(&QComboBox::currentIndexChanged), &dlg, sync);
    sync(mode->currentIndex());
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(bb, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    lay->addWidget(bb);
    if (qEnvironmentVariableIsSet("FURCAM_A4SHOT")) {
        mode->setCurrentIndex(std::clamp(qEnvironmentVariableIntValue("FURCAM_A4MODE") > 0 ? qEnvironmentVariableIntValue("FURCAM_A4MODE") : 1, 0, mode->count() - 1));
        if (mode->currentIndex() == 1) ang->setValue(90);
        sync(mode->currentIndex());
        dlg.show();
        dlg.adjustSize();
        dlg.grab().save(qEnvironmentVariable("FURCAM_A4SHOT"));
        dlg.accept();
    } else if (dlg.exec() != QDialog::Accepted)
        return;
    if (mode->currentIndex() != 0) ensureRotary();
    pushUndo(QStringLiteral("\"%1\" 4. eksen").arg(op.name));
    op.p.axis4Mode = mode->currentIndex();
    op.p.indexA = ang->value();
    op.p.wrapDia = dia->value();
    op.p.wrapY0 = y0->value() + g54.y();
    computeOp(op);
    refreshTree();
    refreshOverlay();
    updateInfo();
}

// Döner tabla kapalıysa açar (4 eksen komutları için)
void MainWindow::ensureRotary() {
    if (m_rotary && !m_rotary->isChecked()) {
        m_rotary->setChecked(true);
        statusBar()->showMessage(QStringLiteral("4. eksen döner tabla açıldı (Ayar paneli > Kütük)."), 5000);
    }
}

// Çok yüzlü endeksli (3+1): seçili işlem (ya da seçilen strateji) verilen A açılarına kopyalanır, her biri o yüzde hesaplanır
void MainWindow::axis4MultiFace() {
    const MachiningContext ctx0 = context();
    if (!ctx0.model.valid) {
        QMessageBox::information(this, QStringLiteral("Çok yüzlü"), QStringLiteral("Önce bir model açın."));
        return;
    }
    const bool haveSel = m_selectedOp >= 0 && m_selectedOp < static_cast<int>(m_ops.size()) && !isRotaryType(m_ops[size_t(m_selectedOp)].type);
    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("4 Eksen Çok Yüzlü (3+1)"));
    dlg.setWindowIcon(strategyIcon(Pic::RotIndex, 32));
    auto *lay = new QVBoxLayout(&dlg);
    auto *txt = new QLabel(QStringLiteral("Parça A ekseninde her açıya döner, işlem o yüzde üstten 3 eksen yapılır. Her açı ayrı işlem olur, sonra tek tek düzenlenebilir."));
    txt->setWordWrap(true);
    lay->addWidget(txt);
    auto *f = new QFormLayout;
    auto *src = new QComboBox;
    if (haveSel) src->addItem(strategyIcon(opPicFor(m_ops[size_t(m_selectedOp)].type), 24), QStringLiteral("Seçili işlem: %1").arg(m_ops[size_t(m_selectedOp)].name), -1);
    const QStringList names = opTypeNames();
    for (OpType t : {OpType::Facing, OpType::Pocket2D, OpType::Contour2D, OpType::Drilling, OpType::AdaptiveRough, OpType::ZLevelRough,
                     OpType::ZConstFinish, OpType::ParallelFinish, OpType::Scallop, OpType::Engrave})
        src->addItem(strategyIcon(opPicFor(t), 24), names.value(int(t)), int(t));
    f->addRow(QStringLiteral("İşlem"), src);
    auto *preset = new QComboBox;
    preset->addItems({QStringLiteral("4 yüz: 0 / 90 / 180 / 270"), QStringLiteral("2 yüz: 0 / 180"), QStringLiteral("3 yüz: 0 / 120 / 240"),
                      QStringLiteral("6 yüz: 60° aralık"), QStringLiteral("8 yüz: 45° aralık"), QStringLiteral("Elle")});
    f->addRow(QStringLiteral("Yüzler"), preset);
    auto *list = new QLineEdit(QStringLiteral("0 90 180 270"));
    list->setToolTip(QStringLiteral("A açıları (derece), boşluk ya da noktalı virgülle"));
    f->addRow(QStringLiteral("A açıları"), list);
    auto *lim = new QComboBox;
    lim->addItems({QStringLiteral("Tüm yüz"), QStringLiteral("Yüzdeki delikler"), QStringLiteral("Yüzdeki cepler"), QStringLiteral("Yüzdeki düz yüzeyler"),
                   QStringLiteral("Yüzdeki tüm unsurlar")});
    lim->setToolTip(QStringLiteral("Her açıda parça döndürülüp üstten görünen unsurlar bulunur; işlem yalnız seçilen türdeki unsurlarla sınırlanır.\n"
                                   "O yüzde bu tür unsur yoksa o açı atlanır."));
    if (const QString e = qEnvironmentVariable("FURCAM_MFLIM"); !e.isEmpty()) lim->setCurrentIndex(e.toInt());
    f->addRow(QStringLiteral("Sınır (unsur bul)"), lim);
    connect(preset, qOverload<int>(&QComboBox::currentIndexChanged), &dlg, [list](int i) {
        static const char *v[] = {"0 90 180 270", "0 180", "0 120 240", "0 60 120 180 240 300", "0 45 90 135 180 225 270 315", nullptr};
        if (v[i]) list->setText(QString::fromLatin1(v[i]));
    });
    lay->addLayout(f);
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(bb, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    lay->addWidget(bb);
    const QString shot = qEnvironmentVariable("FURCAM_MFSHOT");
    if (!shot.isEmpty()) {
        dlg.show();
        dlg.adjustSize();
        dlg.grab().save(shot);
        dlg.accept();
    } else if (dlg.exec() != QDialog::Accepted)
        return;
    std::vector<double> angles;
    for (const QString &t : list->text().split(QRegularExpression(QStringLiteral("[\\s;,]+")), Qt::SkipEmptyParts)) {
        bool ok = false;
        const double a = t.toDouble(&ok);
        if (ok) angles.push_back(a);
    }
    if (angles.empty()) return;
    ensureRotary();
    Operation base;
    if (src->currentData().toInt() < 0) {
        base = m_ops[size_t(m_selectedOp)];
    } else {
        // Seçilen stratejiyi önce normal penceresiyle ayarla (A0'da), sonra açılara kopyala
        const size_t n0 = m_ops.size();
        onAddOperation(static_cast<OpType>(src->currentData().toInt()));
        if (m_ops.size() == n0) return;
        base = m_ops[size_t(m_selectedOp)];
        m_ops.erase(m_ops.begin() + m_selectedOp);
    }
    pushUndo(QStringLiteral("Çok yüzlü: %1").arg(base.name));
    const QString baseName = base.name.isEmpty() ? base.typeName() : base.name;
    size_t at = haveSel && src->currentData().toInt() < 0 ? size_t(m_selectedOp) : m_ops.size();
    if (haveSel && src->currentData().toInt() < 0) m_ops.erase(m_ops.begin() + m_selectedOp);
    const int limMode = lim->currentIndex();
    const MachiningContext ctxA = context();
    QStringList faceInfo;
    const size_t atStart = at;
    for (double a : angles) {
        Operation o = base;
        o.p.axis4Mode = 1;
        o.p.indexA = a;
        o.p.featAtA = false;
        o.name = QStringLiteral("%1 A%2").arg(baseName).arg(a, 0, 'g', 6);
        if (limMode > 0 && !m_mesh.empty()) {
            const std::vector<Feature> ff = indexedFaceFeatures(m_mesh, a, ctxA.aY, ctxA.aZ);
            std::vector<int> pick;
            for (size_t k = 0; k < ff.size(); ++k) {
                const Feature::Type t = ff[k].type;
                const bool ok = limMode == 4 || (limMode == 1 && t == Feature::Hole) ||
                                (limMode == 2 && (t == Feature::Pocket || t == Feature::Cavity || t == Feature::OpenPocket)) || (limMode == 3 && t == Feature::Flat);
                if (ok) pick.push_back(int(k));
            }
            faceInfo << QStringLiteral("A%1: %2").arg(a, 0, 'g', 6).arg(pick.size());
            if (pick.empty()) continue;  // bu yüzde o tür unsur yok
            o.p.features = pick;
            o.p.featAtA = true;
            o.name += QStringLiteral(" (%1 unsur)").arg(pick.size());
        } else {
            o.p.features.clear();
        }
        computeOp(o);
        m_ops.insert(m_ops.begin() + std::ptrdiff_t(at), std::move(o));
        ++at;
    }
    if (at == atStart) {
        // Hiçbir yüzde istenen unsur yok: asıl işlem geri konur
        if (haveSel && src->currentData().toInt() < 0) m_ops.insert(m_ops.begin() + std::ptrdiff_t(at), base);
        QMessageBox::information(this, QStringLiteral("Çok yüzlü"), QStringLiteral("Seçilen yüzlerde bu tür unsur bulunamadı (%1).").arg(faceInfo.join(QStringLiteral(", "))));
        refreshTree();
        return;
    }
    m_selectedOp = int(at) - 1;
    refreshTree();
    refreshOverlay();
    updateInfo();
    statusBar()->showMessage(faceInfo.isEmpty() ? QStringLiteral("%1 yüz için işlem oluşturuldu.").arg(angles.size())
                                                : QStringLiteral("Yüzlerde bulunan unsur: %1").arg(faceInfo.join(QStringLiteral(", "))),
                             8000);
}

// Silindire sarma: 2D strateji normal penceresiyle eklenir, sonra çizim silindire sarılır
void MainWindow::axis4Wrap(OpType type) {
    ensureRotary();
    const size_t n0 = m_ops.size();
    onAddOperation(type);
    if (m_ops.size() == n0 || m_selectedOp < 0) return;
    Operation &op = m_ops[size_t(m_selectedOp)];
    op.p.axis4Mode = 2;
    op.name = (op.name.isEmpty() ? op.typeName() : op.name) + QStringLiteral(" (sarma)");
    computeOp(op);
    refreshTree();
    refreshOverlay();
    updateInfo();
}

void MainWindow::moveSelectedOp(int dir) {
    const int idx = m_selectedOp, to = idx + dir;
    if (idx < 0 || idx >= static_cast<int>(m_ops.size()) || to < 0 || to >= static_cast<int>(m_ops.size())) return;
    pushUndo(QStringLiteral("\"%1\" %2 taşındı").arg(m_ops[static_cast<size_t>(idx)].name, dir < 0 ? QStringLiteral("yukarı") : QStringLiteral("aşağı")));
    std::swap(m_ops[static_cast<size_t>(idx)], m_ops[static_cast<size_t>(to)]);
    m_selectedOp = to;
    refreshTree();
    refreshOverlay();
    updateInfo();
}

void MainWindow::sortOpsByTool() {
    std::vector<int> tn;
    for (const Operation &o : m_ops) tn.push_back(o.p.toolNumber);
    const std::vector<size_t> ord = orderByTool(tn);
    bool same = true;
    for (size_t k = 0; k < ord.size(); ++k) same &= ord[k] == k;
    int changesBefore = 0, changesAfter = 0;
    for (size_t k = 1; k < tn.size(); ++k) {
        changesBefore += tn[k] != tn[k - 1];
        changesAfter += tn[ord[k]] != tn[ord[k - 1]];
    }
    if (same) {
        statusBar()->showMessage(QStringLiteral("İşlemler zaten takıma göre sıralı (%1 takım değişimi).").arg(changesBefore));
        return;
    }
    pushUndo(QStringLiteral("İşlemler takıma göre sıralandı"));
    const Operation *selected = m_selectedOp >= 0 && m_selectedOp < int(m_ops.size()) ? &m_ops[size_t(m_selectedOp)] : nullptr;
    std::vector<Operation> sorted;
    int newSel = -1;
    for (size_t k : ord) {
        if (&m_ops[k] == selected) newSel = int(sorted.size());
        sorted.push_back(m_ops[k]);
    }
    m_ops = std::move(sorted);
    m_selectedOp = newSel;
    refreshTree();
    refreshOverlay();
    updateInfo();
    statusBar()->showMessage(QStringLiteral("İşlemler takıma göre sıralandı: takım değişimi %1 → %2. Sırayı kontrol edin (Ctrl+Z geri alır).")
                                 .arg(changesBefore)
                                 .arg(changesAfter));
}

// ============================================================================================
// Kısayollar
// ============================================================================================
void MainWindow::addKeyInfo(const QString &group, const QString &key, const QString &name, const QString &desc) {
    for (KeyInfo &k : m_keys)
        if (k.key == key && k.name == name) return;
    m_keys.push_back({group, key, name, desc});
}

QAction *MainWindow::bindKey(QAction *a, const QString &key, const QString &group) {
    const QKeySequence ks(key);
    a->setShortcut(ks);
    a->setShortcutContext(Qt::WindowShortcut);
    QString shown = ks.toString(QKeySequence::NativeText);
    shown.replace(QStringLiteral("Up"), QStringLiteral("Yukarı")).replace(QStringLiteral("Down"), QStringLiteral("Aşağı"));
    QString tip = a->toolTip();
    if (!tip.contains(QStringLiteral("(%1)").arg(shown))) {
        tip += QStringLiteral(" (%1)").arg(shown);
        a->setToolTip(tip);
        a->setStatusTip(tip);
    }
    addAction(a);  // şerit sekmesi gizliyken de çalışsın
    QString desc = tip;
    desc.remove(QStringLiteral(" (%1)").arg(shown));
    addKeyInfo(group, shown, QString(a->text()).remove('&'), desc);
    return a;
}

void MainWindow::buildEditActions() {
    const QString gEdit = QStringLiteral("Düzen");
    m_aUndo = new QAction(art::line(QStringLiteral("undo-2")), QStringLiteral("Geri Al"), this);
    m_aUndo->setToolTip(QStringLiteral("Son değişikliği geri al: işlem ekleme, düzenleme, silme, taşıma, takım değişikliği"));
    connect(m_aUndo, &QAction::triggered, this, &MainWindow::undo);
    bindKey(m_aUndo, QStringLiteral("Ctrl+Z"), gEdit);
    m_aRedo = new QAction(art::line(QStringLiteral("redo-2")), QStringLiteral("Yinele"), this);
    m_aRedo->setToolTip(QStringLiteral("Geri alınanı yeniden yap"));
    m_aRedo->setShortcuts({QKeySequence(QStringLiteral("Ctrl+Y")), QKeySequence(QStringLiteral("Ctrl+Shift+Z"))});
    connect(m_aRedo, &QAction::triggered, this, &MainWindow::redo);
    addAction(m_aRedo);
    m_aRedo->setToolTip(m_aRedo->toolTip() + QStringLiteral(" (Ctrl+Y)"));
    addKeyInfo(gEdit, QStringLiteral("Ctrl+Y"), QStringLiteral("Yinele"), QStringLiteral("Geri alınanı yeniden yap (Ctrl+Shift+Z de olur)"));

    auto mk = [this](const QString &text, const QString &tip, const QString &key, const QString &group, auto fn) {
        QAction *a = new QAction(text, this);
        a->setToolTip(tip);
        connect(a, &QAction::triggered, this, fn);
        return bindKey(a, key, group);
    };
    mk(QStringLiteral("İşlemi Sil"), QStringLiteral("Seçili işlemi sil (Ctrl+Z ile geri gelir)"), QStringLiteral("Del"), gEdit,
       [this] { deleteSelectedOp(); });
    mk(QStringLiteral("İşlemi Düzenle"), QStringLiteral("Seçili işlemin penceresini aç"), QStringLiteral("Ctrl+E"), gEdit, [this] {
        if (m_selectedOp >= 0) onEditOperation(m_selectedOp);
    });
    mk(QStringLiteral("İşlemi Kopyala"), QStringLiteral("Seçili işlemin kopyasını hemen altına ekle"), QStringLiteral("Ctrl+D"), gEdit,
       [this] { duplicateSelectedOp(); });
    mk(QStringLiteral("Yukarı Taşı"), QStringLiteral("Seçili işlemi bir üste taşı"), QStringLiteral("Ctrl+Up"), gEdit, [this] { moveSelectedOp(-1); });
    mk(QStringLiteral("Aşağı Taşı"), QStringLiteral("Seçili işlemi bir alta taşı"), QStringLiteral("Ctrl+Down"), gEdit, [this] { moveSelectedOp(+1); });
    mk(QStringLiteral("Takıma Göre Sırala"), QStringLiteral("Aynı takımlı işlemleri art arda getir (takım değişimi azalır)"), QStringLiteral("Ctrl+Shift+T"), gEdit,
       [this] { sortOpsByTool(); });
    mk(QStringLiteral("İşlemi Hesapla"), QStringLiteral("Seçili işlemin takım yolunu yeniden hesapla"), QStringLiteral("F5"), gEdit, [this] {
        if (m_selectedOp < 0 || m_selectedOp >= static_cast<int>(m_ops.size())) return;
        computeIndex(static_cast<size_t>(m_selectedOp));
        refreshTree();
        refreshOverlay();
        updateInfo();
    });
    mk(QStringLiteral("İptal / Seçimi Temizle"), QStringLiteral("Nokta seçimini iptal et, yoksa unsur seçimini kaldır"), QStringLiteral("Esc"), gEdit, [this] {
        if (m_pickMode) {
            m_pickMode = 0;
            statusBar()->showMessage(QStringLiteral("Nokta seçimi iptal edildi."), 3000);
            return;
        }
        std::fill(m_featSel.begin(), m_featSel.end(), 0);
        updateFeatureSelectionInTree();
        refreshOverlay();
    });

    // Şerit sekmeleri
    for (int i = 0; i < m_ribbon->pageCount(); ++i) {
        static const char *names[] = {"Dosya", "Parça", "Unsurlar", "İşleme", "Simülasyon", "NC Kod"};
        const QString n = QString::fromUtf8(names[std::min(i, 5)]);
        mk(n + QStringLiteral(" adımı"), QStringLiteral("%1 komutlarına ve soldaki paneline geç").arg(n), QStringLiteral("Alt+%1").arg(i + 1), QStringLiteral("Adımlar"),
           [this, i] { showRibbonPage(i); });
    }

    // Hızlı erişim çubuğunda geri al / yinele
    QToolBar *qa = m_ribbon->quickAccess();
    QAction *first = qa->actions().value(0);
    qa->insertAction(first, m_aUndo);
    qa->insertAction(first, m_aRedo);
    updateUndoActions();

    // Fare ve diğer tuşlar (QAction olmayanlar)
    const QString gMouse = QStringLiteral("Fare (3D ekran)");
    addKeyInfo(gMouse, QStringLiteral("Sol tuş sürükle"), QStringLiteral("Döndür"), QStringLiteral("Modeli döndür"));
    addKeyInfo(gMouse, QStringLiteral("Orta / sağ tuş sürükle"), QStringLiteral("Kaydır"), QStringLiteral("Görüntüyü ekran düzleminde kaydır"));
    addKeyInfo(gMouse, QStringLiteral("Tekerlek"), QStringLiteral("Yakınlaştır"), QStringLiteral("Yakınlaştır / uzaklaştır"));
    addKeyInfo(gMouse, QStringLiteral("Sol tık"), QStringLiteral("Seç"), QStringLiteral("Unsur veya nokta seç"));
    addKeyInfo(gMouse, QStringLiteral("Ctrl / Shift + sol tık"), QStringLiteral("Seçime ekle"), QStringLiteral("Birden çok unsur seç"));
    const QString gSim = QStringLiteral("Simülasyon");
    addKeyInfo(gSim, QStringLiteral("Space"), QStringLiteral("Başlat / Durdur"), QStringLiteral("Simülasyon oynatmasını başlat veya duraklat"));
    const QString gTool = QStringLiteral("Takım Deposu");
    addKeyInfo(gTool, QStringLiteral("Çift tık / Enter"), QStringLiteral("Takımı aç"), QStringLiteral("Takım penceresi Genel sekmesinde, Takım No seçili açılır"));
    const QString gDlg = QStringLiteral("Pencereler");
    addKeyInfo(gDlg, QStringLiteral("Enter"), QStringLiteral("Tamam"), QStringLiteral("Açık pencerede ayarları onayla"));
    addKeyInfo(gDlg, QStringLiteral("Esc"), QStringLiteral("İptal"), QStringLiteral("Açık pencereyi değişiklik yapmadan kapat"));
    addKeyInfo(gDlg, QStringLiteral("Ctrl+Tab"), QStringLiteral("Sonraki sekme"), QStringLiteral("Pencerede bir sonraki sekmeye geç"));
}

void MainWindow::buildShortcutPanel() {
    auto *w = new QWidget;
    auto *v = new QVBoxLayout(w);
    v->setContentsMargins(4, 4, 4, 4);
    auto *hint = new QLabel(QStringLiteral("Programdaki tüm kısayol tuşları. Aramak için yazın. Shift+F1 bu sekmeyi açar."));
    hint->setWordWrap(true);
    v->addWidget(hint);
    auto *filter = new QLineEdit;
    filter->setPlaceholderText(QStringLiteral("Ara: tuş, komut veya açıklama"));
    filter->setClearButtonEnabled(true);
    v->addWidget(filter);
    m_keysTree = new QTreeWidget;
    m_keysTree->setObjectName(QStringLiteral("keysTree"));
    m_keysTree->setColumnCount(3);
    m_keysTree->setHeaderLabels({QStringLiteral("Tuş"), QStringLiteral("Komut"), QStringLiteral("Açıklama")});
    m_keysTree->setRootIsDecorated(true);
    m_keysTree->setAlternatingRowColors(true);
    m_keysTree->setWordWrap(true);
    m_keysTree->header()->setStretchLastSection(true);
    m_keysTree->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_keysTree->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_keysTree->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_keysTree->setTextElideMode(Qt::ElideNone);
    v->addWidget(m_keysTree, 1);
    connect(filter, &QLineEdit::textChanged, this, &MainWindow::fillShortcutPanel);

    m_keysDock = new QDockWidget(QStringLiteral("Kısayollar"), this);
    m_keysDock->setObjectName(QStringLiteral("keysDock"));
    m_keysDock->setWidget(w);
    m_keysDock->setFeatures(QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetFloatable);
    addDockWidget(Qt::LeftDockWidgetArea, m_keysDock);
    tabifyDockWidget(m_ncDock, m_keysDock);
    // Açıklamalar okunsun: Kısayollar sekmesi öndeyken sol panel genişler, başka sekmeye geçince eski genişliğe döner
    connect(m_keysDock, &QDockWidget::visibilityChanged, this, [this](bool vis) {
        static int prev = 330;
        if (!isVisible() || !m_setupDock || !m_keysDock) return;  // kapanırken çağrılabilir
        if (vis) {
            prev = std::max(300, m_setupDock->width());
            resizeDocks({m_keysDock}, {std::max(prev, 680)}, Qt::Horizontal);
        } else {
            resizeDocks({m_setupDock}, {prev}, Qt::Horizontal);
        }
    });

    QAction *aKeys = new QAction(cmdIcon(Cmd::Help), QStringLiteral("Kısayollar"), this);
    aKeys->setToolTip(QStringLiteral("Tüm kısayol tuşlarını açıklamalarıyla soldaki Kısayollar sekmesinde göster"));
    connect(aKeys, &QAction::triggered, this, [this] {
        m_keysDock->show();
        m_keysDock->raise();
    });
    bindKey(aKeys, QStringLiteral("Shift+F1"), QStringLiteral("Yardım"));

    fillShortcutPanel(QString());
    m_setupDock->raise();
}

void MainWindow::fillShortcutPanel(const QString &filter) {
    if (!m_keysTree) return;
    m_keysTree->clear();
    // Grupları ilk görüldükleri sırayla, ama "Dosya" önce gelecek şekilde sırala
    const QStringList order = {QStringLiteral("Dosya"), QStringLiteral("Düzen"), QStringLiteral("İşleme"), QStringLiteral("Unsurlar"),
                               QStringLiteral("Ayar"), QStringLiteral("NC Kod"), QStringLiteral("Simülasyon"), QStringLiteral("Görünüm"),
                               QStringLiteral("Adımlar"), QStringLiteral("Fare (3D ekran)"), QStringLiteral("Takım Deposu"),
                               QStringLiteral("Pencereler"), QStringLiteral("Yardım")};
    QStringList groups = order;
    for (const KeyInfo &k : m_keys)
        if (!groups.contains(k.group)) groups << k.group;
    QFont bold = m_keysTree->font();
    bold.setBold(true);
    for (const QString &g : groups) {
        QTreeWidgetItem *gi = nullptr;
        for (const KeyInfo &k : m_keys) {
            if (k.group != g) continue;
            if (!filter.isEmpty() && !k.key.contains(filter, Qt::CaseInsensitive) && !k.name.contains(filter, Qt::CaseInsensitive) &&
                !k.desc.contains(filter, Qt::CaseInsensitive) && !g.contains(filter, Qt::CaseInsensitive))
                continue;
            if (!gi) {
                gi = new QTreeWidgetItem(m_keysTree, {g});
                gi->setFont(0, bold);
                gi->setFirstColumnSpanned(true);
            }
            auto *it = new QTreeWidgetItem(gi, {k.key, k.name, k.desc});
            it->setFont(0, bold);
            it->setToolTip(2, k.desc);
        }
        if (gi) gi->setExpanded(true);
    }
}

// Ekran görüntüsü / tanıtım: yüklü modele 4 eksen döner kaba + döner bitirme ekler (style: 0 helis, 1 zikzak).
// FURCAM_ROTDLGSHOT=klasör ise iki işlemin penceresi de kaydedilir.
void MainWindow::rotaryDemo(int style) {
    if (!m_rotary) return;
    m_quiet = true;
    if (m_tools.tools.empty()) m_tools = m_depot;  // tanıtım: takımlar depodaki sırayla
    m_rotary->setChecked(true);
    const MachiningContext ctx = context();
    const QString dir = qEnvironmentVariable("FURCAM_ROTDLGSHOT");
    auto pickTool = [&](ToolType tt, double maxD) {
        int best = -1;
        double bd = 0;
        for (const Tool &t : m_tools.tools)
            if (t.type == tt && t.diameter <= maxD && t.diameter > bd) {
                bd = t.diameter;
                best = t.number;
            }
        return best > 0 ? best : (m_tools.tools.empty() ? 1 : m_tools.tools.front().number);
    };
    for (OpType ty : {OpType::RotaryRough, OpType::RotaryFinish}) {
        Operation r;
        r.type = ty;
        r.p = defaultParams(ty, ctx);
        r.p.toolNumber = ty == OpType::RotaryRough ? pickTool(ToolType::FlatEndMill, 12) : pickTool(ToolType::BallEndMill, 8);
        r.p.rotStyle = std::clamp(style, 0, 1);
        const Tool *t = nullptr;
        for (const Tool &tt : m_tools.tools)
            if (tt.number == r.p.toolNumber) t = &tt;
        if (t) {
            const CuttingData cd = suggestCutting(*t, m_material, m_maxRpm);
            r.p.rpm = cd.rpm;
            r.p.feed = cd.feed;
            r.p.plungeFeed = cd.plungeFeed;
        }
        r.name = ty == OpType::RotaryRough ? QStringLiteral("Döner kaba") : QStringLiteral("Döner bitirme");
        // Tanıtım ayarları: FURCAM_ROTSTOCK=çap, FURCAM_ROTX="x0,x1" (model), FURCAM_ROTA="a0,a1"
        r.p.rotStockDia = qEnvironmentVariable("FURCAM_ROTSTOCK").toDouble();
        if (const QStringList xs = qEnvironmentVariable("FURCAM_ROTX").split(QLatin1Char(',')); xs.size() == 2) {
            r.p.rotX0 = xs[0].toDouble();
            r.p.rotX1 = xs[1].toDouble();
        }
        if (const QStringList as = qEnvironmentVariable("FURCAM_ROTA").split(QLatin1Char(',')); as.size() == 2) {
            r.p.rotA0 = as[0].toDouble();
            r.p.rotA1 = as[1].toDouble();
        }
        if (ty == OpType::RotaryFinish && r.p.rotX1 > r.p.rotX0) r.p.rotStyle = 1;  // tanıtımda bölge bitirme zikzak
        if (!dir.isEmpty()) {
            std::unique_ptr<OpDialogBase> d(createOpDialog(r, ctx, m_material, m_maxRpm, this));
            d->show();
            d->adjustSize();
            QCoreApplication::processEvents();
            d->grab().save(QStringLiteral("%1/%2.png").arg(dir, ty == OpType::RotaryRough ? QStringLiteral("doner-kaba-pencere") : QStringLiteral("doner-bitirme-pencere")));
        }
        computeOp(r);
        m_ops.push_back(r);
    }
    m_selectedOp = static_cast<int>(m_ops.size()) - 1;
    if (qEnvironmentVariableIsSet("FURCAM_A4SHOT")) axis4SelectedOp();
    if (qEnvironmentVariableIsSet("FURCAM_MFSHOT")) axis4MultiFace();
    if (qEnvironmentVariableIsSet("FURCAM_SAVEPRJ")) saveProjectTo(qEnvironmentVariable("FURCAM_SAVEPRJ"));
    if (qEnvironmentVariableIsSet("FURCAM_NCOUT")) {
        QString code;
        QStringList warn;
        if (generateGcode(code, warn, QStringLiteral("DONER"))) {
            QFile fo(qEnvironmentVariable("FURCAM_NCOUT"));
            if (fo.open(QIODevice::WriteOnly)) fo.write(code.toUtf8());
        }
    }
    refreshTree();
    refreshOverlay();
    updateInfo();
    m_quiet = false;
}

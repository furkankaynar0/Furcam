// Geri al / yinele, Del ile silme, işlem kısayolları ve soldaki "Kısayollar" sekmesi
#include "MainWindow.h"
#include "Ribbon.h"
#include "RibbonIcons.h"
#include "WireDialog.h"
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

// Geri al / yinele simgeleri: kıvrık ok
QIcon arrowIcon(bool redo) {
    QPixmap pm(32, 32);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    if (redo) {
        p.translate(32, 0);
        p.scale(-1, 1);
    }
    QPen pen(QColor(40, 110, 200), 3.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    p.setPen(pen);
    QPainterPath path;
    path.moveTo(9, 12);
    path.lineTo(19, 12);
    path.cubicTo(30, 12, 30, 27, 19, 27);
    path.lineTo(12, 27);
    p.drawPath(path);
    p.setBrush(QColor(40, 110, 200));
    p.setPen(Qt::NoPen);
    p.drawPolygon(QPolygonF({QPointF(3, 12), QPointF(11, 5), QPointF(11, 19)}));
    p.end();
    return QIcon(pm);
}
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
    return s;
}

void MainWindow::commitUndo(UndoState s) {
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
    const bool toolsChanged = !(s.tools.tools.size() == m_tools.tools.size() &&
                                std::equal(s.tools.tools.begin(), s.tools.tools.end(), m_tools.tools.begin(),
                                           [](const Tool &a, const Tool &b) { return a.number == b.number && a.name == b.name && a.diameter == b.diameter; }));
    std::swap(m_ops, s.ops);
    std::swap(m_tools, s.tools);
    std::swap(m_activeTool, s.activeTool);
    std::swap(m_selectedOp, s.selectedOp);
    if (m_selectedOp >= static_cast<int>(m_ops.size())) m_selectedOp = -1;
    if (toolsChanged) m_tools.save(toolLibraryPath());  // takım deposu dosyası da geri döner
    refreshTree();
    refreshOverlay();
    updateInfo();
}

void MainWindow::undo() {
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

// 4. eksen (A): endeksli 3+1 ya da silindire sarma. Ayar işlemde saklanır, her hesapta uygulanır.
void MainWindow::axis4SelectedOp() {
    const int idx = m_selectedOp;
    if (idx < 0 || idx >= static_cast<int>(m_ops.size())) {
        statusBar()->showMessage(QStringLiteral("Önce işlem ağacından bir işlem seçin."), 4000);
        return;
    }
    Operation &op = m_ops[static_cast<size_t>(idx)];
    const Bounds mb = modelBounds();
    const QVector3D g54 = mb.valid ? m_stock.originPoint(mb) : QVector3D();
    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("4. Eksen (A) · %1").arg(op.name));
    auto *lay = new QVBoxLayout(&dlg);
    if (!m_stock.rotary) {
        auto *note = new QLabel(QStringLiteral("Ayar panelinde (Kütük) <b>4. eksen döner tabla</b> açık değil; açılmadan işlem 3 eksen hesaplanır."));
        note->setWordWrap(true);
        lay->addWidget(note);
    }
    auto *f = new QFormLayout;
    auto *mode = new QComboBox;
    mode->addItems({QStringLiteral("Yok (3 eksen)"), QStringLiteral("Endeksli (3+1, A açısında)"), QStringLiteral("Silindire sarma (A ile)"), QStringLiteral("Döner bitirme (sürekli A)")});
    mode->setCurrentIndex(std::clamp(op.p.axis4Mode, 0, 3));
    f->addRow(QStringLiteral("Mod"), mode);
    auto *ang = new QDoubleSpinBox;
    ang->setRange(-360, 360);
    ang->setDecimals(3);
    ang->setSuffix(QStringLiteral("°"));
    ang->setValue(op.p.indexA);
    ang->setToolTip(QStringLiteral("Parça A ekseni etrafında bu açıya döndürülür, işlem o yüzde üstten 3 eksen yapılır."));
    f->addRow(QStringLiteral("A açısı"), ang);
    auto *dia = new QDoubleSpinBox;
    dia->setRange(0, 2000);
    dia->setDecimals(3);
    dia->setSuffix(QStringLiteral(" mm"));
    dia->setSpecialValueText(QStringLiteral("Otomatik (kütük)"));
    dia->setValue(op.p.wrapDia);
    dia->setToolTip(QStringLiteral("Sarılacak silindirin çapı. Çizimin Y'si bu çevreye sarılır, derinlik yüzeyden ölçülür."));
    f->addRow(QStringLiteral("Sarma çapı"), dia);
    auto *y0 = new QDoubleSpinBox;
    y0->setRange(-5000, 5000);
    y0->setDecimals(3);
    y0->setSuffix(QStringLiteral(" mm"));
    y0->setValue(op.p.wrapY0 - g54.y());
    y0->setToolTip(QStringLiteral("A0 konumuna gelen çizim Y'si (G54'e göre)."));
    f->addRow(QStringLiteral("A0'daki Y (G54)"), y0);
    auto *style = new QComboBox;
    style->addItems({QStringLiteral("Helis (kesintisiz)"), QStringLiteral("X boyunca zikzak")});
    style->setCurrentIndex(std::clamp(op.p.rotStyle, 0, 1));
    style->setToolTip(QStringLiteral("Helis: A dönerken X her turda yan paso kadar ilerler. Zikzak: her A adımında X boyunca bir paso."));
    f->addRow(QStringLiteral("Döner yol"), style);
    auto *stepA = new QDoubleSpinBox;
    stepA->setRange(0.2, 30);
    stepA->setDecimals(2);
    stepA->setSuffix(QStringLiteral("°"));
    stepA->setValue(op.p.rotStepA);
    stepA->setToolTip(QStringLiteral("Yüzey bu açı aralığında örneklenir. Küçük değer daha hassas, hesap daha uzun."));
    f->addRow(QStringLiteral("Açı örnekleme"), stepA);
    auto *rx0 = new QDoubleSpinBox, *rx1 = new QDoubleSpinBox;
    for (auto *w : {rx0, rx1}) {
        w->setRange(-5000, 5000);
        w->setDecimals(3);
        w->setSuffix(QStringLiteral(" mm"));
    }
    const bool hasRange = std::abs(op.p.rotX1 - op.p.rotX0) > 1e-6;
    rx0->setValue(hasRange ? op.p.rotX0 - g54.x() : 0);
    rx1->setValue(hasRange ? op.p.rotX1 - g54.x() : 0);
    rx0->setToolTip(QStringLiteral("İkisi eşitse modelin tüm X boyu işlenir."));
    f->addRow(QStringLiteral("X başlangıç (G54)"), rx0);
    f->addRow(QStringLiteral("X bitiş (G54)"), rx1);
    lay->addLayout(f);
    auto sync = [=](int m) {
        ang->setEnabled(m == 1);
        dia->setEnabled(m == 2);
        y0->setEnabled(m == 2);
        for (QWidget *w : std::initializer_list<QWidget *>{style, stepA, rx0, rx1}) w->setEnabled(m == 3);
    };
    connect(mode, qOverload<int>(&QComboBox::currentIndexChanged), &dlg, sync);
    sync(mode->currentIndex());
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(bb, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    lay->addWidget(bb);
    if (qEnvironmentVariableIsSet("FURCAM_A4SHOT")) {
        mode->setCurrentIndex(qEnvironmentVariableIntValue("FURCAM_A4MODE") > 0 ? qEnvironmentVariableIntValue("FURCAM_A4MODE") : 1);
        if (mode->currentIndex() == 1) ang->setValue(90);
        sync(mode->currentIndex());
        dlg.show();
        dlg.adjustSize();
        dlg.grab().save(qEnvironmentVariable("FURCAM_A4SHOT"));
        dlg.accept();
    } else if (dlg.exec() != QDialog::Accepted)
        return;
    pushUndo(QStringLiteral("\"%1\" 4. eksen").arg(op.name));
    op.p.axis4Mode = mode->currentIndex();
    op.p.indexA = ang->value();
    op.p.wrapDia = dia->value();
    op.p.wrapY0 = y0->value() + g54.y();
    op.p.rotStyle = style->currentIndex();
    op.p.rotStepA = stepA->value();
    const bool rng = std::abs(rx1->value() - rx0->value()) > 1e-6;
    op.p.rotX0 = rng ? rx0->value() + g54.x() : 0;
    op.p.rotX1 = rng ? rx1->value() + g54.x() : 0;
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
    m_aUndo = new QAction(arrowIcon(false), QStringLiteral("Geri Al"), this);
    m_aUndo->setToolTip(QStringLiteral("Son değişikliği geri al: işlem ekleme, düzenleme, silme, taşıma, takım değişikliği"));
    connect(m_aUndo, &QAction::triggered, this, &MainWindow::undo);
    bindKey(m_aUndo, QStringLiteral("Ctrl+Z"), gEdit);
    m_aRedo = new QAction(arrowIcon(true), QStringLiteral("Yinele"), this);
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
        computeOp(m_ops[static_cast<size_t>(m_selectedOp)]);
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
    const QStringList pages = {QStringLiteral("DOSYA"), QStringLiteral("AYAR"), QStringLiteral("UNSURLAR"), QStringLiteral("İŞLEME"), QStringLiteral("NC KOD")};
    for (int i = 0; i < pages.size(); ++i)
        mk(pages[i] + QStringLiteral(" sekmesi"), QStringLiteral("%1 sekmesine ve soldaki paneline geç").arg(pages[i]),
           QStringLiteral("Alt+%1").arg(i + 1), QStringLiteral("Sekmeler"), [this, i] { showRibbonPage(i); });

    // Hızlı erişim çubuğunda geri al / yinele
    QToolBar *qa = m_ribbon->quickAccess();
    QAction *first = qa->actions().size() > 1 ? qa->actions().at(1) : nullptr;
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
    auto *hint = new QLabel(QStringLiteral("Programdaki tüm kısayol tuşları. Aramak için yazın. F1 bu sekmeyi açar."));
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
    m_keysDock->setStyleSheet(QStringLiteral("QDockWidget { font-size: 15px; } QDockWidget::title { padding: 4px 6px; background: palette(window); }"));
    addDockWidget(Qt::LeftDockWidgetArea, m_keysDock);
    tabifyDockWidget(m_ncDock, m_keysDock);
    // Açıklamalar okunsun: Kısayollar sekmesi öndeyken sol panel genişler, başka sekmeye geçince eski genişliğe döner
    connect(m_keysDock, &QDockWidget::visibilityChanged, this, [this](bool vis) {
        static int prev = 380;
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
    bindKey(aKeys, QStringLiteral("F1"), QStringLiteral("Yardım"));
    m_ribbon->quickAccess()->addAction(aKeys);

    fillShortcutPanel(QString());
    m_setupDock->raise();
}

void MainWindow::fillShortcutPanel(const QString &filter) {
    if (!m_keysTree) return;
    m_keysTree->clear();
    // Grupları ilk görüldükleri sırayla, ama "Dosya" önce gelecek şekilde sırala
    const QStringList order = {QStringLiteral("Dosya"), QStringLiteral("Düzen"), QStringLiteral("İşleme"), QStringLiteral("Unsurlar"),
                               QStringLiteral("Ayar"), QStringLiteral("NC Kod"), QStringLiteral("Simülasyon"), QStringLiteral("Görünüm"),
                               QStringLiteral("Sekmeler"), QStringLiteral("Fare (3D ekran)"), QStringLiteral("Takım Deposu"),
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

// Tel erozyon: yüklü DXF/DWG çiziminin kapalı konturlarından Sodick / Mitsubishi programı
void MainWindow::wireEdm() {
    if (m_drawing.empty()) {
        QMessageBox::information(this, QStringLiteral("Tel Erozyon"),
                                 QStringLiteral("Önce kesilecek konturların olduğu DXF ya da DWG çizimini açın (DOSYA > DXF Aç)."));
        return;
    }
    WireDialog dlg(m_drawing, this);
    if (qEnvironmentVariableIsSet("FURCAM_WIRESHOT")) {
        dlg.show();
        dlg.grab().save(qEnvironmentVariable("FURCAM_WIRESHOT"));
        return;
    }
    dlg.exec();
}

// Ekran görüntüsü / tanıtım: yüklü modele sürekli döner bitirme (küre uçlu takım) ekler
void MainWindow::rotaryDemo(int style) {
    if (!m_rotary) return;
    m_quiet = true;
    m_rotary->setChecked(true);
    Operation r;
    r.type = OpType::ParallelFinish;
    r.name = QStringLiteral("Döner bitirme");
    r.p = defaultParams(r.type, context());
    for (const Tool &t : m_tools.tools)
        if (t.type == ToolType::BallEndMill) {
            r.p.toolNumber = t.number;
            break;
        }
    r.p.axis4Mode = 3;
    r.p.rotStyle = std::clamp(style, 0, 1);
    r.p.rotStepA = 3;
    r.p.stepOverPct = 25;
    r.p.resolution = 0.5;
    m_ops.push_back(r);
    m_selectedOp = static_cast<int>(m_ops.size()) - 1;
    if (qEnvironmentVariableIsSet("FURCAM_A4SHOT")) axis4SelectedOp();
    else computeOp(m_ops.back());
    refreshTree();
    refreshOverlay();
    updateInfo();
    m_quiet = false;
}

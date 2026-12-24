// Modelin yeni hali: işlemler, takımlar ve bağlamalar kalır; unsurlar yerine ve ölçüsüne göre yeniden eşlenir,
// yalnız etkilenen yollar yeniden hesaplanır.
#include "MainWindow.h"
#include "Art.h"
#include "CrashGuard.h"
#include "DialogCheck.h"
#include "ProjectGuard.h"
#include "SurfaceSelect.h"
#include "TestParts.h"
#include "Theme.h"
#include "Viewer.h"

#include <QApplication>
#include <QCheckBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QStatusBar>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace {

struct OpPlan {
    enum State { Keep, Recompute, Lost } state = Recompute;
    std::vector<int> features, faces, guard;
    QString what;
};

struct SetupPlan {
    Mesh mesh;
    std::vector<Feature> all, features;
    std::vector<revise::Link> links;
    std::vector<OpPlan> ops;
    QString size;        // dış ölçü değiştiyse açıklaması
    std::vector<revise::Mark> marks;
};

QString sizeText(const Bounds &b) {
    const auto n = [](float v) { return QString::number(double(v), 'f', 2).replace(QLatin1Char('.'), QLatin1Char(',')); };
    return QStringLiteral("%1 x %2 x %3").arg(n(b.size().x()), n(b.size().y()), n(b.size().z()));
}

QColor stateColor(revise::Link::State s) {
    switch (s) {
    case revise::Link::Changed: return QColor(0xE07B00);
    case revise::Link::Added: return QColor(0x1B8F4B);
    case revise::Link::Gone: return QColor(0xC8321E);
    default: return currentTheme().ribbon.dim;
    }
}

// true: yenile. recompute: etkilenen işlemler hemen hesaplansın mı
bool askPlan(QWidget *parent, const QStringList &setupNames, const std::vector<std::vector<Operation>> &ops, const std::vector<std::vector<Feature>> &before,
             const std::vector<SetupPlan> &plans, const QString &note, bool &recompute) {
    QDialog d(parent);
    d.setWindowTitle(QStringLiteral("Modeli Yenile"));
    d.setWindowIcon(art::line(QStringLiteral("refresh-cw")));
    d.resize(720, 560);
    auto *v = new QVBoxLayout(&d);
    v->setSpacing(10);
    int keep = 0, redo = 0, lost = 0;
    for (const SetupPlan &p : plans)
        for (const OpPlan &o : p.ops) ++(o.state == OpPlan::Keep ? keep : o.state == OpPlan::Lost ? lost : redo);
    auto *head = new QLabel(QStringLiteral("<b style='font-size:13pt'>%1 işlem aynen kalıyor, %2 işlem yeniden hesaplanacak</b>%3%4")
                                .arg(keep)
                                .arg(redo)
                                .arg(lost ? QStringLiteral("<br><span style='color:#c8321e'>%1 işlemin işlediği yer yeni modelde yok: yolu silinir, unsurunu siz seçmelisiniz.</span>").arg(lost) : QString(),
                                     note.isEmpty() ? QString() : QStringLiteral("<br>") + note.toHtmlEscaped()));
    head->setTextFormat(Qt::RichText);
    head->setWordWrap(true);
    v->addWidget(head);
    auto *t = new QTreeWidget;
    t->setColumnCount(2);
    t->setHeaderLabels({QStringLiteral("Ne"), QStringLiteral("Durum")});
    t->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    t->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    t->header()->setStretchLastSection(false);
    t->setSelectionMode(QAbstractItemView::NoSelection);
    v->addWidget(t, 1);
    for (size_t i = 0; i < plans.size(); ++i) {
        const SetupPlan &p = plans[i];
        const QString pre = plans.size() > 1 ? setupNames[int(i)] + QStringLiteral(": ") : QString();
        auto *f = new QTreeWidgetItem(t, {pre + QStringLiteral("Unsurlar")});
        int same = 0;
        if (!p.size.isEmpty()) {
            auto *it = new QTreeWidgetItem(f, {QStringLiteral("Parçanın dış ölçüsü"), p.size});
            it->setForeground(1, stateColor(revise::Link::Changed));
        }
        for (const revise::Link &l : p.links) {
            if (l.state == revise::Link::Same) {
                ++same;
                continue;
            }
            const Feature &x = l.from >= 0 ? before[i][size_t(l.from)] : p.features[size_t(l.to)];
            auto *it = new QTreeWidgetItem(f, {x.describe(), l.state == revise::Link::Gone ? QStringLiteral("Yok") : l.state == revise::Link::Added ? QStringLiteral("Yeni") : l.what});
            it->setForeground(1, stateColor(l.state));
        }
        if (f->childCount()) f->setText(1, QStringLiteral("%1 aynı").arg(same));
        else f->setText(1, QStringLiteral("Hepsi aynı (%1)").arg(same));
        if (p.ops.empty()) continue;
        auto *o = new QTreeWidgetItem(t, {pre + QStringLiteral("İşlemler")});
        for (size_t k = 0; k < p.ops.size(); ++k) {
            const OpPlan &s = p.ops[k];
            auto *it = new QTreeWidgetItem(o, {ops[i][k].name, s.what});
            it->setForeground(1, s.state == OpPlan::Keep ? stateColor(revise::Link::Added) : s.state == OpPlan::Lost ? stateColor(revise::Link::Gone) : stateColor(revise::Link::Changed));
        }
    }
    t->expandAll();
    auto *now = new QCheckBox(QStringLiteral("Etkilenen işlemleri hemen yeniden hesapla"));
    now->setChecked(recompute);
    now->setVisible(redo > 0);
    v->addWidget(now);
    auto *bb = new QDialogButtonBox;
    v->addWidget(bb);  // düğmelerden önce: varsayılan düğme ancak pencerenin içindeyken geçerli olur
    bb->addButton(QStringLiteral("Yenile"), QDialogButtonBox::AcceptRole)->setDefault(true);
    bb->addButton(QStringLiteral("Vazgeç"), QDialogButtonBox::RejectRole);
    QObject::connect(bb, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    QObject::connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    if (QCoreApplication::arguments().contains(QStringLiteral("--selftest"))) {  // sınama: göster, denetle, kapat
        d.show();
        for (int q = 0; q < 5; ++q) QCoreApplication::processEvents();
        dialogcheck::shoot(&d, QStringLiteral("modeli-yenile"));
        for (const QString &b : dialogcheck::clipped(&d)) fprintf(stderr, "SELFTEST kesik: %s\n", qPrintable(b));
        return true;
    }
    const bool ok = d.exec() == QDialog::Accepted;
    recompute = now->isChecked();
    return ok;
}

}  // namespace

void MainWindow::openModelAsk(const QString &path) {
    int ops = int(m_ops.size());
    for (const MillSetup &s : m_setups) ops += int(s.ops.size());
    if (m_mesh.empty() || (!ops && m_setups.size() < 2) || m_quiet) {
        openModel(path);
        return;
    }
    QMessageBox box(QMessageBox::Question, QStringLiteral("Model aç"),
                    QStringLiteral("Açık parçada %1 işlem var. \"%2\" bu parçanın yeni hali mi?").arg(ops).arg(QFileInfo(path).fileName()), QMessageBox::NoButton, this);
    box.setInformativeText(QStringLiteral("Yeni haliyse işlemler ve bağlamalar kalır, yalnız değişen yerler yeniden hesaplanır.\nBaşka parçaysa bu parçanın işlemleri kapanır."));
    QPushButton *same = box.addButton(QStringLiteral("Aynı parçanın yeni hali"), QMessageBox::AcceptRole);
    QPushButton *other = box.addButton(QStringLiteral("Başka parça"), QMessageBox::DestructiveRole);
    box.addButton(QStringLiteral("Vazgeç"), QMessageBox::RejectRole);
    box.setDefaultButton(same);
    box.exec();
    if (box.clickedButton() == same) reviseModel(path);
    else if (box.clickedButton() == other && (!m_guard || m_guard->maybeSave())) openModel(path);
}

void MainWindow::reviseDialog() {
    if (m_mesh.empty()) {
        QMessageBox::information(this, QStringLiteral("Modeli Yenile"), QStringLiteral("Önce bir model açın. Çizimden değişen parça gelince buradan yeni dosyayı seçersiniz."));
        return;
    }
    const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("Parçanın yeni hali"), {},
                                                      QStringLiteral("Modeller (*.stl *.STL *.step *.STEP *.stp *.STP *.igs *.IGS *.iges *.IGES)"));
    if (!path.isEmpty()) reviseModel(path);
}

bool MainWindow::reviseModel(const QString &path, bool ask) {
    if (m_simRunning || m_cancelFlag || m_mesh.empty()) return false;
    Mesh m;
    QString err;
    std::vector<cadimport::CadPoint> pts;
    const bool cad = cadimport::isCadFile(path);
    QApplication::setOverrideCursor(Qt::WaitCursor);
    statusBar()->showMessage(QStringLiteral("%1 okunuyor…").arg(QFileInfo(path).fileName()));
    QApplication::processEvents();
    const bool ok = cad ? cadimport::load(path, m, 0.01, &err, &pts) : m.loadStl(path, &err);
    QByteArray data;
    if (QFile f(path); ok && cad && f.open(QIODevice::ReadOnly)) data = f.readAll();
    QApplication::restoreOverrideCursor();
    if (!ok) {
        QMessageBox::warning(this, QStringLiteral("Model açılamadı"), err);
        return false;
    }
    if (!applyRevision(std::move(m), std::move(pts), data, cad ? QFileInfo(path).suffix().toLower() : QString(), ask)) return false;
    addRecent(path);
    return true;
}

bool MainWindow::applyRevision(Mesh fresh, std::vector<cadimport::CadPoint> pts, const QByteArray &cadData, const QString &cadSuffix, bool ask) {
    CrashGuard::breadcrumb(QStringLiteral("Model yenileniyor: %1").arg(fresh.name));
    simClose();
    m_showingSim = false;
    const int active = m_setup, count = int(m_setups.size());
    std::vector<SetupPlan> plans(static_cast<size_t>(count));
    std::vector<std::vector<Operation>> ops(static_cast<size_t>(count));  // yalnız ad / ayar: pencerede gösterilir
    std::vector<std::vector<Feature>> before(static_cast<size_t>(count));
    QStringList names;
    QString note;
    QVector3D shift;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    for (int i = 0; i < count; ++i) {
        swapSetupData(i);
        names << m_setups[size_t(i)].name;
        SetupPlan &p = plans[size_t(i)];
        before[size_t(i)] = m_features;
        for (const Operation &o : m_ops) {
            Operation x;
            x.name = o.name.isEmpty() ? o.typeName() : o.name;
            ops[size_t(i)].push_back(std::move(x));
        }
        if (m_mesh.empty()) continue;
        const QMatrix4x4 place = m_mesh.surfaceXf;
        if (i == 0) {  // dosyanın sıfırı kaymış olabilir: ilk bağlamada bulunur, hepsine uygulanır
            Mesh t = fresh;
            t.transform(place);
            const auto feats = filterFeatures(recognizeFeatures(t), m_featOpts);
            const QVector3D here = revise::alignShift(m_features, m_mesh.bounds(), feats, t.bounds());
            if (!here.isNull()) {
                shift = place.inverted().mapVector(here);
                note = QStringLiteral("Yeni dosyanın sıfırı farklı yerdeydi, parça eskisiyle üst üste getirildi.");
            }
        }
        p.mesh = fresh;
        QMatrix4x4 xf = place;
        xf.translate(shift);
        p.mesh.transform(xf);
        const Bounds a = m_mesh.bounds(), b = p.mesh.bounds();
        if ((a.size() - b.size()).length() > 0.01f) {
            p.size = QStringLiteral("%1 → %2").arg(sizeText(a), sizeText(b));
            if (m_stock.manual || m_stock.body) note += (note.isEmpty() ? QString() : QStringLiteral(" ")) + QStringLiteral("%1: kütük elle verilmiş, ölçüsü değişmez; kontrol edin.").arg(names.back());
        }
        p.all = recognizeFeatures(p.mesh);
        p.features = filterFeatures(p.all, m_featOpts);
        p.links = revise::match(m_features, p.features);
        for (const revise::Link &l : p.links) {
            if (l.state == revise::Link::Same) continue;
            const Feature &f = l.to >= 0 ? p.features[size_t(l.to)] : m_features[size_t(l.from)];
            p.marks.push_back({l.state, i, f.boundary, f.topZ, f.bottomZ});
        }
        const revise::ChangeMap changes(m_mesh, p.mesh);
        double aY0 = 0, aZ0 = 0, aY1 = 0, aZ1 = 0;
        m_stock.rotaryCenter(modelBounds(), aY0, aZ0);
        m_stock.rotaryCenter(b, aY1, aZ1);
        std::vector<facesel::Face> faceBefore, faceAfter;
        if (std::any_of(m_ops.begin(), m_ops.end(), [](const Operation &o) { return !o.p.faces.empty() || !o.p.guardFaces.empty(); })) {
            faceBefore = facesel::describe(m_mesh, facesel::faceIds(m_mesh));
            faceAfter = facesel::describe(p.mesh, facesel::faceIds(p.mesh));
        }
        for (const Operation &o : m_ops) {
            OpPlan s;
            std::vector<revise::Link> face;
            if (o.p.featAtA && !o.p.features.empty())
                face = revise::match(indexedFaceFeatures(m_mesh, o.p.indexA, aY0, aZ0), indexedFaceFeatures(p.mesh, o.p.indexA, aY1, aZ1));
            const auto &links = o.p.featAtA ? face : p.links;
            int gone = 0, goneFaces = 0, goneGuard = 0;
            s.features = revise::remap(o.p.features, links, &gone);
            double dia = 0;
            for (int n : {o.p.toolNumber, o.p.refToolNumber})
                if (const Tool *t = m_tools.find(n)) dia = std::max(dia, t->diameter);
            s.faces = facesel::remap(o.p.faces, faceBefore, faceAfter, &goneFaces);
            s.guard = facesel::remap(o.p.guardFaces, faceBefore, faceAfter, &goneGuard);
            const bool byFace = facesel::supports(o.type) && (!o.p.faces.empty() || !o.p.guardFaces.empty());
            if (byFace && revise::allLost(s.faces)) {
                s.state = OpPlan::Lost;
                s.what = QStringLiteral("Yüzeyi yok, yol silinir");
            } else if (byFace && (goneFaces || goneGuard)) {
                s.what = QStringLiteral("%1 işlenen, %2 korunan yüzey yok; kalanlarla hesaplanacak").arg(goneFaces).arg(goneGuard);
            } else if (revise::allLost(s.features)) {
                s.state = OpPlan::Lost;
                s.what = QStringLiteral("Unsuru yok, yol silinir");
            } else if (revise::stillValid(o, p.links, changes, dia)) {
                s.state = OpPlan::Keep;
                s.what = QStringLiteral("Aynı kalıyor");
            } else {
                s.what = gone ? QStringLiteral("%1 unsuru yok, kalanlarla hesaplanacak").arg(gone) : QStringLiteral("Yeniden hesaplanacak");
                if (!o.p.zFromFeatures) s.what += QStringLiteral(" (derinliği elle verilmiş)");
                if (!o.p.pathEdits.isEmpty()) s.what += QStringLiteral(" (elle düzeltilmiş yol)");
            }
            p.ops.push_back(std::move(s));
        }
    }
    swapSetupData(active);
    QApplication::restoreOverrideCursor();

    bool recompute = true;
    if (ask && !askPlan(this, names, ops, before, plans, note, recompute)) return false;

    m_revMarks.clear();
    int redo = 0, lost = 0, keep = 0;
    for (int i = 0; i < count; ++i) {
        swapSetupData(i);
        if (m_mesh.empty()) continue;
        SetupPlan &p = plans[size_t(i)];
        m_mesh = std::move(p.mesh);
        m_featuresAll = std::move(p.all);
        m_features = std::move(p.features);
        m_featSel.assign(m_features.size(), 0);
        for (size_t k = 0; k < m_ops.size(); ++k) {
            Operation &o = m_ops[k];
            o.p.features = p.ops[k].features;
            o.p.faces = p.ops[k].faces;
            o.p.guardFaces = p.ops[k].guard;
            if (p.ops[k].state == OpPlan::Keep) {
                ++keep;
                continue;
            }
            o.dirty = true;
            if (p.ops[k].state == OpPlan::Lost) {
                ++lost;
                o.path = Toolpath();
                o.warnings = QStringList{QStringLiteral("İşlediği unsur ya da yüzey yeni modelde yok; işlemi düzenleyip yeniden seçin.")};
            } else ++redo;
        }
        m_revMarks.insert(m_revMarks.end(), p.marks.begin(), p.marks.end());
    }
    swapSetupData(active);
    m_cadData = cadData;
    m_cadSuffix = cadSuffix;
    m_cadSnaps = std::move(pts);  // dosya koordinatında; kaydırma m_mesh.surfaceXf içinde
    m_rotCenterSet = false;
    clearUndo();  // eski unsur numaralarına dönülmesin
    updateSnaps();
    if (recompute && redo) {
        bool stop = false;
        for (int i = 0; i < count && !stop; ++i) {
            swapSetupData(i);
            for (Operation &o : m_ops) {
                if (!o.dirty || revise::allLost(o.p.features) || revise::allLost(o.p.faces)) continue;
                computeOp(o);
                if ((stop = m_lastCancelled)) break;
            }
        }
        swapSetupData(active);
    }
    syncSetupUi();
    refreshSetupBar();
    m_viewer->fitAll();
    updateWindowTitle();
    statusBar()->showMessage(QStringLiteral("Model yenilendi: %1 işlem aynı kaldı, %2 işlem %3%4").arg(keep).arg(redo).arg(recompute ? QStringLiteral("yeniden hesaplandı") : QStringLiteral("hesaplanmayı bekliyor"),
                                 lost ? QStringLiteral(", %1 işlemin unsuru yok").arg(lost) : QString()), 12000);
    return true;
}

// Ekran görüntüsü: kalıp plakasının yeni hali, değişen yerler renkli
void MainWindow::reviseDemo() {
    QTemporaryDir tmp;
    const QString file = tmp.filePath(QStringLiteral("kalip_plakasi_rev_b.stl"));
    if (!makeRevisedMoldPlate().saveStlBinary(file)) return;
    m_quiet = true;
    reviseModel(file, false);
}

void MainWindow::reviseSelfTest(int &failures) {
    const auto check = [&failures](bool ok, const char *what) {
        if (ok) return;
        ++failures;
        fprintf(stderr, "SELFTEST yenileme: %s\n", what);
    };
    QTemporaryDir tmp;
    const QString file = tmp.filePath(QStringLiteral("plaka_rev_b.stl"));
    check(makeRevisedMoldPlate().saveStlBinary(file), "dosya");
    m_ops.clear();
    loadTestPart(3);
    addFeatureDemo();
    m_quiet = true;
    setupDemo();  // ikinci bağlama da yenilenmeli
    check(m_setups.size() == 2 && m_setup == 1, "ikinci bağlama");
    activateSetup(0);
    const auto holeAt = [this](double x, double y) {
        for (int i = 0; i < int(m_features.size()); ++i)
            if (m_features[size_t(i)].type == Feature::Hole && std::hypot(m_features[size_t(i)].center.x() - x, m_features[size_t(i)].center.y() - y) < 0.6) return i;
        return -1;
    };
    const auto drill = [this](const char *name, int f) {
        Operation o;
        o.type = OpType::Drilling;
        o.name = QString::fromUtf8(name);
        o.p = defaultParams(o.type, context());
        o.p.toolNumber = 4;
        o.p.features = {f};
        for (Tool &t : m_tools.tools)
            if (t.number == 4) t.stickout = 90;  // tutucu plakaya değmesin
        computeOp(o);
        m_ops.push_back(o);
        return m_ops.size() - 1;
    };
    const size_t same = drill("Sol delik", holeAt(40, 120)), gone = drill("Köşe deliği", holeAt(12, 138)), moved = drill("Sağ delik", holeAt(160, 120));
    check(!m_ops[same].path.cycles.empty() && !m_ops[gone].path.cycles.empty() && !m_ops[moved].path.cycles.empty(), "delik işlemleri");
    QString code;
    QStringList w;
    generateGcode(code, w, QStringLiteral("ONCE"));
    {   // kaydetme kontrolü: temiz programda ciddi bulgu olmaz, bozulan kodda olur
        std::vector<ncsave::Part> parts = ncSaveParts(code);
        check(parts.size() == 3 && !parts[0].material && parts[1].material && parts[1].path.valid && parts[2].material, "denetlenecek parçalar");
        const auto run = [&] { return ncsave::run(parts, [](double) { return true; }); };
        ncsave::Report r = run();
        for (const QString &t : r.errors) fprintf(stderr, "  bulgu: %s\n", qPrintable(t));
        check(r.errors.isEmpty() && !r.cancelled, "temiz programda ciddi bulgu");
        const QString good = parts[1].code;
        const int z = int(good.indexOf(QRegularExpression(QStringLiteral("Z-\\d"))));
        parts[1].code.insert(z + 2, QLatin1Char('9'));  // Z-8. -> Z-98.
        r = run();
        check(!r.errors.isEmpty(), "bozuk Z fark edilmedi");
        check(ncsave::ask(this, r, true) == ncsave::Answer::Cancel, "ciddi bulguda kendiliğinden kaydedildi");
        check(ncsave::confirm(this, {parts[0]}, {}, false) == ncsave::Answer::Save, "temiz kod soruldu");
    }
    const Toolpath keep = m_ops[same].path;
    const int before = m_ops[same].p.features[0];
    const size_t second = m_setups[1].ops.size();
    check(reviseModel(file), "yenilenmedi");
    check(m_setups.size() == 2 && m_setup == 0 && m_setups[1].ops.size() == second, "bağlamalar kayboldu");
    check(m_setups[1].mesh.name == m_mesh.name, "ikinci bağlamanın modeli eski kaldı");
    check(m_ops[same].p.features == std::vector<int>{holeAt(40, 120)} && holeAt(40, 120) != before, "değişmeyen delik yanlış unsura bağlandı");
    check(!m_ops[same].dirty && m_ops[same].path.cycles.size() == keep.cycles.size() && m_ops[same].path.cycles[0].holes == keep.cycles[0].holes, "etkilenmeyen işlem yeniden hesaplandı");
    check(revise::allLost(m_ops[gone].p.features) && m_ops[gone].path.empty(), "olmayan deliğin yolu duruyor");
    check(m_ops[moved].p.features == std::vector<int>{holeAt(162, 120)} && !m_ops[moved].dirty && !m_ops[moved].path.cycles.empty() &&
              std::abs(m_ops[moved].path.cycles[0].holes[0].x() - 162) < 0.05, "kayan delik eski yerinde");
    check(m_revMarks.size() >= 4, "değişen yerler işaretlenmedi");
    check(generateGcode(code, w, QStringLiteral("SONRA")) && !m_ops[gone].path.moves.size(), "yenilemeden sonra NC");
    // unsur seçeneği değişince ve parça taşınınca işlemler doğru delikte kalır
    moveSetup(QVector3D(5, 3, 0), true, true);
    check(m_ops[same].p.features == std::vector<int>{holeAt(45, 123)} && m_ops[same].dirty, "taşınınca unsur bağı koptu");
    clearUndo();
    resetSetups();
    m_ops.clear();
}

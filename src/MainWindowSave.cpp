// NC kodunu kaydetme: kod önce geri okunup parçayla karşılaştırılır (NcSaveCheck), sonra güvenli yazılır (SafeFile).
#include "TrialDialog.h"
#include "Guide.h"
#include "ProjectGuard.h"
#include "Ribbon.h"
#include <QStatusBar>
#include "MainWindow.h"
#include "NcCheckDialog.h"
#include "PostM80.h"
#include "PostTemplateDialog.h"
#include <QSettings>
#include "RotarySim.h"
#include "SafeFile.h"
#include "SetupSheet.h"

#include <QDir>
#include <QFileDialog>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <algorithm>
#include <cmath>

namespace {

// Hesaplanan yolun kesme hareketleri, iş sıfırına göre
Bounds pathBounds(const std::vector<Operation> &ops, const QVector3D &origin) {
    Bounds b;
    for (const Operation &op : ops) {
        const auto &mv = op.path.moves;
        for (size_t i = 0; i < mv.size(); ++i) {
            if (mv[i].type == Move::Rapid) continue;
            if (i) b.expand(mv[i - 1].p - origin);
            b.expand(mv[i].p - origin);
        }
        for (const DrillCycle &c : op.path.cycles)
            for (const QPointF &h : c.holes)
                for (const double z : {c.depthZ, c.topZ + c.rPlane}) b.expand(QVector3D(float(h.x()), float(h.y()), float(z)) - origin);
    }
    return b;
}

bool turns(const std::vector<Operation> &ops) {
    std::vector<const Operation *> l;
    for (const Operation &o : ops) l.push_back(&o);
    return hasRotaryMoves(l);
}

}  // namespace

std::vector<ncsave::Part> MainWindow::ncSaveSyntax(const QString &fullCode) {
    nc::Options opt;
    opt.maxRpm = m_maxRpm;
    opt.rapid = m_machine.rapidXY;
    opt.toolChangeSec = m_machine.toolChangeSec;
    for (const Tool &t : m_tools.tools) opt.knownTools.push_back(t.number);

    std::vector<ncsave::Part> out;
    ncsave::Part whole;  // dosyanın tamamı: satır denetimi
    whole.code = fullCode;
    whole.options = opt;
    out.push_back(std::move(whole));
    return out;
}

std::vector<ncsave::Part> MainWindow::ncSaveParts(const QString &fullCode) {
    std::vector<ncsave::Part> out = ncSaveSyntax(fullCode);
    const nc::Options opt = out.front().options;
    // Talaş ve sınır denetimi bağlama bağlama: her birinin sıfırı ve kütüğü ayrı, çoklu parçada hepsi aynı olduğundan yalnız ilki
    const bool all = m_postAllSetups && m_setups.size() > 1;
    const int active = m_setup;
    for (int i = 0; i < int(m_setups.size()); ++i) {
        if (!all && i != active) continue;
        swapSetupData(i);
        MillSetup &s = m_setups[size_t(i)];
        if (std::all_of(m_ops.begin(), m_ops.end(), [](const Operation &o) { return o.path.empty(); })) continue;
        const PartLayout layout = std::exchange(s.layout, PartLayout());
        ncsave::Part p;
        QStringList ignored;
        const bool ok = generateGcode(p.code, ignored, QStringLiteral("KONTROL"), false);
        s.layout = layout;
        if (!ok) continue;
        p.options = opt;
        p.issues = false;  // satırlar yukarıda bütün dosyada denetlendi
        if (m_setups.size() > 1) p.label = QStringLiteral("%1 (G%2)").arg(s.name).arg(s.wcs);
        const MachiningContext c = context();
        if (turns(m_ops)) {
            // A dönerken koddan talaş kaldırma yok: 4. eksen simülasyonu hesaplanan yolla yapılır
            const auto ops = std::make_shared<std::vector<Operation>>(m_ops);
            const auto mesh = std::make_shared<Mesh>(m_mesh);
            const auto tools = std::make_shared<ToolLibrary>(m_tools);
            p.material = [ops, mesh, tools, c](const nc::Program &, const std::function<bool(double)> &progress) {
                NcMaterialResult r;
                MachiningContext k = c;
                k.mesh = mesh->empty() ? nullptr : mesh.get();
                k.drawing = nullptr;
                k.features = nullptr;
                k.tools = tools.get();
                std::vector<const Operation *> list;
                for (const Operation &o : *ops) list.push_back(&o);
                const SimResult sim = simulateRotary(list, k, 1.0, progress);
                if (sim.cancelled) return r;
                r.ok = true;
                if (sim.maxGouge > 0.3) r.messages << QStringLiteral("4. eksen: parçaya dalma var, en fazla %1 mm").arg(sim.maxGouge, 0, 'f', 2);
                if (sim.rapidCollisions) r.messages << QStringLiteral("4. eksen: hızlı harekette malzemeye çarpma, %1 yerde").arg(sim.rapidCollisions);
                return r;
            };
        } else {
            p.material = ncMaterial();
            // Radyus telafisinde (G41 / G42) kod parça kenarını yazar, takım merkezini değil
            if (c.model.valid && std::none_of(m_ops.begin(), m_ops.end(), [](const Operation &o) { return o.p.radiusComp != 0; })) p.path = pathBounds(m_ops, m_stock.originPoint(c.model));
        }
        out.push_back(std::move(p));
    }
    swapSetupData(active);
    return out;
}

void MainWindow::onSaveGcode() {
    if (m_ops.empty() && m_setups.size() < 2) {
        QMessageBox::information(this, QStringLiteral("G-code"), QStringLiteral("Önce İşleme adımından en az bir işlem ekleyin."));
        return;
    }
    QString base = m_mesh.empty() ? (m_drawing.empty() ? QStringLiteral("program") : m_drawing.name) : m_mesh.name;
    QString code;
    QStringList warnings;
    if (!generateGcode(code, warnings, base)) return;
    const bool part = m_startOp >= 0;
    if (part) {
        warnings.prepend(QStringLiteral("Program %1. işlemden başlıyor: önceki %2 işlem bu parçada bitmiş olmalı").arg(m_startOp + 1).arg(m_startOp));
        base = QFileInfo(base).completeBaseName() + QStringLiteral("-islem%1").arg(m_startOp + 1);
    }
    warnings << toollife::warnings(toolUses(), partsPerCycle());
    for (int i = 0; i < int(m_setups.size()); ++i) {
        if (i != m_setup && !m_postAllSetups) continue;
        for (const Operation &o : i == m_setup ? m_ops : m_setups[size_t(i)].ops)
            if (o.path.empty() && !part) warnings << QStringLiteral("\"%1\" koda girmedi: %2").arg(o.name.isEmpty() ? o.typeName() : o.name, o.warnings.isEmpty() ? QStringLiteral("takım yolu yok") : o.warnings.first());
    }
    if (m_ncView && !part) onGcodePreview();
    refreshTree();
    QStringList special;  // koddan anlaşılmayan, tezgahta denenmemiş özellikler
    for (int i = 0; i < int(m_setups.size()); ++i)
        for (const Operation &o : i == m_setup ? m_ops : m_setups[size_t(i)].ops)
            if (o.type == OpType::Undercut && !o.path.empty() && (i == m_setup || m_postAllSetups)) special << QStringLiteral("ters-aci");
    warnings << trial::warnings(trial::Program::Mill, code, special);
    QString checked;
    const ncsave::Answer a = ncsave::confirm(this, ncsave::enabled() ? (part ? ncSaveSyntax(code) : ncSaveParts(code)) : std::vector<ncsave::Part>(), warnings, true, &checked);
    if (a == ncsave::Answer::Open) openNcCheck();
    if (a != ncsave::Answer::Save) return;
    const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("G-code kaydet (Mitsubishi M80)"), base + QStringLiteral(".nc"),
                                                      QStringLiteral("G-code (*.nc *.tap *.txt)"));
    if (path.isEmpty()) return;
    const auto lines = code.count(QLatin1Char('\n'));
#ifdef Q_OS_WIN
    code.replace(QLatin1Char('\n'), QStringLiteral("\r\n"));
#endif
    QString err;
    if (!safefile::write(path, code.toLatin1(), &err)) {
        QMessageBox::warning(this, QStringLiteral("Kaydedilemedi"), err);
        return;
    }
    QMessageBox::information(this, QStringLiteral("G-code"),
                             QStringLiteral("G-code kaydedildi, diskten geri okunup karşılaştırıldı:\n%1\n\n%2 satır. %3\n\nMakinede çalıştırmadan önce simülasyonda ve havada deneyin.")
                                 .arg(QDir::toNativeSeparators(path)).arg(lines).arg(checked));
}

void MainWindow::saveFromOp(int op) {
    if (op < 0 || op >= int(m_ops.size())) return;
    m_startOp = op;
    onSaveGcode();
    m_startOp = -1;
}

// Kısaltılmış program: her işlemin ilk birkaç hareketi. İş yoksa iki takımlı örnek
QString MainWindow::postPreview(const PostTemplate &t) {
    std::vector<Operation> ops;
    for (const Operation &o : m_ops) {
        if (o.path.empty() || ops.size() >= 6) continue;
        Operation s;
        s.type = o.type;
        s.name = o.name;
        s.p = o.p;
        s.p.useSubprogram = false;
        s.path.moves.assign(o.path.moves.begin(), o.path.moves.begin() + std::ptrdiff_t(std::min<size_t>(o.path.moves.size(), 7)));
        s.path.cycles = o.path.cycles;
        ops.push_back(std::move(s));
    }
    ToolLibrary lib = m_tools;
    if (ops.empty()) {
        lib = ToolLibrary::defaults();
        for (int k = 0; k < 2; ++k) {
            Operation s;
            s.type = k ? OpType::Contour2D : OpType::ZLevelRough;
            s.name = k ? QStringLiteral("Örnek bitirme") : QStringLiteral("Örnek kaba");
            s.p.toolNumber = lib.tools[size_t(k) % lib.tools.size()].number;
            for (const QVector3D &p : {QVector3D(0, 0, 50), QVector3D(0, 0, -1), QVector3D(40, 0, -1), QVector3D(40, 30, -1), QVector3D(40, 30, 50)}) {
                Move m;
                m.type = p.z() > 0 ? Move::Rapid : Move::Feed;
                m.p = p;
                s.path.moves.push_back(m);
            }
            ops.push_back(std::move(s));
        }
    }
    std::vector<const Operation *> list;
    for (const Operation &o : ops) list.push_back(&o);
    PostOptions po;
    po.tpl = t;
    po.wcs = m_setups[size_t(m_setup)].wcs;
    po.programName = m_mesh.empty() ? QStringLiteral("ORNEK") : m_mesh.name;
    if (!m_ops.empty()) po.workOrigin = m_stock.originPoint(modelBounds());
    po.maxRpm = m_maxRpm;
    po.highSpeed = m_postHighSpeed;
    po.shopName = m_shopName;
    po.aClamp = m_postAClamp;
    po.aClampCode = m_postAClampOn;
    po.aUnclampCode = m_postAClampOff;
    po.aAxis = !m_ops.empty() && m_stock.rotaryCenter(modelBounds(), po.aY, po.aZ);
    QStringList ignored;
    return postMitsubishiM80(list, lib, po, &ignored);
}

void MainWindow::postTemplateDialog() {
    PostTemplateDialog d(m_postTpl, [this](const PostTemplate &t) { return postPreview(t); }, this);
    if (d.exec() != QDialog::Accepted) return;
    m_postTpl = d.value();
    QSettings st;
    m_postTpl.save(st);
    if (m_ncView && !m_ncView->toPlainText().isEmpty()) onGcodePreview();
}

archive::Hooks MainWindow::archiveHooks() {
    archive::Hooks h;
    h.program = QStringLiteral("freze");
    h.suffix = QStringLiteral("fcam");
    h.guard = m_guard;
    h.nc = [this](QString *ext) {
        *ext = QStringLiteral("nc");
        QString code;
        QStringList w;
        const QString base = m_mesh.empty() ? (m_drawing.empty() ? QStringLiteral("program") : m_drawing.name) : m_mesh.name;
        return generateGcode(code, w, base) ? code : QString();
    };
    h.sheet = [this](const QString &path) { return modelBounds().valid && sheet::writePdf(buildSheet(), path); };
    return h;
}

void MainWindow::openGuide() {
    guide::open(this, QLatin1Char('F'), m_ribbon->currentPage(), [this] { openSampleJob(); });
}

bool MainWindow::openSampleJob() {
    if (m_simRunning || m_cancelFlag || (m_guard && !m_guard->maybeSave())) return false;
    stopBackground();
    m_ops.clear();
    m_drawing = Drawing2D();
    m_tools = ToolLibrary();
    m_activeTool = 0;
    m_projectPath.clear();
    loadTestPart(3);
    addFeatureDemo();
    showWorkspace();
    if (m_guard) m_guard->markSaved();
    updateWindowTitle();
    statusBar()->showMessage(QStringLiteral("Örnek iş açıldı: delikli kalıp plakası, %1 işlem. Adımları sırayla gezin.").arg(m_ops.size()), 12000);
    return true;
}

void MainWindow::trialDialog() {
    trial::Machine m;
    m.wcs = m_setups[size_t(m_setup)].wcs;
    m.aClamp = m_postAClamp;
    m.aClampCode = m_postAClampOn;
    m.aUnclampCode = m_postAClampOff;
    m.inverseTime = m_postInverseTime;
    trial::Dialog(trial::Program::Mill, m, this).exec();
}

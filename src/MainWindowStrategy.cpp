// Strateji Yöneticisi: unsurları kurallarla otomatik programlama (Unsur İşle)
#include "MainWindow.h"
#include "Material.h"
#include "OpMemoryDialogs.h"
#include "OpMemoryMill.h"
#include "StrategyDialog.h"
#include "StrategyRules.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QMessageBox>
#include <QStandardPaths>
#include <QStatusBar>
#include <QTimer>

namespace {
QString rulesPath() {
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(dir);
    return dir + QStringLiteral("/strateji-kurallari.json");
}

strat::RuleSet loadRules() {
    strat::RuleSet r = strat::RuleSet::defaults();
    QFile f(rulesPath());
    if (f.open(QIODevice::ReadOnly)) {
        strat::RuleSet loaded;
        if (loaded.fromJson(f.readAll())) r = loaded;
    }
    return r;
}

void saveRules(const strat::RuleSet &r) {
    QFile f(rulesPath());
    if (f.open(QIODevice::WriteOnly)) f.write(r.toJson());
}
} // namespace

void MainWindow::onAutoDrillHoles() {
    const bool quiet = m_quiet || qEnvironmentVariableIsSet("FURCAM_AUTOPROG");  // ekran görüntüsü: kutu açılmaz
    if (m_features.empty()) {
        if (!quiet) QMessageBox::information(this, QStringLiteral("Unsur İşle"), QStringLiteral("Önce bir model açın ve unsurları bulun."));
        return;
    }
    const strat::RuleSet rules = loadRules();
    const MachiningContext ctx = context();
    const double stockTop = ctx.stock.valid ? ctx.stock.max.z() : 0.0;
    const double modelTop = ctx.model.valid ? ctx.model.max.z() : stockTop;
    const ToolLibrary avail = planningTools();
    strat::Plan plan = strat::planFeatures(m_features, selectedFeatures(), avail, rules, stockTop, modelTop);
    if (plan.ops.empty()) {
        QString msg = QStringLiteral("Hiç işlem oluşturulmadı.");
        if (!plan.missing.isEmpty()) msg += QStringLiteral("\nTakım deposunda eksik: %1").arg(plan.missing.join(QStringLiteral(", ")));
        if (!plan.notes.isEmpty()) msg += QStringLiteral("\n") + plan.notes.join(QStringLiteral("\n"));
        if (quiet) statusBar()->showMessage(msg.replace('\n', ' '));
        else QMessageBox::information(this, QStringLiteral("Unsur İşle"), msg);
        return;
    }
    UndoState before = snapshot(QStringLiteral("Unsur İşle"));
    {  // depodan gelen takımların T numaralarını kullanıcı verir
        std::vector<int> numbers;
        for (const strat::PlannedOp &po : plan.ops) numbers.push_back(po.toolNumber);
        std::map<int, int> given;
        if (!assignToolNumbers(avail, numbers, !quiet, given)) return;
        for (strat::PlannedOp &po : plan.ops)
            if (const auto it = given.find(po.toolNumber); it != given.end()) po.toolNumber = it->second;
        strat::sortPlan(plan, rules);
    }
    QStringList made;
    for (const strat::PlannedOp &po : plan.ops) {
        const Tool *tool = m_tools.find(po.toolNumber);
        if (!tool) continue;
        Operation op;
        op.type = po.type;
        op.p = defaultParams(op.type, ctx);
        op.p.toolNumber = po.toolNumber;
        op.p.features = po.features;
        op.p.modelType = 0;
        op.name = po.name;
        switch (po.type) {
        case OpType::Drilling:
            op.p.holeStrategy = po.holeStrategy;
            op.p.peck = po.peck;
            op.p.cycle = po.peck > 0 ? DrillCycle::Peck : DrillCycle::Spot;
            if (po.fixedDepth) {  // punta: delik ağzından sabit derinlik
                op.p.zFromFeatures = false;
                op.p.useStockTop = false;
                op.p.topZ = po.topZ;
                op.p.bottomZ = po.topZ - po.depth;
            } else {
                op.p.zFromFeatures = true;
            }
            break;
        case OpType::Chamfer2D:
            op.p.zFromFeatures = true;
            op.p.side = po.side;
            op.p.chamferWidth = po.chamferWidth;
            break;
        case OpType::Facing: break;
        default:
            op.p.zFromFeatures = true;
            op.p.useXYZAllowance = true;
            op.p.xyAllowance = po.xyAllow;
            op.p.zAllowance = po.zAllow;
            op.p.allowance = po.xyAllow;
            op.p.stepOverPct = po.stepOverPct;
            op.p.stepDown = po.stepDown;
            op.p.side = po.side;
            op.p.selectedOnly = true;
            if (qEnvironmentVariableIsSet("FURCAM_CONTOURCORNER")) op.p.contourCorner = qEnvironmentVariableIntValue("FURCAM_CONTOURCORNER");
            if (qEnvironmentVariableIsSet("FURCAM_CHIPTHIN")) op.p.chipThinning = true;
            break;
        }
        const CuttingData c = opmem::suggest(*tool, m_material, m_maxRpm, op.type);
        op.p.rpm = c.rpm;
        op.p.feed = c.feed;
        op.p.plungeFeed = c.plungeFeed;
        QElapsedTimer tm;
        tm.start();
        computeOp(op);
        if (quiet) qInfo("%s: %lld ms, %d hareket", qPrintable(op.name), static_cast<long long>(tm.elapsed()), static_cast<int>(op.path.moves.size()));
        if (m_lastCancelled) break;
        m_ops.push_back(op);
        made << QStringLiteral("%1 (T%2)").arg(op.name).arg(op.p.toolNumber);
    }
    if (!made.isEmpty()) commitUndo(std::move(before));
    m_selectedOp = made.isEmpty() ? m_selectedOp : static_cast<int>(m_ops.size()) - 1;
    refreshTree();
    refreshOverlay();
    updateInfo();
    QString msg = made.isEmpty() ? QStringLiteral("Hiç işlem eklenmedi.") : QStringLiteral("Eklenen işlemler:\n• ") + made.join(QStringLiteral("\n• "));
    if (!plan.missing.isEmpty())
        msg += QStringLiteral("\n\nTakım deposunda eksik: %1\nTakım deposuna ekleyip tekrar çalıştırın.").arg(plan.missing.join(QStringLiteral(", ")));
    if (!plan.notes.isEmpty()) msg += QStringLiteral("\n\n") + plan.notes.join(QStringLiteral("\n"));
    if (quiet) statusBar()->showMessage(msg.replace('\n', ' '));
    else QMessageBox::information(this, QStringLiteral("Unsur İşle"), msg);
}

void MainWindow::strategyManager() {
    const MachiningContext ctx = context();
    const double stockTop = ctx.stock.valid ? ctx.stock.max.z() : 0.0;
    const double modelTop = ctx.model.valid ? ctx.model.max.z() : stockTop;
    const std::vector<int> sel = selectedFeatures();
    StrategyDialog dlg(loadRules(), [this, sel, stockTop, modelTop](const strat::RuleSet &r) {
        return strat::planFeatures(m_features, sel, planningTools(), r, stockTop, modelTop);
    }, this);
    if (qEnvironmentVariableIsSet("FURCAM_STRATSHOT")) {  // ekran görüntüsü: FURCAM_STRATTAB sekmesi
        dlg.showTab(qEnvironmentVariableIntValue("FURCAM_STRATTAB"));
        dlg.show();
        dlg.grab().save(qEnvironmentVariable("FURCAM_STRATSHOT"));
        return;
    }
    const int res = dlg.exec();
    if (res == QDialog::Rejected) return;
    saveRules(dlg.rules());
    if (res == QDialog::Accepted) onAutoDrillHoles();
}

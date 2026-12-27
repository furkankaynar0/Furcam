// Freze: işlem şablonları, saklanan kesme değerleri, tezgah başı kağıdı
#include "DialogUndo.h"
#include "Guide.h"
#include "TrialDialog.h"
#include "BugReport.h"
#include "CycleTime.h"
#include <QRegularExpression>
#include <QSettings>
#include "ProjectGuard.h"
#include "PostTemplateDialog.h"
#include <QLineEdit>
#include "MainWindow.h"
#include "CadImport.h"
#include "NcCompareDialog.h"
#include "Thumbnail.h"
#include "ToolLifeDialog.h"
#include "Art.h"
#include "Checks.h"
#include "Material.h"
#include "OpDialogBase.h"
#include "OpMemoryDialogs.h"
#include "OpMemoryMill.h"
#include "PathEditDialog.h"
#include "TestParts.h"
#include "RibbonIcons.h"
#include "SetupSheet.h"
#include "Viewer.h"

#include "DialogCheck.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QFileInfo>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QStatusBar>
#include <algorithm>
#include <cmath>
#include <set>

namespace {
QString useName(int type) {
    Operation o;
    o.type = static_cast<OpType>(type);
    return o.typeName();
}

QString mm(double v, int digits = 1) { return QString::number(std::round(v * std::pow(10, digits)) / std::pow(10, digits), 'g', 10); }

// Sıfır noktasının kütükteki yeri, sözle
QString zeroText(const Bounds &b, const Bounds &part, const QVector3D &o) {
    auto along = [](double v, const Bounds &s, const Bounds &m, int a, const QString &lo, const QString &hi) {
        const double c = 0.5 * (s.min[a] + s.max[a]), mc = 0.5 * (m.min[a] + m.max[a]);
        if (std::abs(v - s.min[a]) < 0.01) return QStringLiteral("kütük ") + lo;
        if (std::abs(v - s.max[a]) < 0.01) return QStringLiteral("kütük ") + hi;
        if (std::abs(v - c) < 0.01) return QStringLiteral("kütük ortası");
        if (std::abs(v - m.min[a]) < 0.01) return QStringLiteral("parça ") + lo;
        if (std::abs(v - m.max[a]) < 0.01) return QStringLiteral("parça ") + hi;
        if (std::abs(v - mc) < 0.01) return QStringLiteral("parça ortası");
        return QStringLiteral("kütük %1 +%2").arg(lo, mm(v - s.min[a], 2));
    };
    return QStringLiteral("X %1\nY %2\nZ %3")
        .arg(along(o.x(), b, part, 0, QStringLiteral("solu"), QStringLiteral("sağı")), along(o.y(), b, part, 1, QStringLiteral("önü"), QStringLiteral("arkası")),
             along(o.z(), b, part, 2, QStringLiteral("altı"), QStringLiteral("üstü")));
}
}  // namespace

// ============================================================================================
// Kesme değerleri
// ============================================================================================
void MainWindow::rememberOpCut(int index) {
    if (index < 0 || index >= int(m_ops.size())) return;
    const Operation &op = m_ops[size_t(index)];
    const Tool *t = m_tools.find(op.p.toolNumber);
    if (!t) return;
    opmem::rememberCut(opmem::millCut(op, *t, m_material));
    statusBar()->showMessage(QStringLiteral("Saklandı: %1, %2, S%3 F%4. Aynı takım ve malzemede %2 açınca bu değerler gelir.")
                                 .arg(t->name, op.typeName()).arg(op.p.rpm).arg(op.p.feed),
                             8000);
}

void MainWindow::cutListDialog() {
    CutListDialog d(QStringLiteral("freze"), materialNames(), useName, [](int) { return true; }, this);
    d.exec();
}

// ============================================================================================
// Şablonlar
// ============================================================================================
QMenu *MainWindow::makeTemplateMenu() {
    auto *menu = new QMenu(this);
    connect(menu, &QMenu::aboutToShow, this, [this, menu] {
        menu->clear();
        menu->addAction(art::line(QStringLiteral("plus")), QStringLiteral("Bu işlemleri şablon olarak sakla…"), this, [this] { saveTemplateDialog(); })->setEnabled(!m_ops.empty());
        const std::vector<QJsonObject> list = opmem::templates(QStringLiteral("freze"));
        if (!list.empty()) menu->addSeparator();
        for (const QJsonObject &t : list) {
            const QString n = t["name"].toString();
            QString shown = n;
            menu->addAction(art::line(QStringLiteral("layers")), shown.replace(QLatin1Char('&'), QStringLiteral("&&")) + QStringLiteral("…"), this, [this, n] { applyTemplateDialog(n); });
        }
    });
    return menu;
}

void MainWindow::saveTemplateDialog() {
    if (m_ops.empty()) {
        QMessageBox::information(this, QStringLiteral("Şablon"), QStringLiteral("Önce saklanacak işlemleri ekleyin."));
        return;
    }
    std::vector<TemplateSaveDialog::Row> rows;
    for (const Operation &o : m_ops) {
        const Tool *t = m_tools.find(o.p.toolNumber);
        rows.push_back({o.name, QStringLiteral("T%1 %2").arg(o.p.toolNumber).arg(t ? t->name : QString()), QStringLiteral("S%1 F%2").arg(o.p.rpm).arg(o.p.feed)});
    }
    QStringList names;
    for (const QJsonObject &t : opmem::templates(QStringLiteral("freze"))) names << t["name"].toString();
    TemplateSaveDialog d(rows, names, QString(), this);
    if (d.exec() != QDialog::Accepted) return;
    std::vector<const Operation *> ops;
    for (int i : d.selected()) ops.push_back(&m_ops[size_t(i)]);
    const Bounds mb = modelBounds();
    if (opmem::saveTemplate(opmem::millTemplate(d.name(), ops, m_tools, m_features, mb, m_stock.box(mb), m_material)))
        statusBar()->showMessage(QStringLiteral("\"%1\" şablonu saklandı: %2 işlem").arg(d.name()).arg(ops.size()), 6000);
    else
        QMessageBox::warning(this, QStringLiteral("Şablon"), QStringLiteral("Şablon dosyası yazılamadı:\n%1").arg(opmem::dataFile(QStringLiteral("islem-sablonlari.json"))));
}

TemplateApplyDialog::Preview MainWindow::templatePreview(const QJsonObject &tpl) const {
    TemplateApplyDialog::Preview pv;
    const Bounds mb = modelBounds();
    for (const opmem::MillRow &r : opmem::planMill(tpl, m_features, mb, m_stock.box(mb)))
        pv.rows.push_back({r.op.name, r.target, r.note, r.op.p.toolNumber, r.ok});
    pv.material = tpl["material"].toInt(-1);
    std::set<int> taken;
    for (const auto &u : usedTools()) taken.insert(u.first);
    const std::vector<Tool> tools = opmem::millTools(tpl);
    std::vector<char> done(tools.size(), 0);
    pv.tools.resize(tools.size());
    for (size_t i = 0; i < tools.size(); ++i) {  // önce programda zaten olanlar
        pv.tools[i].number = pv.tools[i].given = tools[i].number;
        pv.tools[i].name = tools[i].name.isEmpty() ? toolTypeName(tools[i].type) : tools[i].name;
        for (const Tool &t : m_tools.tools)
            if (opmem::sameTool(tools[i], t)) {
                pv.tools[i].given = t.number;
                pv.tools[i].inProgram = true;
                taken.insert(t.number);
                done[i] = 1;
                break;
            }
    }
    for (size_t i = 0; i < tools.size(); ++i) {
        if (done[i]) continue;
        int n = tools[i].number;
        if (n <= 0 || taken.count(n))
            for (n = 1; taken.count(n);) ++n;
        taken.insert(n);
        pv.tools[i].given = n;
    }
    return pv;
}

void MainWindow::applyTemplateDialog(const QString &name) {
    if (!modelBounds().valid) {
        QMessageBox::information(this, QStringLiteral("Şablon"), QStringLiteral("Önce şablonun uygulanacağı parçayı açın."));
        return;
    }
    TemplateApplyDialog d(QStringLiteral("freze"), materialNames(), int(m_material), usedTools(), [this](const QJsonObject &t) { return templatePreview(t); }, name, this);
    if (d.exec() != QDialog::Accepted) return;
    applyTemplate(d.current(), d.selected(), d.numbers(), d.recalcCutting());
}

int MainWindow::applyTemplate(const QJsonObject &tpl, const std::vector<int> &rows, const std::map<int, int> &numbers, bool recalc) {
    const Bounds mb = modelBounds();
    std::vector<opmem::MillRow> plan = opmem::planMill(tpl, m_features, mb, m_stock.box(mb));
    UndoState before = snapshot(QStringLiteral("\"%1\" şablonu uygulandı").arg(tpl["name"].toString()));
    auto mapped = [&](int n) {
        const auto it = numbers.find(n);
        return it != numbers.end() ? it->second : n;
    };
    std::set<int> needed;
    for (int i : rows) {
        const Operation &o = plan[size_t(i)].op;
        needed.insert(o.p.toolNumber);
        if (o.type == OpType::RestRough) needed.insert(o.p.refToolNumber);
    }
    for (Tool t : opmem::millTools(tpl)) {
        if (!needed.count(t.number)) continue;
        const int to = mapped(t.number);
        const Tool *cur = m_tools.find(to);
        if (cur && opmem::sameTool(t, *cur)) continue;
        if (t.offset == t.number) t.offset = 0;  // ofset T ile birlikte değişir
        t.number = to;
        auto &v = m_tools.tools;
        v.erase(std::remove_if(v.begin(), v.end(), [&](const Tool &o) { return o.number == to; }), v.end());
        v.push_back(t);
        std::sort(v.begin(), v.end(), [](const Tool &a, const Tool &b) { return a.number < b.number; });
    }
    markToolChanges(before.tools);
    int added = 0;
    for (int i : rows) {
        Operation op = std::move(plan[size_t(i)].op);
        op.p.toolNumber = mapped(op.p.toolNumber);
        op.p.refToolNumber = mapped(op.p.refToolNumber);
        if (const Tool *t = recalc ? m_tools.find(op.p.toolNumber) : nullptr) {
            const CuttingData c = opmem::suggest(*t, m_material, m_maxRpm, op.type);
            op.p.rpm = c.rpm;
            op.p.feed = std::round(c.feed);
            op.p.plungeFeed = c.plungeFeed;
        }
        computeOp(op);
        if (m_lastCancelled) break;
        m_ops.push_back(std::move(op));
        ++added;
    }
    if (added) {
        commitUndo(std::move(before));
        m_selectedOp = int(m_ops.size()) - 1;
    } else {
        m_tools = before.tools;
    }
    refreshTree();
    refreshOverlay();
    updateInfo();
    int warned = 0;
    for (int k = int(m_ops.size()) - added; k < int(m_ops.size()); ++k) warned += m_ops[size_t(k)].warnings.isEmpty() ? 0 : 1;
    statusBar()->showMessage(QStringLiteral("\"%1\": %2 işlem eklendi%3").arg(tpl["name"].toString()).arg(added)
                                 .arg(warned ? QStringLiteral(", %1 işlemde uyarı var").arg(warned) : QString()), 8000);
    return added;
}

// ============================================================================================
// Tezgah başı kağıdı
// ============================================================================================
sheet::Sheet MainWindow::buildSheet() {
    sheet::Sheet s;
    s.module = QStringLiteral("Freze");
    s.part = m_mesh.empty() ? m_drawing.name : m_mesh.name;
    s.part = QFileInfo(s.part).completeBaseName().isEmpty() ? s.part : QFileInfo(s.part).completeBaseName();
    s.program = m_projectPath.isEmpty() ? QString() : QFileInfo(m_projectPath).fileName();
    s.machine = m_machine.name.contains(QStringLiteral("M80")) ? m_machine.name : m_machine.name + QStringLiteral(" · Mitsubishi M80");
    s.date = QDateTime::currentDateTime().toString(QStringLiteral("dd.MM.yyyy HH:mm"));
    const int back = m_setup;
    for (int i = 0; i < int(m_setups.size()); ++i) {
        swapSetupData(i);
        const MillSetup &st = m_setups[size_t(i)];
        const Bounds mb = modelBounds();
        sheet::Page pg;
        pg.title = QStringLiteral("%1 · G%2").arg(st.name).arg(st.wcs);
        if (mb.valid) {
            const Bounds sb = m_stock.box(mb);
            const QVector3D zero = m_stock.originPoint(mb);
            if (!m_mesh.empty()) {
                pg.picture = sheet::millPicture(m_mesh, sb, zero, false, 1000);
                pg.picture2 = sheet::millPicture(m_mesh, sb, zero, true, 900);
                pg.caption = QStringLiteral("Kesik çizgi: kütük");
                pg.caption2 = QStringLiteral("Üstten, G%1 sıfırı").arg(st.wcs);
            }
            const QVector3D ss = sb.size(), ps = mb.size();
            QPointF cc;
            double cr = 0;
            pg.info.push_back({QStringLiteral("Kütük"), m_stock.cylinder(mb, cc, cr) ? QStringLiteral("Ø%1 × %2 mm").arg(mm(2 * cr), mm(ss.z()))
                                                                                    : QStringLiteral("%1 × %2 × %3").arg(mm(ss.x()), mm(ss.y()), mm(ss.z()))});
            pg.info.push_back({QStringLiteral("Parça"), QStringLiteral("%1 × %2 × %3").arg(mm(ps.x()), mm(ps.y()), mm(ps.z()))});
            pg.info.push_back({QStringLiteral("Malzeme"), materialNames().value(int(m_material)).section(QStringLiteral(" ("), 0, 0)});
            const QStringList z = zeroText(sb, mb, zero).split(QLatin1Char('\n'));
            for (int a = 0; a < z.size(); ++a) pg.info.push_back({a ? QString() : QStringLiteral("Sıfır G%1").arg(st.wcs), z[a]});
            machine::Fixture f = st.fixture;
            const machine::MillMachine mm0 = machine::buildMill(sb, f);
            const QString hold = f.hidden ? QStringLiteral("Belirtilmedi (mengene kapalı)") : f.kind == machine::Fixture::None ? QStringLiteral("Mıknatıs / vakum") : mm0.vise ? (f.name.isEmpty() ? QStringLiteral("Mengene") : f.name) : QStringLiteral("Pabuç");
            pg.info.push_back({QStringLiteral("Bağlama"), hold});
            if (st.layout.parts() > 1) pg.info.push_back({QStringLiteral("Tablada"), st.layout.kind == PartLayout::Grid ? QStringLiteral("%1 parça (%2 x %3)").arg(st.layout.parts()).arg(st.layout.nx).arg(st.layout.ny) : QStringLiteral("%1 parça").arg(st.layout.parts())});
            if (mm0.vise && f.kind != machine::Fixture::None) {
                pg.info.push_back({QStringLiteral("Tutma boyu"), mm(f.gripFor(sb)) + QStringLiteral(" mm")});
                pg.info.push_back({QStringLiteral("Çeneden dışarı"), mm(ss.z() - f.gripFor(sb)) + QStringLiteral(" mm")});
            }
            if (f.kind != machine::Fixture::Auto && !f.hidden) pg.warnings << machine::fixtureIssues(sb, f);
        }
        std::vector<const Operation *> list;
        std::set<int> seen;
        std::map<int, double> deepest;
        for (const Operation &o : m_ops) {
            list.push_back(&o);
            const double sec = o.dirty ? 0 : estimateSeconds(o.path, o.p, m_machine);
            pg.ops.push_back({o.name, QStringLiteral("T%1").arg(o.p.toolNumber), QStringLiteral("S%1").arg(o.p.rpm), QStringLiteral("F%1").arg(mm(o.p.feed)),
                              o.dirty ? QStringLiteral("hesaplanmadı") : formatDuration(sec)});
            for (const QString &w : o.warnings) pg.warnings << QStringLiteral("%1: %2").arg(o.name, w);
            if (!seen.insert(o.p.toolNumber).second) continue;
            const Tool *t = m_tools.find(o.p.toolNumber);
            sheet::ToolLine tl;
            tl.t = QStringLiteral("T%1").arg(o.p.toolNumber);
            tl.name = t ? (t->name.isEmpty() ? toolTypeName(t->type) : t->name) : QStringLiteral("programda yok");
            if (t) {
                tl.detail = QStringLiteral("Ø%1").arg(mm(t->diameter, 2)) + (t->cornerRadius > 0 ? QStringLiteral(" R%1").arg(mm(t->cornerRadius, 2)) : QString()) +
                            QStringLiteral(" · H%1").arg(t->hOffset());
                tl.stick = mm(t->stickout) + QStringLiteral(" mm");
            }
            pg.tools.push_back(tl);
        }
        if (!list.empty()) pg.total = QStringLiteral("Toplam süre: %1").arg(formatDuration(estimateProgramSeconds(list, m_machine) + extraPartSeconds(false)));
        s.pages.push_back(std::move(pg));
    }
    swapSetupData(back);
    return s;
}

void MainWindow::setupSheetDialog() {
    if (!modelBounds().valid) {
        QMessageBox::information(this, QStringLiteral("Tezgah başı kağıdı"), QStringLiteral("Önce bir parça açın."));
        return;
    }
    const sheet::Sheet s = buildSheet();
    const QString dir = m_projectPath.isEmpty() ? QString() : QFileInfo(m_projectPath).absolutePath() + QLatin1Char('/');
    sheet::Dialog d(s, dir + (s.part.isEmpty() ? QStringLiteral("parca") : s.part) + QStringLiteral(" - tezgah kagidi.pdf"), this);
    d.exec();
}

// ============================================================================================
// Takım ömrü, maliyet, NC karşılaştırma
// ============================================================================================
std::vector<toollife::Use> MainWindow::toolUses(QString *note) const {
    std::vector<toollife::Use> out;
    int dirty = 0;
    for (int i = 0; i < int(m_setups.size()); ++i)
        for (const Operation &op : i == m_setup ? m_ops : m_setups[size_t(i)].ops) {
            const Tool *t = m_tools.find(op.p.toolNumber);
            if (!t) continue;
            dirty += op.dirty;
            out.push_back({QStringLiteral("freze|") + opmem::toolKey(*t), QStringLiteral("T%1").arg(op.p.toolNumber), t->name.isEmpty() ? toolTypeName(t->type) + QStringLiteral(" Ø%1").arg(mm(t->diameter, 2)) : t->name,
                           op.dirty ? 0 : cuttingMinutes(op.path, op.p)});
        }
    if (note && dirty) *note = QStringLiteral("%1 işlem hesaplanmadı, süresi sayılmıyor.").arg(dirty);
    return out;
}

int MainWindow::partsPerCycle() const {
    int n = 1;
    for (const MillSetup &s : m_setups) n = std::max(n, s.layout.parts());
    return n;
}

void MainWindow::toolLifeDialog() {
    QString note;
    std::vector<toollife::Use> uses = toolUses(&note);
    ToolLifeDialog d(std::move(uses), note, this);
    d.exec();
}

cost::Job MainWindow::costJob() {
    cost::Job j;
    j.module = QStringLiteral("freze");
    j.part = m_mesh.empty() ? m_drawing.name : m_mesh.name;
    if (const QString b = QFileInfo(j.part).completeBaseName(); !b.isEmpty()) j.part = b;
    int dirty = 0;
    for (int i = 0; i < int(m_setups.size()); ++i) {
        std::vector<const Operation *> list;
        double ops = 0;
        for (const Operation &op : i == m_setup ? m_ops : m_setups[size_t(i)].ops) {
            if (op.dirty) { ++dirty; continue; }
            list.push_back(&op);
            ops += estimateSeconds(op.path, op.p, m_machine);
        }
        if (list.empty()) continue;
        // Çoklu parça: takım değişimi parçalara bölünür
        const int n = m_setups[size_t(i)].layout.parts();
        j.cycleMin += (ops + (estimateProgramSeconds(list, m_machine) - ops) / n) / 60;
    }
    j.cycleNote = dirty ? QStringLiteral("⚠ %1 işlem hesaplanmadı, süre eksik.").arg(dirty) : j.cycleMin > 0 ? (std::abs(m_machine.timeFactor - 1) > 0.004 ? QStringLiteral("Tahmin, tezgahta ölçülen sürelere göre düzeltildi.") : QStringLiteral("Tahmin. Tezgahta ölçtüyseniz onu yazın.")) : QStringLiteral("Hesaplı işlem yok, süreyi yazın.");
    j.materials = materialNames();
    for (int i = 0; i < j.materials.size(); ++i) j.densities.push_back(cost::millDensity(i));
    j.material = int(m_material);
    const Bounds mb = modelBounds();
    if (mb.valid) {
        const Bounds sb = m_stock.box(mb);
        const QVector3D s = sb.size();
        QPointF c;
        double r = 0;
        if (m_stock.cylinder(mb, c, r)) {
            const double in = context().stockInnerR;
            j.volumeCm3 = 3.14159265358979 * (r * r - in * in) * s.z() / 1000;
            j.stockText = QStringLiteral("Ø%1%2 × %3 mm").arg(mm(2 * r), in > 0 ? QStringLiteral(" / Ø%1").arg(mm(2 * in)) : QString(), mm(s.z()));
        } else {
            j.volumeCm3 = double(s.x()) * s.y() * s.z() / 1000;
            j.stockText = QStringLiteral("%1 × %2 × %3 mm").arg(mm(s.x()), mm(s.y()), mm(s.z()));
        }
        if (!m_mesh.empty()) j.picture = thumb::part(m_mesh, mb, -60, 34, 900).image;
    }
    j.toolPerPart = std::round(toollife::costPerPart(toolUses()) * 100) / 100;
    if (!m_projectPath.isEmpty()) j.path = QFileInfo(m_projectPath).absolutePath() + QLatin1Char('/');
    return j;
}

void MainWindow::applyCycleSettings() {
    const cycle::Settings s = cycle::load(QStringLiteral("freze"));
    m_machine.rapidXY = s.rapidXY;
    m_machine.rapidZ = s.rapidZ;
    m_machine.accel = s.accel;
    m_machine.toolChangeSec = s.toolChange;
    m_machine.timeFactor = s.factor();
}

void MainWindow::cycleDialog() {
    // Yalnız etkin bağlama: ölçülen süre de tek bağlamanın programıdır
    auto estimate = [this](const cycle::Settings &s) {
        MachineLimits m = m_machine;
        m.rapidXY = s.rapidXY;
        m.rapidZ = s.rapidZ;
        m.accel = s.accel;
        m.toolChangeSec = s.toolChange;
        m.timeFactor = 1;
        cycle::Estimate e;
        std::vector<const Operation *> list;
        for (const Operation &op : m_ops)
            if (!op.dirty) list.push_back(&op);
        const int n = m_setups[size_t(m_setup)].layout.parts();
        for (const Operation *op : list) e.cut += estimateSeconds(op->path, op->p, m) * n;
        double one = 0;
        for (const Operation *op : list) one += estimateSeconds(op->path, op->p, m);
        e.change = estimateProgramSeconds(list, m) - one;
        return e;
    };
    QString name = m_mesh.empty() ? m_drawing.name : m_mesh.name;
    if (const QString b = QFileInfo(name).completeBaseName(); !b.isEmpty()) name = b;
    if (m_setups.size() > 1) name += QStringLiteral(" (%1)").arg(m_setups[size_t(m_setup)].name);
    cycle::Dialog d(QStringLiteral("freze"), m_ops.empty() ? QString() : name, estimate, this);
    if (d.exec() != QDialog::Accepted) return;
    applyCycleSettings();
    refreshTree();
    updateInfo();
}

void MainWindow::costDialog() {
    cost::Dialog d(costJob(), this);
    d.exec();
}

void MainWindow::compareDialog() {
    const QString base = m_mesh.empty() ? (m_drawing.empty() ? QStringLiteral("program") : m_drawing.name) : m_mesh.name;
    QString code;
    QStringList warnings;
    bool ready = false;
    for (int i = 0; i < int(m_setups.size()); ++i)
        for (const Operation &op : i == m_setup ? m_ops : m_setups[size_t(i)].ops) ready = ready || !op.dirty;
    if (ready) generateGcode(code, warnings, base);
    auto *d = new NcCompareDialog(code, base + QStringLiteral(" (projedeki kod)"), this);
    d->setAttribute(Qt::WA_DeleteOnClose);
    d->show();
}

// ============================================================================================
void MainWindow::extrasSelfTest(int &failures) {
    auto check = [&failures](bool ok, const char *what) {
        if (ok) return;
        ++failures;
        fprintf(stderr, "SELFTEST şablon / kağıt: %s\n", what);
    };
    auto view = [&failures](QDialog &d, const QString &shot) {
        d.show();
        for (int q = 0; q < 5; ++q) QCoreApplication::processEvents();
        dialogcheck::shoot(&d, shot);
        for (const QString &b : dialogcheck::clipped(&d)) {
            ++failures;
            fprintf(stderr, "SELFTEST kesik: %s\n", qPrintable(b));
        }
    };
    QTemporaryDir tmp;  // kullanıcının dosyalarına dokunulmaz
    const QByteArray old = qgetenv("FURCAM_DATA_DIR");
    qputenv("FURCAM_DATA_DIR", tmp.path().toUtf8());
    opmem::reload();
    const bool quiet = m_quiet;
    m_quiet = true;

    loadTestPart(3);
    m_ops.clear();
    addFeatureDemo();
    m_quiet = true;
    const size_t n = m_ops.size();
    check(n >= 3, "örnek işlemler");
    // Kesme değeri: sakla, aynı takımla yeni işlemde gelsin, başka malzemede gelmesin
    {
        Operation &o = m_ops[0];
        const Tool *t = m_tools.find(o.p.toolNumber);
        o.p.rpm = 2345;
        o.p.feed = 1111;
        o.p.plungeFeed = 222;
        rememberOpCut(0);
        opmem::reload();
        bool mine = false;
        const CuttingData c = opmem::suggest(*t, m_material, m_maxRpm, o.type, &mine);
        check(mine && c.rpm == 2345 && c.feed == 1111 && c.plungeFeed == 222, "saklı kesme değeri gelmedi");
        const auto other = m_material == MaterialGroup::Aluminium ? MaterialGroup::Copper : MaterialGroup::Aluminium;
        opmem::suggest(*t, other, m_maxRpm, o.type, &mine);
        check(!mine, "başka malzemede saklı değer geldi");
        Operation fresh;
        fresh.type = o.type;
        fresh.p = defaultParams(o.type, context());
        fresh.p.toolNumber = t->number;
        std::unique_ptr<OpDialogBase> d(createOpDialog(fresh, context(), m_material, m_maxRpm, this));
        d->show();
        for (int q = 0; q < 5; ++q) QCoreApplication::processEvents();
        dialogcheck::shoot(d.get(), QStringLiteral("kesme-yildiz"));
        const Operation r = d->result();
        check(r.p.rpm == 2345 && r.p.feed == 1111, "pencerede saklı değer yok");
        CutListDialog cl(QStringLiteral("freze"), materialNames(), useName, [](int) { return true; }, this);
        view(cl, QStringLiteral("kesme-degerlerim"));
        cl.accept();
        check(opmem::cuts().size() == 1 && opmem::cuts()[0].rpm == 2345 && opmem::cuts()[0].feed == 1111, "liste değeri bozdu");
        dialogUndoTest(failures);
        computeOp(o);
    }
    // Şablon: aynı parçaya uygulanınca aynı NC, başka parçada unsurlar yeniden eşleşir
    {
        std::vector<const Operation *> ops;
        std::vector<TemplateSaveDialog::Row> rows;
        for (const Operation &o : m_ops) {
            ops.push_back(&o);
            rows.push_back({o.name, QStringLiteral("T%1").arg(o.p.toolNumber), QStringLiteral("S%1 F%2").arg(o.p.rpm).arg(o.p.feed)});
        }
        TemplateSaveDialog sd(rows, {}, QStringLiteral("Cep + delikler"), this);
        view(sd, QStringLiteral("sablon-sakla"));
        const Bounds mb = modelBounds();
        check(opmem::saveTemplate(opmem::millTemplate(sd.name(), ops, m_tools, m_features, mb, m_stock.box(mb), m_material)), "şablon yazılamadı");
        const std::vector<Operation> first = m_ops;
        loadTestPart(3);
        m_ops.clear();
        m_tools = ToolLibrary();
        m_quiet = true;
        const QJsonObject tpl = opmem::templates(QStringLiteral("freze")).at(0);
        TemplateApplyDialog ad(QStringLiteral("freze"), materialNames(), int(m_material), usedTools(), [this](const QJsonObject &t) { return templatePreview(t); }, QString(), this);
        view(ad, QStringLiteral("sablon-uygula"));
        check(ad.selected().size() == n, "aynı parçada eşleşmeyen işlem");
        check(applyTemplate(tpl, ad.selected(), ad.numbers(), false) == int(n), "şablon uygulanmadı");
        bool same = m_ops.size() == first.size();
        for (size_t i = 0; same && i < n; ++i)
            same = m_ops[i].p.features == first[i].p.features && m_ops[i].p.rpm == first[i].p.rpm && m_ops[i].path.moves.size() == first[i].path.moves.size() && !m_ops[i].dirty;
        check(same, "aynı parçada takım yolu farklı");
        undo();
        check(m_ops.empty() && m_tools.tools.empty(), "şablon tek adımda geri alınmadı");
        redo();
        check(m_ops.size() == n, "şablon yinelenmedi");
        // Dolu T numarası: başka takım varsa yeni numara önerilir
        const int busy = first[0].p.toolNumber;
        m_ops.clear();
        m_tools = ToolLibrary();
        Tool other;
        other.number = busy;
        other.name = QStringLiteral("Başka takım");
        other.diameter = 33;
        m_tools.tools.push_back(other);
        m_activeTool = busy;
        const auto pv = templatePreview(tpl);
        for (const auto &r : pv.tools) check(r.given != busy, "dolu T numarası verildi");
        std::map<int, int> nums;
        for (const auto &r : pv.tools) nums[r.number] = r.given;
        applyTemplate(tpl, {0}, nums, false);
        check(m_ops.size() == 1 && m_ops[0].p.toolNumber == nums[busy] && m_tools.find(busy)->diameter == 33, "T eşlemesi");
        m_activeTool = 0;
        for (int part : {0, 1}) {  // farklı parçalar: çökmemeli, uymayanlar işaretsiz kalmalı
            loadTestPart(part);
            m_ops.clear();
            m_quiet = true;
            const auto p2 = templatePreview(tpl);
            std::vector<int> sel;
            std::map<int, int> num2;
            for (int i = 0; i < int(p2.rows.size()); ++i) {
                check(p2.rows[size_t(i)].ok || !p2.rows[size_t(i)].note.isEmpty(), "uymayan işlemde açıklama yok");
                if (p2.rows[size_t(i)].ok) sel.push_back(i);
            }
            for (const auto &r : p2.tools) num2[r.number] = r.given;
            check(applyTemplate(tpl, sel, num2, true) == int(sel.size()), "başka parçada uygulama");
        }
    }
    // Yolu Düzelt: paso sil + böl + kırp, geri al, yeniden hesapta aynı düzeltme
    {
        loadTestPart(3);
        m_ops.clear();
        m_tools = ToolLibrary();
        addFeatureDemo();
        int k = -1;
        for (int i = 0; i < int(m_ops.size()) && k < 0; ++i)
            if (pathedit::blocked(m_ops[size_t(i)]).isEmpty() && pathedit::passes(m_ops[size_t(i)].path).size() > 3) k = i;
        check(k >= 0, "düzeltilecek yol yok");
        if (k >= 0) {
            const size_t was = pathedit::passes(m_ops[size_t(k)].path).size(), moves = m_ops[size_t(k)].path.moves.size();
            editPath(k);
            check(m_pathEdit != nullptr, "yolu düzelt açılmadı");
            if (m_pathEdit) {
                // Yola tıklama: ikinci pasonun ortasına üstten bakan ışın
                const pathedit::Pass p = pathedit::passes(m_pathEdit->path())[1];
                const QVector3D q = m_pathEdit->path().moves[(p.from + p.to) / 2].p;
                m_pathEdit->clicked(q + QVector3D(0, 0, 300), QVector3D(0, 0, -1), 0.05, false);
                QCoreApplication::processEvents();
                const std::vector<char> hot = m_pathEdit->selectedMoves();
                check(std::count(hot.begin(), hot.end(), 1) > 0, "tıklayınca paso seçilmedi");
                m_pathEdit->selectPasses({1});
                dialogcheck::shoot(m_pathEdit, QStringLiteral("yolu-duzelt"));
                for (const QString &b : dialogcheck::clipped(m_pathEdit)) check(false, qPrintable(QStringLiteral("yolu düzelt: ") + b));
                const size_t passes = pathedit::passes(m_pathEdit->path()).size();
                for (const QString &b : dialogundo::checkAction(m_pathEdit, QStringLiteral("paso silme"), [this] {
                         m_pathEdit->selectPasses({1});
                         m_pathEdit->findChild<QPushButton *>(QStringLiteral("deletePass"))->click();
                     }))
                    check(false, qPrintable(b));
                redo();  // ana penceredeki tuş da açık olan yolu düzeltir
                check(pathedit::passes(m_pathEdit->path()).size() == passes - 1, "yolu düzelt: ana pencereden yinele");
                undo();
                check(pathedit::passes(m_pathEdit->path()).size() == passes, "yolu düzelt: ana pencereden geri al");
                m_pathEdit->selectPasses({1});
                m_pathEdit->findChild<QPushButton *>(QStringLiteral("deletePass"))->click();
                m_pathEdit->accept();
                QCoreApplication::processEvents();
            }
            check(!m_pathEdit && pathedit::passes(m_ops[size_t(k)].path).size() == was - 1, "paso silinmedi");
            const QByteArray edited = pathedit::key(m_ops[size_t(k)].path);
            check(computeOp(m_ops[size_t(k)]) && pathedit::key(m_ops[size_t(k)].path) == edited, "yeniden hesapta düzeltme kayboldu");
            undo();
            check(m_ops[size_t(k)].path.moves.size() == moves && m_ops[size_t(k)].p.pathEdits.isEmpty(), "düzeltme geri alınmadı");
        }
    }
    // Tezgah başı kağıdı: iki bağlama iki sayfa, PDF yazılır
    {
        loadTestPart(3);
        m_ops.clear();
        m_tools = ToolLibrary();
        addFeatureDemo();
        m_quiet = true;
        setupDemo();
        const size_t active = m_ops.size();
        sheet::Sheet s = buildSheet();
        check(m_setup == 1 && m_ops.size() == active, "kağıt etkin bağlamayı değiştirdi");
        check(s.pages.size() == 2 && s.pages[0].ops.size() == n && !s.pages[0].tools.empty() && !s.pages[1].picture.isNull(), "kağıt içeriği");
        const QString pdf = tmp.filePath(QStringLiteral("kağıt.pdf"));
        check(sheet::writePdf(s, pdf) && QFileInfo(pdf).size() > 20000, "PDF yazılamadı");
        if (const QString dir = qEnvironmentVariable("FURCAM_DLGSHOT"); !dir.isEmpty()) {
            QFile::remove(dir + QStringLiteral("/freze-kagit.pdf"));
            QFile::copy(pdf, dir + QStringLiteral("/freze-kagit.pdf"));
        }
        sheet::Dialog d(s, QString(), this);
        view(d, QStringLiteral("tezgah-kagidi"));
        // Uzun liste devam sayfasına taşar, satır kaybolmaz
        for (int i = 0; i < 70; ++i) s.pages[0].ops.push_back(s.pages[0].ops[0]);
        check(sheet::pageCount(s) >= 4, "uzun liste taşmadı");
        resetSetups();
    }

    // Takım ömrü, maliyet ve teklif, NC karşılaştırma pencereleri
    {
        const std::vector<toollife::Use> uses = toollife::merged(toolUses());
        check(!uses.empty() && uses[0].minutes > 0, "takım kesme süresi yok");
        for (size_t i = 0; i < uses.size(); ++i) {
            toollife::Record r = toollife::find(uses[i].key);
            r.tool = uses[i].tool;
            r.limit = i % 3 == 2 ? 0 : 60 + 30 * double(i);
            r.price = i % 3 == 2 ? 0 : 850;
            r.used = r.limit * (i == 0 ? 0.99 : i == 1 ? 0.83 : 0.35);
            toollife::put(r);
        }
        ToolLifeDialog tl(uses, QString(), this);
        tl.addParts(1);
        check(toollife::canUndo() && !toollife::warnings(uses).isEmpty(), "takım ömrü uyarısı gelmedi");
        view(tl, QStringLiteral("takim-omru"));
        {
            QFile rates(opmem::dataFile(QStringLiteral("maliyet.json")));  // saklanan ücretler
            check(rates.open(QIODevice::WriteOnly), "ücret dosyası yazılamadı");
            rates.write(QStringLiteral("{\"freze\":{\"saat\":1200,\"hazirlik\":90,\"baglama\":4,\"kar\":25},\"kilo\":{\"%1\":95},\"firma\":{\"ad\":\"Örnek Kalıp\",\"iletisim\":\"Adres, telefon\"}}").arg(materialNames().value(int(m_material))).toUtf8());
        }
        cost::Job j = costJob();
        check(j.cycleMin > 0 && j.volumeCm3 > 0 && j.toolPerPart > 0 && !j.picture.isNull(), "maliyet bilgisi eksik");
        cost::Dialog cd(j, this);
        check(std::abs(cd.input().hourRate - 1200) < 1e-9 && std::abs(cd.input().kgPrice - 95) < 1e-9 && cd.input().kg > 0, "saklanan ücretler gelmedi");
        view(cd, QStringLiteral("maliyet"));
        cd.showQuote();
        view(cd, QStringLiteral("teklif"));
        const QString pdf = tmp.filePath(QStringLiteral("teklif.pdf"));
        check(cost::writeQuote(cd.quote(), pdf) && QFileInfo(pdf).size() > 10000, "teklif PDF yazılamadı");
        QString code;
        QStringList w;
        check(generateGcode(code, w, QStringLiteral("PARCA")), "karşılaştırma için NC yok");
        NcCompareDialog nd(code, QStringLiteral("PARCA (projedeki kod)"), this);
        QStringList older = code.split(QLatin1Char('\n'));
        for (int i = 20; i < older.size(); i += 37) older[i].replace(QStringLiteral("X"), QStringLiteral("X1"));
        older.removeAt(30);
        nd.setText(0, older.join(QLatin1Char('\n')), QStringLiteral("eski.nc"));
        check(!nd.view()->result().same() && nd.view()->result().added >= 1, "NC farkı bulunmadı");
        view(nd, QStringLiteral("nc-karsilastir"));
        // Program başı ve sonu: hatalı satır saklanamaz, düzeltilen satır koda girer
        PostTemplateDialog pd(m_postTpl, [this](const PostTemplate &t) { return postPreview(t); }, this);
        pd.select(PostTemplate::Change);
        pd.setText(QStringLiteral("G91\nT{T} M06"));
        check(!pd.findChild<QPushButton *>(QStringLiteral("ok"))->isEnabled(), "G91 açık kalan takım değişimi kabul edildi");
        view(pd, QStringLiteral("program-basi-hata"));
        pd.setText(QStringLiteral("G90 G94 G17\nT{T} M06 ({TAKIM} D{CAP})\nG{SIFIR}\nT{SONRAKI}\nM51 (HAVA)\nG49"));
        check(pd.findChild<QPushButton *>(QStringLiteral("ok"))->isEnabled(), "geçerli takım değişimi reddedildi");
        view(pd, QStringLiteral("program-basi"));
        const PostTemplate was2 = m_postTpl;
        m_postTpl = pd.value();
        check(generateGcode(code, w, QStringLiteral("PARCA")) && code.contains(QStringLiteral("\nM51 (HAVA)\n")), "yeni satır koda girmedi");
        m_postTpl = was2;
        // İş arşivi: kaydet, bul, değiştir, eski kaydı geri aç
        archive::setRoot(tmp.filePath(QStringLiteral("arşiv")));
        const archive::Hooks hooks = archiveHooks();
        const QString opName = m_ops[0].name;
        for (const auto &[customer, part, rev] : {std::tuple{"Örnek Kalıp", "KP-1042", "A"}, {"Deneme Makina", "FL-7 flanş", "2"}, {"Örnek Kalıp", "KP-1042", "A"}}) {
            archive::SaveDialog ad(hooks, this);
            ad.fill({QString::fromUtf8(customer), QString::fromUtf8(part), QString::fromUtf8(rev), QString(), QString(), QString()});
            view(ad, QStringLiteral("arsive-kaydet"));
            archive::Save s;
            QString err;
            check(ad.run(&s, &err), "arşive kaydedilmedi");
            check(s.files.size() == 2 && !s.picture.isEmpty(), "arşivde NC, kağıt ya da resim yok");
            if (QString::fromUtf8(part).startsWith(QStringLiteral("FL"))) m_ops[0].name = QStringLiteral("değişti");
        }
        {
            archive::BrowseDialog bd(hooks, this);
            check(bd.count() == 2, "arşiv listesi");
            view(bd, QStringLiteral("is-arsivi"));
            bd.search(QStringLiteral("flanş"));
            check(bd.count() == 1 && bd.openCurrent() && !m_ops.empty() && m_ops[0].name == opName && m_projectPath.isEmpty(), "arşivden açılan iş");
        }
        QSettings().remove(QStringLiteral("arsiv/klasor"));
        // Hata bildirimi
        bugreport::Dialog rd({QStringLiteral("FurCam Freze"), QStringLiteral("fcam"), m_guard->hooks().writer(), grab(), QString()}, this);
        view(rd, QStringLiteral("hata-bildir"));
        const QByteArray zip = rd.data();
        for (const char *n : {"aciklama.txt", "bilgi.txt", "oturum.log", "ekran.png", "proje.fcam"}) check(zip.contains(n), "hata bildiriminde dosya eksik");
        // Tezgah denemeleri: işaret saklanır, program görünür
        {
            trial::Machine tm;
            trial::Dialog td(trial::Program::Mill, tm, this);
            td.select(QStringLiteral("dort-eksen"));
            td.mark(trial::State::Problem);
            td.select(QStringLiteral("coklu-g541"));
            td.mark(trial::State::Works);
            td.select(QStringLiteral("coklu-g52"));
            check(td.text().contains(QStringLiteral("M98 H8001")) && trial::result(QStringLiteral("coklu-g541")).state == trial::State::Works, "tezgah denemesi");
            view(td, QStringLiteral("denemeler-freze"));
            trial::Dialog ld(trial::Program::Lathe, tm, this), wd(trial::Program::Wire, tm, this);
            ld.select(QStringLiteral("kutupsal"));
            view(ld, QStringLiteral("denemeler-torna"));
            view(wd, QStringLiteral("denemeler-tel"));
            for (const char *id : {"dort-eksen", "coklu-g541"}) trial::setResult(QString::fromLatin1(id), {});
        }
        // Kılavuz: konular, resimler, bağlantılar, arama, örnek iş
        const auto &tp = guide::topics();
        check(tp.size() >= 30, "kılavuz konuları okunmadı");
        for (const guide::Topic &t : tp) {
            const QString h = guide::html(t);
            check(!h.contains(QRegularExpression(QStringLiteral("\\{[a-z0-9-]+\\}|\\*\\*"))), "kılavuzda kopuk bağlantı");
            for (auto it = QRegularExpression(QStringLiteral("src='(.+?)'")).globalMatch(h); it.hasNext();) check(QFile::exists(it.next().captured(1)), "kılavuz resmi yok");
        }
        {
            guide::Dialog gd(QLatin1Char('F'), [] {}, this);
            for (int p = 0; p <= 6; ++p) gd.showPage(p), check(!gd.current().isEmpty(), "adımın kılavuz sayfası yok");
            gd.showPage(4);
            check(gd.current() == QLatin1String("simulasyon"), "simülasyon sayfası");
            view(gd, QStringLiteral("kilavuz"));
            gd.search(QStringLiteral("ARTIK"));
            check(gd.current() == QLatin1String("kaba"), "kılavuz araması");
            gd.search(QStringLiteral("musteri degisiklik"));
            check(gd.current() == QLatin1String("yenile"), "aksansız arama");
            view(gd, QStringLiteral("kilavuz-ara"));
            gd.search(QStringLiteral("zzz"));
            check(gd.listed() == 0, "boş arama");
            check(!gd.showTopic(QStringLiteral("islem-t")), "başka programın konusu");
            guide::Dialog td(QLatin1Char('T'), [] {}, this), wd(QLatin1Char('W'), [] {}, this);
            for (int p = 0; p <= 5; ++p) td.showPage(p), check(td.current().endsWith(QLatin1String("-t")), "torna kılavuz sayfası");
            for (int p = 0; p <= 4; ++p) wd.showPage(p), check(wd.current().endsWith(QLatin1String("-w")), "tel kılavuz sayfası");
        }
        // Tezgah süresi: ölçüm tahmini düzeltir
        const cycle::Settings keep = cycle::load(QStringLiteral("freze"));
        const double raw = cuttingMinutes(m_ops[0].path, m_ops[0].p), was = estimateSeconds(m_ops[0].path, m_ops[0].p, m_machine);
        check(raw > 0 && was > 0, "süre tahmini yok");
        cycle::Dialog sd(QStringLiteral("freze"), QStringLiteral("Kalıp Plakası"), [](const cycle::Settings &s) { return cycle::Estimate{600, 4 * s.toolChange}; }, this);
        for (const char *t : {"16:24", "15:24", "abc", "14:54"}) {
            sd.findChild<QLineEdit *>(QStringLiteral("olculen"))->setText(QString::fromLatin1(t));
            sd.findChild<QPushButton *>(QStringLiteral("olcumEkle"))->click();
        }
        check(sd.settings().list.size() == 1 && std::abs(sd.settings().factor() - 1.45) < 0.001, "aynı programın ölçümü yenilenmedi");
        view(sd, QStringLiteral("tezgah-suresi"));
        cycle::save(QStringLiteral("freze"), sd.settings());
        applyCycleSettings();
        check(std::abs(estimateSeconds(m_ops[0].path, m_ops[0].p, m_machine) / was - 1.45 / keep.factor()) < 0.01, "ölçüm tahmini düzeltmedi");
        cycle::save(QStringLiteral("freze"), keep);
        applyCycleSettings();
    }
    m_ops.clear();
    clearUndo();
    m_quiet = quiet;
    if (old.isEmpty()) qunsetenv("FURCAM_DATA_DIR");
    else qputenv("FURCAM_DATA_DIR", old);
    opmem::reload();
}

// ============================================================================================
// Yolu Düzelt
// ============================================================================================
void MainWindow::editPath(int index) {
    if (m_pathEdit) {
        m_pathEdit->raise();
        return;
    }
    const int idx = index >= 0 ? index : m_selectedOp;
    if (idx < 0 || idx >= int(m_ops.size())) {
        statusBar()->showMessage(QStringLiteral("Önce işlem ağacından bir işlem seçin."), 4000);
        return;
    }
    const QString why = pathedit::blocked(m_ops[size_t(idx)]);
    if (!why.isEmpty()) {
        if (!m_quiet) QMessageBox::information(this, QStringLiteral("Yolu Düzelt"), why);
        return;
    }
    if (m_showingSim) onShowModel();
    const Bounds mb = modelBounds(), sb = m_stock.box(mb);
    const Operation start = m_ops[size_t(idx)];
    auto raw = [this, start](Toolpath &tp) {
        Operation o = start;
        o.p.pathEdits.clear();
        if (!computeOp(o)) return false;
        tp = o.path;
        return true;
    };
    const Tool *tool = m_tools.find(start.p.toolNumber);
    m_selectedOp = m_pathEditOp = idx;
    m_pathEdit = new PathEditDialog(start, tool ? tool->diameter : 10.0, sb.max.z(), m_stock.originPoint(mb), sb, raw, this);
    m_viewer->setRayPick(true);
    connect(m_viewer, &Viewer::rayPicked, m_pathEdit, &PathEditDialog::clicked);
    connect(m_pathEdit, &PathEditDialog::changed, this, [this] { refreshOverlay(); });
    const QByteArray key = pathedit::key(start.path);
    connect(m_pathEdit, &QDialog::finished, this, [this, idx, key](int r) {
        PathEditDialog *d = m_pathEdit;
        m_pathEdit = nullptr;
        m_pathEditOp = -1;
        updateUndoActions();
        m_viewer->setRayPick(false);
        // Pencere açıkken işlem değiştiyse düzeltme başka yola yazılmaz
        const bool same = idx < int(m_ops.size()) && pathedit::key(m_ops[size_t(idx)].path) == key;
        if (r == QDialog::Accepted && !same) statusBar()->showMessage(QStringLiteral("İşlem bu arada değişti, düzeltme uygulanmadı."), 8000);
        if (r == QDialog::Accepted && same && d->edits() != m_ops[size_t(idx)].p.pathEdits) {
            Operation &op = m_ops[size_t(idx)];
            pushUndo(QStringLiteral("\"%1\" yolu düzeltildi").arg(op.name));
            op.path = d->path();
            op.p.pathEdits = d->edits();
            op.path.notes.erase(std::remove_if(op.path.notes.begin(), op.path.notes.end(), [](const QString &n) { return n.startsWith(QStringLiteral("Yol elle duzeltildi")); }), op.path.notes.end());
            const size_t n = pathedit::fromText(op.p.pathEdits).size();
            if (n) op.path.notes << QStringLiteral("Yol elle duzeltildi: %1 adim").arg(n);
            simClose();
            statusBar()->showMessage(QStringLiteral("Yol düzeltildi. Kesmeden önce simülasyona bakın."), 8000);
        }
        refreshTree();
        refreshOverlay();
        updateInfo();
    });
    m_pathEdit->move(mapToGlobal(QPoint(width() - m_pathEdit->width() - 24, 170)));
    m_pathEdit->show();
    updateUndoActions();
    refreshOverlay();
}

// Belge görüntüsü: tutma köprülü 2D kontur (FURCAM_TABDEMO=1, 2: işlem penceresi)
// Yandan delikli mil (tanıtım ve sınama): Unsur Bul > Radyal delikler açıkken Unsur İşle
bool MainWindow::radialDemo() {
    m_quiet = true;
    const QString path = QDir::temp().filePath(QStringLiteral("furcam_radyal.step"));
    if (!cadimport::makeCAxisTestPart(path) || !openModel(path)) return false;
    QFile::remove(path);
    rotateSetup(1, 90, true, true);
    m_tools = ToolLibrary::defaults();
    m_featOpts = FeatureSearchOptions();
    m_featOpts.radialHoles = true;
    m_featOpts.openContour = false;
    recomputeFeatures();
    onAutoDrillHoles();
    int n = 0;
    for (const Operation &o : m_ops)
        if (o.type == OpType::Drilling && o.p.axis4Mode == 1 && o.p.featAtA && o.path.cycles.size() == 1) ++n;
    return n >= 1;
}

void MainWindow::tabDemo(bool dialog) {
    m_quiet = true;
    m_mesh = Mesh();
    m_ops.clear();
    m_tools = ToolLibrary::defaults();
    Drawing2D d;
    d.name = QStringLiteral("braket.dxf");
    Polyline2D p;
    p.closed = true;
    p.pts = {{0, 8}, {8, 0}, {112, 0}, {120, 8}, {120, 30}, {70, 40}, {50, 70}, {8, 70}, {0, 62}};
    d.items.push_back(p);
    m_drawing = d;
    m_stock.offsetXY = 15;
    m_stock.offsetTop = 0;
    m_stock.offsetBottom = -15;  // yalnız çizim: 20 mm varsayılan kalınlık yerine 5 mm sac
    Operation o;
    o.type = OpType::Contour2D;
    o.name = QStringLiteral("Dış kontur");
    o.p = defaultParams(OpType::Contour2D, context());
    for (const Tool &t : m_tools.tools)
        if (t.type == ToolType::FlatEndMill && std::abs(t.diameter - 10) < 0.01) o.p.toolNumber = t.number;
    o.p.geometry = {0};
    o.p.modelType = 1;
    o.p.zFromFeatures = false;
    o.p.topZ = 20;
    o.p.bottomZ = 14.8;
    o.p.stepDown = 1.5;
    o.p.tabCount = 4;
    o.p.tabWidth = 8;
    o.p.tabHeight = 2;
    m_ops.push_back(o);
    computeOp(m_ops[0]);
    m_selectedOp = 0;
    refreshTree();
    refreshOverlay();
    m_viewer->fitAll();
    if (dialog) onEditOperation(0);
}

// Belge görüntüsü: T kanal frezesiyle ters açı işlemi (FURCAM_UNDERCUT), düzeltme penceresi (FURCAM_PATHEDIT=<paso>)
void MainWindow::undercutDemo() {
    m_quiet = true;
    loadTestPart(int(TestPart::TSlotPlate));
    m_ops.clear();
    Tool t;
    t.number = 21;
    t.type = ToolType::TSlot;
    t.name = QStringLiteral("D16 T-kanal frezesi");
    t.diameter = 16;
    t.fluteLength = 6;
    t.smallDiameter = 5;
    t.shankDiameter = 12;
    t.stickout = 45;
    m_tools.tools.erase(std::remove_if(m_tools.tools.begin(), m_tools.tools.end(), [](const Tool &q) { return q.number == 21; }), m_tools.tools.end());
    m_tools.tools.push_back(t);
    m_activeTool = 21;
    Operation o;
    o.type = OpType::Undercut;
    o.name = QStringLiteral("T kanal");
    o.p = defaultParams(o.type, context());
    o.p.toolNumber = 21;
    o.p.stepDown = 5;
    computeOp(o);
    m_ops.push_back(o);
    m_selectedOp = 0;
    if (const QString dir = qEnvironmentVariable("FURCAM_DLGSHOT"); !dir.isEmpty())
        if (std::unique_ptr<OpDialogBase> d(createOpDialog(o, context(), m_material, m_maxRpm, this)); d) {
            d->show();
            for (int k = 0; k < 5; ++k) QCoreApplication::processEvents();
            dialogcheck::shoot(d.get(), QStringLiteral("ters-aci"));
        }
    refreshTree();
    refreshOverlay();
    updateInfo();
}
void MainWindow::pathEditDemo(int pass) {
    m_quiet = true;
    if (m_ops.size() > 4) editPath(3);
    if (m_pathEdit) m_pathEdit->selectPasses({pass, pass + 1});
}

// Takım deposu ve programdaki takımlar. Depo (m_depot) tüm programlar için ortaktır ve T numarası taşımaz;
// programdaki takımlar (m_tools) T numarasıyla yalnız bu işe aittir ve .fcam dosyasında saklanır.
#include "OpMemoryDialogs.h"
#include "OpMemoryMill.h"
#include "MainWindow.h"
#include "Backup.h"
#include "SafeFile.h"
#include "ToolEditDialog.h"
#include "ToolLibraryDialog.h"
#include "ToolNumberDialog.h"

#include <QTimer>
#include <QFileInfo>
#include <QFile>
#include <QDir>
#include <QCoreApplication>
#include <QMessageBox>
#include <QSettings>
#include <QStatusBar>
#include <algorithm>
#include <cmath>
#include <set>

namespace {
// T numarası dışında aynı mı (yalnız numara değiştiyse takım yolu yeniden hesaplanmaz)
bool sameTool(Tool a, const Tool &b) {
    a.number = b.number;
    a.offset = b.offset;
    return a.toJson() == b.toJson();
}

void putTool(ToolLibrary &lib, const Tool &t) {
    auto &v = lib.tools;
    v.erase(std::remove_if(v.begin(), v.end(), [&](const Tool &o) { return o.number == t.number; }), v.end());
    v.push_back(t);
    std::sort(v.begin(), v.end(), [](const Tool &a, const Tool &b) { return a.number < b.number; });
}
} // namespace

void MainWindow::loadDepot() {
    // Takım deposunu kullanıcı klasöründen yükle, yoksa varsayılanları kullan
    if (!m_depot.load(toolLibraryPath())) {
        m_depot = ToolLibrary::standard();
        if (QFileInfo::exists(toolLibraryPath())) {  // dosya var ama okunamıyor: bozulmuş. Kenara alınır, son sağlam yedek açılır
            const QString bad = toolLibraryPath() + QStringLiteral(".bozuk");
            QFile::remove(bad);
            QFile::rename(toolLibraryPath(), bad);
            QString day, why;
            const QByteArray b = backup::latestFile(QStringLiteral("takimlar.json"), &day);
            const bool back = !b.isEmpty() && safefile::write(toolLibraryPath(), b, &why) && m_depot.load(toolLibraryPath());
            const QString text = back ? QStringLiteral("Takım deposu dosyası bozulmuştu. %1 tarihli yedek geri yüklendi; o günden sonra eklediğin takımları kontrol et.").arg(day)
                                      : QStringLiteral("Takım deposu dosyası bozulmuş ve sağlam yedeği yok. Standart depo açıldı.\nBozuk dosya silinmedi: %1").arg(QDir::toNativeSeparators(bad));
            fprintf(stderr, "Depo: %s\n", qPrintable(text));
            if (!QCoreApplication::arguments().contains(QStringLiteral("--selftest")) && !QCoreApplication::arguments().contains(QStringLiteral("--shot")))
                QTimer::singleShot(500, this, [this, text] { QMessageBox::warning(this, QStringLiteral("Takım deposu"), text); });
        }
    }
    // Standart takım kataloğu bir kez eklenir (kullanıcının kendi takımları korunur, eksikler sona)
    QSettings st;
    if (st.value(QStringLiteral("tools/standardCatalog"), 0).toInt() >= 1) return;
    int added = 0;
    for (Tool t : ToolLibrary::standard().tools) {
        bool exists = false;
        for (const Tool &o : m_depot.tools) exists = exists || o.name == t.name;
        if (exists) continue;
        if (m_depot.find(t.number)) t.number = m_depot.nextFreeNumber();
        m_depot.tools.push_back(t);
        ++added;
    }
    if (added) m_depot.save(toolLibraryPath());
    st.setValue(QStringLiteral("tools/standardCatalog"), 1);
}

void MainWindow::onToolLibrary() {
    ToolLibraryDialog dlg(m_depot, this);
    dlg.setStoragePath(toolLibraryPath());  // her değişiklik hemen dosyaya yazılır
    dlg.setMachine(m_material, m_maxRpm, kAtcPockets);
    dlg.exec();
    if (dlg.modified()) m_depot = dlg.library();  // programdaki takımlar değişmez
}

std::map<int, QString> MainWindow::usedTools() const {
    std::map<int, QString> used;
    auto use = [&](int n) {
        if (const Tool *t = m_tools.find(n)) used[n] = t->name;
    };
    const auto all = [&](const std::vector<Operation> &ops) {
        for (const Operation &o : ops) {
            use(o.p.toolNumber);
            if (o.type == OpType::RestRough) use(o.p.refToolNumber);
        }
    };
    all(m_ops);
    for (const MillSetup &s : m_setups) all(s.ops);  // öbür bağlamalar aynı magazini kullanır
    use(m_activeTool);
    return used;
}

int MainWindow::pickDepotTool(QWidget *parent, ToolCategory category) {
    ToolLibraryDialog dlg(m_depot, parent, ToolLibraryDialog::Mode::Select, category);
    dlg.setMachine(m_material, m_maxRpm, kAtcPockets);
    dlg.setProgramTools(usedTools());
    dlg.setStoragePath(toolLibraryPath());
    const bool ok = dlg.exec() == QDialog::Accepted;
    if (dlg.modified()) m_depot = dlg.library();
    if (!ok) return 0;
    putTool(m_tools, dlg.programTool());
    return dlg.programTool().number;
}

void MainWindow::markToolChanges(const ToolLibrary &before) {
    auto changed = [&](int n) {
        const Tool *a = before.find(n), *b = m_tools.find(n);
        return a && b && !sameTool(*a, *b);
    };
    std::vector<std::vector<Operation> *> lists = {&m_ops};
    for (MillSetup &s : m_setups) lists.push_back(&s.ops);
    for (auto *list : lists)
      for (Operation &o : *list)
        if (changed(o.p.toolNumber) || (o.type == OpType::RestRough && changed(o.p.refToolNumber))) o.dirty = true;
}

void MainWindow::pickToolFromStore() {
    UndoState before = snapshot(QStringLiteral("Takım seçildi"));
    const int n = pickDepotTool(this, ToolCategory::Milling);
    if (n <= 0) return;
    markToolChanges(before.tools);
    commitUndo(std::move(before));
    m_activeTool = 0;
    setActiveTool(n);
}

void MainWindow::setOpTool(int index, int number, UndoState *before) {
    const Tool *t = m_tools.find(number);
    if (index < 0 || index >= static_cast<int>(m_ops.size()) || !t) return;
    Operation &op = m_ops[static_cast<size_t>(index)];
    if (op.p.toolNumber == number && !before) return;
    UndoState start = before ? std::move(*before) : snapshot(QString());
    start.label = QStringLiteral("\"%1\" takımı değişti").arg(op.name);
    op.p.toolNumber = number;
    const CuttingData c = opmem::suggest(*t, m_material, m_maxRpm, op.type);
    op.p.rpm = c.rpm;
    op.p.feed = std::round(c.feed);
    op.p.plungeFeed = c.plungeFeed;
    commitUndo(std::move(start));
    computeOp(op);
    m_activeTool = number;
    m_selectedOp = index;
    refreshTree();
    refreshOverlay();
    updateInfo();
}

void MainWindow::editProgramTool(int number) {
    const Tool *cur = m_tools.find(number);
    if (!cur) {
        QMessageBox::information(this, QStringLiteral("Takım"),
                                 QStringLiteral("T%1 bu programda yok. Takım Deposu'ndan takımı seçip T%1 verin.").arg(number));
        return;
    }
    std::map<int, QString> used = usedTools();
    used.erase(number);
    ToolEditDialog d(*cur, &m_depot, this, m_material, m_maxRpm, kAtcPockets);
    d.setProgramMode(used, number);
    if (d.exec() != QDialog::Accepted) return;
    changeProgramTool(number, d.tool());
}

void MainWindow::changeProgramTool(int number, Tool t) {
    UndoState before = snapshot(QStringLiteral("T%1 düzenlendi").arg(number));
    const Tool old = *m_tools.find(number);
    const int to = t.number;
    const bool swap = to != number && usedTools().count(to) > 0;
    if (swap) {  // iki takımın numaraları takas edilir
        Tool other = *m_tools.find(to);
        other.number = number;
        putTool(m_tools, other);
    } else if (to != number) {
        auto &v = m_tools.tools;
        v.erase(std::remove_if(v.begin(), v.end(), [&](const Tool &o) { return o.number == number; }), v.end());
    }
    putTool(m_tools, t);
    auto renumber = [&](int &n) {
        if (n == number) n = to;
        else if (swap && n == to) n = number;
    };
    const bool geometry = !sameTool(old, t);
    std::vector<std::vector<Operation> *> lists = {&m_ops};
    for (MillSetup &s : m_setups) lists.push_back(&s.ops);
    for (auto *list : lists)
      for (Operation &o : *list) {
        if (geometry && (o.p.toolNumber == number || (o.type == OpType::RestRough && o.p.refToolNumber == number))) o.dirty = true;
        renumber(o.p.toolNumber);
        renumber(o.p.refToolNumber);
    }
    renumber(m_activeTool);
    commitUndo(std::move(before));
    refreshTree();
    refreshOverlay();
    updateInfo();
}

ToolLibrary MainWindow::planningTools() const {
    // Otomatik işleme: önce programdaki takımlar, sonra depo (geçici numarayla; T'si sonra sorulur)
    ToolLibrary lib;
    const std::map<int, QString> used = usedTools();
    for (const Tool &t : m_tools.tools)
        if (used.count(t.number)) lib.tools.push_back(t);
    for (size_t i = 0; i < m_depot.tools.size(); ++i) {
        Tool t = m_depot.tools[i];
        t.number = kDepotNumberBase + static_cast<int>(i);
        t.offset = 0;
        t.pocket = 0;
        t.favorite = false;
        lib.tools.push_back(t);
    }
    return lib;
}

bool MainWindow::assignToolNumbers(const ToolLibrary &planned, const std::vector<int> &numbers, bool ask, std::map<int, int> &map) {
    std::vector<Tool> list;
    std::set<int> seen;
    for (int n : numbers)
        if (n >= kDepotNumberBase && seen.insert(n).second)
            if (const Tool *t = planned.find(n)) list.push_back(*t);
    if (list.empty()) return true;
    const std::map<int, QString> used = usedTools();
    std::vector<int> given;
    if (ask) {
        ToolNumberDialog d(list, used, this);
        if (d.exec() != QDialog::Accepted) return false;
        given = d.numbers();
    } else {
        // Tanıtım / sınama: soru yok, depodaki sıra numarası; doluysa ilk boş numara
        std::set<int> taken;
        for (const auto &kv : used) taken.insert(kv.first);
        for (const Tool &t : list) {
            int n = m_depot.tools[static_cast<size_t>(t.number - kDepotNumberBase)].number;
            if (n <= 0 || taken.count(n))
                for (n = 1; taken.count(n);) ++n;
            taken.insert(n);
            given.push_back(n);
        }
    }
    for (size_t i = 0; i < list.size(); ++i) {
        map[list[i].number] = given[i];
        list[i].number = given[i];
        putTool(m_tools, list[i]);
    }
    return true;
}

// Geri al / yinele, Del ile silme, işlem kısayolları ve soldaki "Kısayollar" sekmesi
#include "CycleTime.h"
#include "FeatureDialogs.h"
#include "FixtureDialog.h"
#include "PartLayoutDialog.h"
#include "PhotoReliefDialog.h"
#include "PostTemplateDialog.h"
#include "SolidModel.h"
#include "StrategyDialog.h"
#include "TechDrawDialog.h"
#include "ToolEditDialog.h"
#include "ToolLibraryDialog.h"
#include "TrialDialog.h"
#include "MainWindow.h"
#include "ModelWorkspace.h"
#include "Ribbon.h"
#include "RibbonIcons.h"
#include "Art.h"
#include "Pictograms.h"
#include "OpDialogBase.h"
#include <QTableWidget>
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
#include "ProjectIO.h"
#include "UndoWatch.h"
#include "DialogUndo.h"
#include "PathEditDialog.h"
#include <QCryptographicHash>
#include <QDataStream>
#include <QDateTime>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPainterPath>
#include <QPlainTextEdit>
#include <QSettings>
#include <QStatusBar>
#include <set>
#include <QToolBar>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace {
constexpr size_t kUndoLimit = 60;

}  // namespace

// ============================================================================================
// Geri al / yinele
// ============================================================================================
struct MainWindow::DocSetups {
    std::vector<MillSetup> list;
    QByteArray key;
};

namespace {
QByteArray md5(const QByteArray &a) { return QCryptographicHash::hash(a, QCryptographicHash::Md5); }
}  // namespace

QByteArray MainWindow::PostUi::key() const {
    QByteArray b;
    QDataStream s(&b, QIODevice::WriteOnly);
    s << tolerance << arcs << highSpeed << aClamp << inverseTime << allSetups << shopName << aClampOn << aClampOff;
    for (const QString &t : tpl.text) s << t;
    return b;
}

MainWindow::PostUi MainWindow::postUi() const {
    PostUi p;
    p.tolerance = m_postTolerance;
    p.arcs = m_postArcs;
    p.highSpeed = m_postHighSpeed;
    p.aClamp = m_postAClamp;
    p.inverseTime = m_postInverseTime;
    p.allSetups = m_postAllSetups;
    p.shopName = m_shopName;
    p.aClampOn = m_postAClampOn;
    p.aClampOff = m_postAClampOff;
    p.tpl = m_postTpl;
    return p;
}

void MainWindow::setPostUi(const PostUi &p) {
    m_postTolerance = p.tolerance;
    m_postArcs = p.arcs;
    m_postHighSpeed = p.highSpeed;
    m_postAClamp = p.aClamp;
    m_postInverseTime = p.inverseTime;
    m_postAllSetups = p.allSetups;
    m_shopName = p.shopName;
    m_postAClampOn = p.aClampOn;
    m_postAClampOff = p.aClampOff;
    m_postTpl = p.tpl;
    QSettings st;
    st.setValue(QStringLiteral("post/allSetups"), m_postAllSetups);
    st.setValue(QStringLiteral("post/tolerance"), m_postTolerance);
    st.setValue(QStringLiteral("post/arcs"), m_postArcs);
    st.setValue(QStringLiteral("post/highSpeed"), m_postHighSpeed);
    st.setValue(QStringLiteral("post/aClamp"), m_postAClamp);
    st.setValue(QStringLiteral("post/aClampOn"), m_postAClampOn);
    st.setValue(QStringLiteral("post/aClampOff"), m_postAClampOff);
    st.setValue(QStringLiteral("post/inverseTime"), m_postInverseTime);
    st.setValue(QStringLiteral("post/shopName"), m_shopName);
    m_postTpl.save(st);
}

bool MainWindow::UndoState::sameAs(const UndoState &o) const {
    return part && o.part && setups && o.setups && part->key == o.part->key && setups->key == o.setups->key && opsKey == o.opsKey && toolsKey == o.toolsKey && stockKey == o.stockKey &&
           material == o.material && maxRpm == o.maxRpm && post.key() == o.post.key();
}

MainWindow::UndoState MainWindow::snapshot(const QString &label) const {
    UndoState s;
    s.ops = m_ops;
    s.tools = m_tools;
    s.activeTool = m_activeTool;
    s.selectedOp = m_selectedOp;
    s.label = label;
    s.setup = m_setup;
    s.stock = m_stock;
    s.material = m_material;
    s.maxRpm = m_maxRpm;
    s.post = postUi();
    const Mesh none;
    const Drawing2D noDrawing;
    const FeatureSearchOptions noOpts;
    const MachineLimits lim;
    s.opsKey = projectFingerprint(none, noDrawing, Stock(), lim, noOpts, 0, 0, ToolLibrary(), m_ops, false);
    s.toolsKey = projectFingerprint(none, noDrawing, Stock(), lim, noOpts, 0, 0, m_tools, {}, false);
    s.stockKey = projectFingerprint(none, noDrawing, m_stock, lim, noOpts, 0, 0, ToolLibrary(), {}, false);
    if (m_stock.body) {  // döndürülen kütükte üçgen sayısı aynı kalır
        const Bounds b = m_stock.body->bounds();
        for (float v : {b.min.x(), b.min.y(), b.min.z(), b.max.x(), b.max.y(), b.max.z()}) s.stockKey += QByteArray::number(double(v), 'f', 3) + ' ';
    }
    QByteArray pk = projectFingerprint(m_mesh, m_drawing, Stock(), lim, m_featOpts, 0, 0, ToolLibrary(), {}, false);
    for (int i = 0; i < 16; ++i) pk += QByteArray::number(double(m_mesh.surfaceXf.constData()[i]), 'g', 8) + ' ';
    pk += QByteArray::number(m_cadData.size()) + ' ' + QByteArray::number(qint64(m_features.size())) + ' ' + QByteArray::number(qint64(m_featuresAll.size())) + m_modelerName.toUtf8();
    pk = md5(pk);
    const QByteArray sk = setupsFingerprint(false);
    // Aynı parça ve bağlamalar geçmişte varsa paylaşılır
    auto share = [&](const UndoState &u) {
        if (!s.part && u.part && u.part->key == pk) s.part = u.part;
        if (!s.setups && u.setups && u.setups->key == sk && u.setup == m_setup) s.setups = u.setups;
    };
    share(m_base);
    for (const auto *stack : {&m_undo, &m_redo})
        for (auto it = stack->rbegin(); it != stack->rend() && !(s.part && s.setups); ++it) share(*it);
    if (!s.part) {
        auto p = std::make_shared<DocPart>();
        p->mesh = m_mesh;
        p->cadSnaps = m_cadSnaps;
        p->cadData = m_cadData;
        p->cadSuffix = m_cadSuffix;
        p->modelerName = m_modelerName;
        p->drawing = m_drawing;
        p->featOpts = m_featOpts;
        p->featuresAll = m_featuresAll;
        p->features = m_features;
        p->key = pk;
        s.part = std::move(p);
    }
    if (!s.setups) {
        auto p = std::make_shared<DocSetups>();
        p->list = m_setups;
        p->key = sk;
        s.setups = std::move(p);
    }
    return s;
}

QString MainWindow::changeLabel(const UndoState &a, const UndoState &b) const {
    if (a.part->key != b.part->key) {
        if (a.part->mesh.name != b.part->mesh.name) return QStringLiteral("\"%1\" açıldı").arg(b.part->mesh.empty() ? b.part->drawing.name : b.part->mesh.name);
        if (a.part->drawing.name != b.part->drawing.name) return QStringLiteral("\"%1\" açıldı").arg(b.part->drawing.name);
        return QStringLiteral("parça");
    }
    if (b.setups->list.size() != a.setups->list.size()) return b.setups->list.size() > a.setups->list.size() ? QStringLiteral("bağlama eklendi") : QStringLiteral("bağlama silindi");
    if (a.opsKey != b.opsKey) {
        if (b.ops.size() > a.ops.size()) return QStringLiteral("işlem eklendi");
        if (b.ops.size() < a.ops.size()) return QStringLiteral("işlem silindi");
        return QStringLiteral("işlem ayarı");
    }
    if (a.toolsKey != b.toolsKey) return QStringLiteral("takım");
    if (a.stockKey != b.stockKey) {
        const Stock &x = a.stock, &y = b.stock;
        const bool origin = x.useGrid != y.useGrid || x.gridX != y.gridX || x.gridY != y.gridY || x.gridZ != y.gridZ || x.useCustom != y.useCustom || x.customPoint != y.customPoint || x.refPart != y.refPart;
        return origin ? QStringLiteral("sıfır noktası") : QStringLiteral("kütük ayarı");
    }
    if (a.setups->key != b.setups->key) return QStringLiteral("bağlama ayarı");
    if (a.material != b.material) return QStringLiteral("malzeme");
    if (a.maxRpm != b.maxRpm) return QStringLiteral("en yüksek devir");
    return QStringLiteral("NC kod ayarı");
}

void MainWindow::rebaseUndo() {
    m_base = snapshot(QString());
    m_baseReady = true;
    m_rebase = false;
}

void MainWindow::settleUndo() {
    if (!m_undoWatch) return;
    m_undoWatch->done();
    if (!m_baseReady || m_rebase) return rebaseUndo();
    UndoState now = snapshot(QString());
    if (!now.sameAs(m_base) && !m_base.blank()) {
        const QString label = changeLabel(m_base, now);
        const qint64 t = QDateTime::currentMSecsSinceEpoch();
        // Kutuda art arda artan değer tek adımdır
        const bool typed = label == QStringLiteral("kütük ayarı") || label == QStringLiteral("en yüksek devir");
        const bool merge = typed && !m_undo.empty() && m_undo.back().label == label && t - m_autoUndoAt < 1500;
        m_autoUndoAt = t;
        if (!merge) {
            m_base.label = label;
            settleJobs(m_base.ops);
            m_undo.push_back(std::move(m_base));
            trimUndo();
        }
        m_redo.clear();
    }
    m_base = std::move(now);
    updateUndoActions();
}

void MainWindow::commitUndo(UndoState s) {
    // Bu değişiklikten önce kaydedilmemiş başka bir değişiklik kaldıysa kendi adımı olur
    if (m_undoWatch && m_undoWatch->pending() && m_baseReady && !m_rebase && !m_base.blank() && !s.sameAs(m_base)) {
        m_base.label = changeLabel(m_base, s);
        settleJobs(m_base.ops);
        m_undo.push_back(std::move(m_base));
    }
    settleJobs(s.ops);  // pencere açıkken biten arka plan hesapları
    m_undo.push_back(std::move(s));
    m_redo.clear();
    trimUndo();
    m_rebase = true;
    if (m_undoWatch) m_undoWatch->touch(0);
    updateUndoActions();
}

// En çok 60 adım; takım yolları ve modeller çok yer tutuyorsa en eskiler düşer
void MainWindow::trimUndo() {
    if (m_undo.size() > kUndoLimit) m_undo.erase(m_undo.begin(), m_undo.end() - std::ptrdiff_t(kUndoLimit));
    constexpr size_t kMax = size_t(900) << 20;
    size_t sum = 0;
    std::set<const void *> seen{m_base.part.get(), m_base.setups.get()};
    for (size_t i = m_undo.size(); i-- > 0;) {
        const UndoState &u = m_undo[i];
        for (const Operation &o : u.ops) sum += o.path.moves.capacity() * sizeof(Move);
        if (u.part && seen.insert(u.part.get()).second) sum += u.part->mesh.triangles.size() * sizeof(Triangle);
        if (u.stock.body && seen.insert(u.stock.body.get()).second) sum += u.stock.body->triangles.size() * sizeof(Triangle);
        if (u.setups && seen.insert(u.setups.get()).second)
            for (const MillSetup &m : u.setups->list) {
                sum += m.mesh.triangles.size() * sizeof(Triangle);
                for (const Operation &o : m.ops) sum += o.path.moves.size() * sizeof(Move);
            }
        if (sum > kMax && m_undo.size() - i > 3) {
            m_undo.erase(m_undo.begin(), m_undo.begin() + std::ptrdiff_t(i) + 1);
            break;
        }
    }
}

void MainWindow::clearUndo() {
    m_undo.clear();
    m_redo.clear();
    m_baseReady = false;
    if (m_undoWatch) m_undoWatch->touch(0);
    updateUndoActions();
}

void MainWindow::restoreState(UndoState &s) {
    UndoState cur = snapshot(QString());
    settleJobs(s.ops);
    const bool part = cur.part->key != s.part->key, setups = cur.setups->key != s.setups->key || cur.setup != s.setup, post = cur.post.key() != s.post.key();
    const bool doc = part || setups || post || cur.stockKey != s.stockKey || cur.material != s.material || cur.maxRpm != s.maxRpm;
    if (doc) {
        if (m_faces.on) endFaceSelect();
        simClose();
        m_showingSim = false;
        m_pickMode = 0;
    }
    if (setups) {
        m_setups = s.setups->list;
        m_setup = s.setup;
    }
    if (part || setups) {
        const DocPart &p = *s.part;
        m_mesh = p.mesh;
        m_cadSnaps = p.cadSnaps;
        m_cadData = p.cadData;
        m_cadSuffix = p.cadSuffix;
        m_modelerName = p.modelerName;
        m_drawing = p.drawing;
        m_featOpts = p.featOpts;
        m_featuresAll = p.featuresAll;
        m_features = p.features;
        m_featSel.assign(m_features.size(), 0);
        m_rotCenterSet = false;
        m_revMarks.clear();
    }
    m_ops = std::move(s.ops);
    m_tools = std::move(s.tools);
    m_activeTool = s.activeTool;
    m_selectedOp = s.selectedOp;
    m_stock = s.stock;
    m_material = s.material;
    if (m_maxRpm != s.maxRpm) QSettings().setValue(QStringLiteral("machine/maxRpm"), s.maxRpm);
    m_maxRpm = s.maxRpm;
    if (post) setPostUi(s.post);
    if (m_selectedOp >= static_cast<int>(m_ops.size())) m_selectedOp = -1;
    if (std::any_of(m_ops.begin(), m_ops.end(), [](const Operation &o) { return o.queued; })) QTimer::singleShot(0, this, &MainWindow::pumpBackground);
    if (doc) {
        if (part || setups) updateSnaps();
        syncSetupUi();
        if (part && cur.part->mesh.name != s.part->mesh.name) m_viewer->fitAll();
        updateWindowTitle();
        if (m_ncView && !m_ncView->toPlainText().isEmpty() && !m_ops.empty() && std::none_of(m_ops.begin(), m_ops.end(), [](const Operation &o) { return o.dirty; })) onGcodePreview();
    } else {
        refreshTree();
        refreshOverlay();
        updateInfo();
    }
    s = std::move(cur);
    rebaseUndo();
    if (m_undoWatch) m_undoWatch->done();
}

void MainWindow::undo() {
    if (m_pathEdit) return void(dialogundo::undo(m_pathEdit));  // yola 3B görünümden tıklanır: odak ana pencerededir
    if (modelActive()) return m_modeler->undo();
    if (m_simRunning || m_cancelFlag) return;
    if (m_undoWatch && (m_undoWatch->pending() || m_rebase)) settleUndo();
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
    if (m_pathEdit) return void(dialogundo::redo(m_pathEdit));
    if (modelActive()) return m_modeler->redo();
    if (m_simRunning || m_cancelFlag) return;
    if (m_undoWatch && (m_undoWatch->pending() || m_rebase)) settleUndo();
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

// Kütük, sıfır, parça, bağlama, malzeme, NC ayarı: hepsi kendiliğinden adım olur ve tam geri gelir
void MainWindow::undoSelfTest(int &failures) {
    auto check = [&](bool ok, const char *why) {
        if (ok) return;
        ++failures;
        fprintf(stderr, "SELFTEST geri al (tam): %s\n", why);
    };
    const UndoState keep = snapshot(QString());
    clearUndo();
    settleUndo();
    settleUndo();
    check(m_undo.empty(), "değişiklik yokken adım yazıldı");
    const size_t moves = m_ops.empty() ? 0 : m_ops[0].path.moves.size();
    const bool dirty = !m_ops.empty() && m_ops[0].dirty;
    std::vector<std::pair<QString, UndoState>> states;
    auto step = [&](const char *label, const std::function<void()> &change) {
        states.emplace_back(QString::fromUtf8(label), snapshot(QString()));
        m_autoUndoAt = 0;
        change();
        settleUndo();
        settleUndo();
        check(m_undo.size() == states.size() && m_undo.back().label == QString::fromUtf8(label), qPrintable(QStringLiteral("adım yazılmadı: %1 (%2)").arg(QString::fromUtf8(label), m_undo.empty() ? QString() : m_undo.back().label)));
    };
    step("kütük ayarı", [&] { m_offTop->setValue(m_offTop->value() + 2.5); });
    step("sıfır noktası", [&] { m_gridXY[0]->isChecked() ? m_gridXY[4]->setChecked(true) : m_gridXY[0]->setChecked(true); });
    step("malzeme", [&] { m_materialCombo->setCurrentIndex((m_materialCombo->currentIndex() + 1) % m_materialCombo->count()); });
    step("en yüksek devir", [&] { m_maxRpmSpin->setValue(m_maxRpmSpin->value() - 1000); });
    step("parça", [&] { moveSetup(QVector3D(5, 3, 0), true, true); });
    step("parça", [&] { rotateSetup(2, 90, true, true); });
    step("NC kod ayarı", [&] { m_postTolerance += 0.004; });
    step("bağlama eklendi", [&] { addSetup(0, 180, 55, true, false, false); });
    activateSetup(0);
    settleUndo();
    check(m_undo.size() == states.size(), "sekme değiştirmek adım sayıldı");
    step("bağlama ayarı", [&] { m_setups[0].wcs = 57; });
    step("işlem silindi", [&] { m_ops.pop_back(); });
    const UndoState last = snapshot(QString());
    for (size_t i = states.size(); i-- > 0;) {
        undo();
        const UndoState now = snapshot(QString());
        check(now.sameAs(states[i].second), qPrintable(QStringLiteral("geri gelmedi: %1").arg(states[i].first)));
        check(std::abs(m_offTop->value() - m_stock.offsetTop) < 1e-9 && m_maxRpmSpin->value() == m_maxRpm && m_materialCombo->currentIndex() == int(m_material), "kutular eski değeri gösteriyor");
    }
    check(m_undo.empty() && m_setups.size() == 1, "başa dönülmedi");
    check(m_ops.empty() || (m_ops[0].path.moves.size() == moves && m_ops[0].dirty == dirty), "hesaplı yol kayboldu");
    for (size_t i = 0; i < states.size(); ++i) redo();
    check(m_redo.empty() && snapshot(QString()).sameAs(last), "yineleme son hale getirmedi");
    for (size_t i = 0; i < states.size(); ++i) undo();
    check(snapshot(QString()).sameAs(keep), "ikinci geri al");
    clearUndo();
}

void MainWindow::dialogUndoTest(int &failures) {
    const auto report = [&failures](const QStringList &bad) {
        failures += int(bad.size());
        for (const QString &b : bad) fprintf(stderr, "SELFTEST pencerede geri al: %s\n", qPrintable(b));
    };
    const auto open = [&](QDialog &d) {
        d.show();
        for (int k = 0; k < 5; ++k) QCoreApplication::processEvents();
        report(dialogundo::check(&d));
    };
    const auto press = [&](QDialog &d, const QString &text) {
        QAbstractButton *b = nullptr;
        for (QAbstractButton *x : d.findChildren<QAbstractButton *>())
            if (x->isVisible() && x->text() == text) b = x;
        if (!b) return report({d.windowTitle() + QStringLiteral(": düğme yok: ") + text});
        report(dialogundo::checkAction(&d, text, [b] { b->click(); }));
    };
    {
        StrategyDialog d(strat::RuleSet::defaults(), [](const strat::RuleSet &) { return strat::Plan(); }, this);
        open(d);
        for (int tab : {0, 1}) {
            d.showTab(tab);
            for (const char *t : {"+ Kural", "- Kural", "+ Adım", "- Adım"}) {
                for (QTableWidget *w : d.findChildren<QTableWidget *>())
                    if (w->isVisible() && w->currentRow() < 0) w->setCurrentCell(0, 0);
                press(d, QString::fromUtf8(t));
            }
        }
        d.showTab(0);
        press(d, QStringLiteral("Aşağı"));
        report(dialogundo::checkAction(&d, QStringLiteral("tablodaki kutu"), [&d] {
            for (QDoubleSpinBox *s : d.findChildren<QDoubleSpinBox *>())
                if (s->isVisible()) return s->setValue(s->value() + 3);
        }));
    }
    {
        PostTemplateDialog d(m_postTpl, [this](const PostTemplate &t) { return postPreview(t); }, this);
        open(d);
        for (int b = 0; b < PostTemplate::Count; ++b)
            report(dialogundo::checkAction(&d, PostTemplate::title(b), [&d, b] {
                d.select(b);
                d.setText(QStringLiteral("(SINAMA)"));
            }));
    }
    {
        FixtureDialog d(machine::Fixture(), Bounds{QVector3D(0, 0, 0), QVector3D(100, 80, 30), true}, this);
        open(d);
    }
    {
        PartLayoutDialog d(PartLayout(), QVector3D(100, 80, 30), 20, [](const PartLayout &) { return PartLayoutDialog::Info(); }, this);
        open(d);
    }
    {
        PhotoReliefDialog d(m_tools, QString(), this);
        open(d);
    }
    {
        FeatureFindDialog d(m_featOpts, this);
        open(d);
    }
    {
        trial::Dialog d(trial::Program::Mill, trial::Machine(), this);
        open(d);
        report(dialogundo::checkAction(&d, QStringLiteral("sonuç işareti"), [&d] {
            const QString id = trial::items(trial::Program::Mill).front()->id;
            d.select(id);
            d.mark(trial::result(id).state == trial::State::Works ? trial::State::Problem : trial::State::Works);
        }));
    }
    {
        cycle::Dialog d(QStringLiteral("freze"), QStringLiteral("DENEME"), [](const cycle::Settings &) { return cycle::Estimate{600, 30}; }, this);
        open(d);
        report(dialogundo::checkAction(&d, QStringLiteral("ölçüm ekleme"), [&d] {
            d.findChild<QLineEdit *>(QStringLiteral("olculen"))->setText(QStringLiteral("14:30"));
            d.findChild<QPushButton *>(QStringLiteral("olcumEkle"))->click();
        }));
    }
    {
        ToolLibraryDialog d(ToolLibrary::defaults(), this);
        open(d);
        d.selectNumber(d.library().tools.front().number);
        press(d, d.library().tools.front().favorite ? QStringLiteral("Sık Kullanılanlardan Çıkar") : QStringLiteral("Sık Kullanılanlara Ekle"));
    }
    if (SolidModel::available()) {
        SolidModel m;
        techdraw::Dialog d(m, QStringLiteral("DENEME"), QString(), this);
        open(d);
    }
}

void MainWindow::updateUndoActions() {
    if (m_pathEdit) {
        for (QAction *a : {m_aUndo, m_aRedo})
            if (a) a->setEnabled(true);
        return;
    }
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
    // FURCAM_ROTCUT="çap,paso,yan paso %,pay,devir,ilerleme": bu değerlerle, kaba + bitirme yerine içler + dış döner cep
    const QStringList cut = qEnvironmentVariable("FURCAM_ROTCUT").split(QLatin1Char(','));
    const bool twoPockets = cut.size() == 6;
    if (twoPockets) {
        Tool t;
        t.type = ToolType::FlatEndMill;
        t.diameter = cut[0].toDouble();
        t.fluteLength = 6;
        for (const Tool &o : m_tools.tools) t.number = std::max(t.number, o.number + 1);
        m_tools.tools.push_back(t);
    }
    int pocket = 0;
    for (OpType ty : {OpType::RotaryRough, twoPockets ? OpType::RotaryRough : OpType::RotaryFinish}) {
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
        if (ty == OpType::RotaryRough && qEnvironmentVariableIsSet("FURCAM_ROTPOCKET")) {  // forma göre: 0 hepsi, 1 içler, 2 dış
            r.p.rotRough = 1;
            r.p.rotRegion = qEnvironmentVariableIntValue("FURCAM_ROTPOCKET");
            r.name = QStringLiteral("Döner cep");
        }
        if (twoPockets) {
            r.p.toolNumber = m_tools.tools.back().number;
            r.p.rotRough = 1;
            r.p.rotRegion = ++pocket;
            r.p.stepDown = cut[1].toDouble();
            r.p.stepOverPct = cut[2].toDouble();
            r.p.allowance = cut[3].toDouble();
            r.p.rpm = cut[4].toDouble();
            r.p.feed = cut[5].toDouble();
            r.name = pocket == 1 ? QStringLiteral("Döner cep: içler") : QStringLiteral("Döner cep: dış");
        }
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
    // FURCAM_ROTFIN="çap,yan paso %,devir,ilerleme": ardından küre uçla döner bitirme (helis)
    if (const QStringList fin = qEnvironmentVariable("FURCAM_ROTFIN").split(QLatin1Char(',')); fin.size() == 4) {
        Tool t;
        t.type = ToolType::BallEndMill;
        t.diameter = fin[0].toDouble();
        t.fluteLength = 6;
        for (const Tool &o : m_tools.tools) t.number = std::max(t.number, o.number + 1);
        m_tools.tools.push_back(t);
        Operation r;
        r.type = OpType::RotaryFinish;
        r.p = defaultParams(r.type, ctx);
        r.p.toolNumber = t.number;
        r.p.stepOverPct = fin[1].toDouble();
        r.p.rpm = fin[2].toDouble();
        r.p.feed = fin[3].toDouble();
        r.p.rotStockDia = qEnvironmentVariable("FURCAM_ROTSTOCK").toDouble();
        r.name = QStringLiteral("Döner bitirme");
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

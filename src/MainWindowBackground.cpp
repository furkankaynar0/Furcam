// Arka planda hesap: takım yolu hesaplanırken pencere kullanılabilir. İşlemler listeye hesaplanmadan eklenir, tek bir
// iş parçacığı sırayla hesaplar. İş, modelin / takımın / ayarın kendi kopyasıyla çalışır; bittiğinde işlem ya da parça
// değişmişse sonuç kullanılmaz, işlem yeni haliyle yeniden sıraya girer.
#include "ProjectGuard.h"
#include "CrashGuard.h"
#include "MainWindow.h"
#include "OpListDelegate.h"
#include "ProjectIO.h"
#include "StockBody.h"
#include "Viewer.h"

#include <QApplication>
#include <QCryptographicHash>
#include <QDataStream>
#include <QEventLoop>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QLabel>
#include <QProgressBar>
#include <QProgressDialog>
#include <QStatusBar>
#include <QThread>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>
#include <atomic>

struct BackgroundJob {
    quint64 id = 0;
    QByteArray key;
    Mesh mesh;
    Drawing2D drawing;
    ToolLibrary tools;
    std::vector<Feature> features;
    MachiningContext ctx;
    Operation op;
    bool ok = false;
    QString failure;
    std::atomic<int> progress{0};
    std::atomic<bool> cancel{false};
    QThread *thread = nullptr;
};

bool MainWindow::backgroundOn() const { return m_forceBackground || !m_quiet; }

// Sonucu belirleyen her şey: iş başlarken ve bitince karşılaştırılır
QByteArray MainWindow::jobKey(const Operation &op) const {
    QByteArray raw;
    QDataStream s(&raw, QIODevice::WriteOnly);
    const MachiningContext c = context();
    s << int(op.type) << QJsonDocument(opParamsToJson(op.p)).toJson(QJsonDocument::Compact) << m_setup;
    for (const Tool &t : m_tools.tools)
        if (t.number == op.p.toolNumber || t.number == op.p.refToolNumber) s << QJsonDocument(t.toJson()).toJson(QJsonDocument::Compact);
    s << c.stock.min << c.stock.max << c.model.min << c.model.max << c.stockCyl << c.stockC << c.stockR << c.stockInnerR << quintptr(c.stockBody.get()) << c.aAxis << c.aY << c.aZ;
    s << quint64(m_mesh.triangles.size()) << quintptr(m_mesh.triangles.data()) << m_mesh.surfaceXf << quint64(m_features.size());
    for (const Feature &f : m_features) s << int(f.type) << f.center << f.topZ << f.bottomZ << f.diameter;
    for (const Polyline2D &p : m_drawing.items) {
        s << quint64(p.pts.size()) << p.closed << p.center << p.diameter;
        if (!p.pts.empty()) s << p.pts.front() << p.pts[p.pts.size() / 2] << p.pts.back();
    }
    return QCryptographicHash::hash(raw, QCryptographicHash::Md5);
}

void MainWindow::queueCompute(size_t index) {
    if (index >= m_ops.size()) return;
    Operation &op = m_ops[index];
    if (m_job && m_job->id == op.job && op.job) m_job->cancel = true;  // önceki hali hesaplanıyordu
    op.job = ++m_jobCounter;
    op.dirty = true;
    op.queued = true;
    op.path = Toolpath();
    op.warnings.clear();
    pumpBackground();
}

void MainWindow::computeIndex(size_t index) {
    if (backgroundOn()) queueCompute(index);
    else computeOp(m_ops[index], int(index));
}

int MainWindow::jobIndex(quint64 id) const {
    for (size_t k = 0; k < m_ops.size(); ++k)
        if (m_ops[k].job == id && m_ops[k].queued) return int(k);
    return -1;
}

quint64 MainWindow::runningJob() const { return m_job ? m_job->id : 0; }

void MainWindow::pumpBackground() {
    if (!m_jobTimer) {
        m_jobTimer = new QTimer(this);
        m_jobTimer->setInterval(150);
        connect(m_jobTimer, &QTimer::timeout, this, &MainWindow::backgroundTick);
        connect(qApp, &QCoreApplication::aboutToQuit, this, &MainWindow::stopBackground);
        m_jobBox = new QWidget;
        auto *h = new QHBoxLayout(m_jobBox);
        h->setContentsMargins(0, 0, 8, 0);
        h->setSpacing(8);
        m_jobLabel = new QLabel;
        m_jobBar = new QProgressBar;
        m_jobBar->setRange(0, 1000);
        m_jobBar->setTextVisible(false);
        m_jobBar->setFixedSize(130, 8);
        auto *stop = new QToolButton;
        stop->setText(QStringLiteral("Durdur"));
        stop->setToolTip(QStringLiteral("Süren hesabı ve sırada bekleyenleri durdur"));
        connect(stop, &QToolButton::clicked, this, &MainWindow::cancelBackground);
        h->addWidget(m_jobLabel);
        h->addWidget(m_jobBar);
        h->addWidget(stop);
        statusBar()->addPermanentWidget(m_jobBox);
    }
    if (m_job) {
        m_jobTimer->start();
        return;
    }
    int next = -1;
    for (size_t k = 0; k < m_ops.size() && next < 0; ++k)
        if (m_ops[k].queued) next = int(k);
    if (next < 0) {
        m_jobTimer->stop();
        m_jobBox->hide();
        return;
    }
    // Artık kaba önceki yollardan çıkar: hesaplanmamış önceki işlem önce hesaplanır
    if (Operation &op = m_ops[size_t(next)]; op.type == OpType::RestRough && op.p.restSource == 1) {
        for (int k = 0; k < next; ++k)
            if (m_ops[size_t(k)].dirty && m_ops[size_t(k)].job != kFailedJob) {
                m_ops[size_t(k)].job = ++m_jobCounter;
                m_ops[size_t(k)].queued = true;
                next = k;
                break;
            }
    }
    Operation &op = m_ops[size_t(next)];
    auto j = std::make_shared<BackgroundJob>();
    j->id = op.job;
    j->mesh = m_mesh;
    j->drawing = m_drawing;
    j->tools = m_tools;
    j->features = m_features;
    j->ctx = context();
    j->ctx.mesh = j->mesh.empty() ? nullptr : &j->mesh;
    j->ctx.drawing = j->drawing.empty() ? nullptr : &j->drawing;
    j->ctx.tools = &j->tools;
    j->ctx.features = j->features.empty() ? nullptr : &j->features;
    if (op.type == OpType::RestRough && op.p.restSource == 1) {
        j->ctx.before = std::make_shared<const std::vector<Operation>>(m_ops.begin(), m_ops.begin() + next);
        op.p.restKey = QString::fromLatin1(pathsKey(m_ops, size_t(next)).toHex());
    }
    j->key = jobKey(op);
    j->op = op;
    BackgroundJob *raw = j.get();
    j->ctx.progress = [raw](double f) {
        raw->progress = int(std::clamp(f, 0.0, 1.0) * 1000);
        return !raw->cancel.load();
    };
    CrashGuard::breadcrumb(QStringLiteral("Arka plan hesabı başladı: %1 (tür %2, takım T%3)").arg(op.name).arg(int(op.type)).arg(op.p.toolNumber));
    j->thread = QThread::create([raw] {
        try {
            raw->ok = computeOperation(raw->op, raw->ctx);
        } catch (const std::exception &e) {
            raw->failure = QString::fromLocal8Bit(e.what());
        } catch (...) {
            raw->failure = QStringLiteral("bilinmeyen hata");
        }
    });
    j->thread->setStackSize(256u * 1024u * 1024u);
    m_job = std::move(j);
    m_job->thread->start(QThread::LowPriority);
    m_jobTimer->start();
    m_jobBox->show();
    refreshTree();
    backgroundTick();
}

void MainWindow::backgroundTick() {
    if (!m_job) return pumpBackground();
    const int at = jobIndex(m_job->id);
    if (at < 0) m_job->cancel = true;  // işlem silindi, değişti ya da başka bağlamaya geçildi
    if (!m_job->thread->isFinished()) {
        const int v = m_job->progress.load();
        int waiting = 0;
        for (const Operation &o : m_ops) waiting += o.queued;
        m_jobLabel->setText(QStringLiteral("Hesaplanıyor: %1%2").arg(m_job->op.name, waiting > 1 ? QStringLiteral("  (sırada %1)").arg(waiting - 1) : QString()));
        m_jobBar->setValue(v);
        for (QTreeWidgetItemIterator it(m_tree); *it; ++it)
            if ((*it)->data(0, oplist::RoleState).toInt() == oplist::Busy) (*it)->setData(0, oplist::RoleRight, QStringLiteral("%%1").arg(v / 10));
        return;
    }
    // Başka bir hesap / simülasyon pencereyi tutarken liste değiştirilmez
    if (m_cancelFlag || m_simRunning) return;
    finishJob();
    pumpBackground();
}

void MainWindow::finishJob() {
    const std::shared_ptr<BackgroundJob> j = std::move(m_job);
    m_job.reset();
    j->thread->wait();
    delete j->thread;
    const int at = jobIndex(j->id);
    if (at < 0) return;
    Operation &op = m_ops[size_t(at)];
    if (j->cancel || jobKey(op) != j->key) return;  // sırada kalır, yeni haliyle hesaplanır
    CrashGuard::breadcrumb(QStringLiteral("Arka plan hesabı bitti: %1, %2 hareket%3").arg(op.name).arg(j->op.path.moves.size()).arg(j->failure.isEmpty() ? QString() : QStringLiteral(", HATA: ") + j->failure));
    const QString name = op.name;
    if (!j->failure.isEmpty()) {
        op.warnings = QStringList{QStringLiteral("Hesaplanırken hata oluştu: %1. Bellek yetersiz olabilir, çözünürlüğü (mm) büyütmeyi deneyin.").arg(j->failure)};
    } else {
        op = std::move(j->op);
        op.name = name;
        addPreDrill(op);
    }
    op.queued = false;
    op.dirty = !j->ok;
    if (!j->ok) op.job = kFailedJob;
    // Geri alma geçmişindeki kopyaları da hesaplanmış sayılır
    if (j->ok) settleJobs(m_base.ops);
    if (j->ok)
        for (auto *stack : {&m_undo, &m_redo})
            for (UndoState &s : *stack) settleJobs(s.ops);
    statusBar()->showMessage(j->ok ? QStringLiteral("%1 hesaplandı").arg(op.name)
                                   : QStringLiteral("%1 hesaplanamadı: %2").arg(op.name, op.warnings.value(op.warnings.size() - 1)), 8000);
    refreshTree();
    if (!m_showingSim) refreshOverlay();
    updateInfo();
}

void MainWindow::settleJobs(std::vector<Operation> &ops) const {
    for (Operation &o : ops) {
        if (!o.queued || !o.job) continue;
        for (const Operation &d : m_ops)
            if (d.job == o.job && !d.dirty) {
                o = d;
                break;
            }
    }
}

void MainWindow::cancelBackground() {
    for (Operation &o : m_ops) {
        if (o.queued) o.job = 0;
        o.queued = false;
    }
    if (m_job) m_job->cancel = true;
    refreshTree();
    updateInfo();
    statusBar()->showMessage(QStringLiteral("Hesap durduruldu. Hesaplanmayan işlemler için: Tümünü hesapla ya da F5"), 6000);
}

bool MainWindow::finishBackground() {
    auto busy = [this] { return m_job || std::any_of(m_ops.begin(), m_ops.end(), [](const Operation &o) { return o.queued; }); };
    if (!busy()) return true;
    if (m_cancelFlag || m_simRunning) return false;
    QProgressDialog &dlg = progressDialog();
    dlg.setRange(0, 1000);
    dlg.setMinimumDuration(std::numeric_limits<int>::max());
    std::atomic<bool> cancel{false};
    m_waitFlag = &cancel;
    if (!m_quiet) dlg.show();
    pumpBackground();
    while (busy() && !cancel) {
        if (m_job) {
            dlg.setLabelText(QStringLiteral("%1 hesaplanıyor...").arg(m_job->op.name));
            dlg.setValue(std::min(999, m_job->progress.load()));
        }
        QEventLoop loop;
        QTimer::singleShot(60, &loop, &QEventLoop::quit);
        loop.exec();
    }
    m_waitFlag = nullptr;
    dlg.hide();
    if (cancel) cancelBackground();
    m_lastCancelled = cancel;
    return !cancel;
}

void MainWindow::stopBackground() {
    if (!m_job) return;
    m_job->cancel = true;
    m_job->thread->wait();
    delete m_job->thread;
    m_job.reset();
}

// Ekran görüntüsü: üç işlem sırada, ilki hesaplanırken
void MainWindow::backgroundDemo() {
    m_forceBackground = true;
    for (size_t k = 0; k < m_ops.size(); ++k) {
        m_ops[k].p.stepDown = 0.15;  // uzun sürsün
        m_ops[k].p.stepOverPct = 3;
        computeIndex(k);
    }
    refreshTree();
}

void MainWindow::backgroundSelfTest(int &failures) {
    auto check = [&](bool ok, const char *why) {
        if (ok) return;
        ++failures;
        fprintf(stderr, "SELFTEST arka plan: %s\n", why);
    };
    m_ops.clear();
    clearUndo();
    loadTestPart(3);
    auto make = [&](OpType t, int tool, const QString &name) {
        Operation o;
        o.type = t;
        o.name = name;
        o.p = defaultParams(t, context());
        o.p.toolNumber = tool;
        o.p.stepDown = 2;
        return o;
    };
    Operation direct = make(OpType::ZLevelRough, 1, QStringLiteral("doğrudan"));
    computeOp(direct);
    m_forceBackground = true;
    // Üç işlem sırada: hesap sürerken listeye ekleme, ad değiştirme, geri alma
    pushUndo(QStringLiteral("a"));
    m_ops.push_back(make(OpType::ZLevelRough, 1, QStringLiteral("a")));
    computeIndex(0);
    check(m_job && m_ops[0].queued && m_ops[0].dirty, "hesap arka planda başlamadı");
    pushUndo(QStringLiteral("b"));
    Operation rest = make(OpType::RestRough, 2, QStringLiteral("b"));
    rest.p.restSource = 1;
    m_ops.push_back(rest);
    computeIndex(1);
    pushUndo(QStringLiteral("c"));
    m_ops.push_back(make(OpType::ZLevelRough, 2, QStringLiteral("c")));
    computeIndex(2);
    m_ops[2].name = QStringLiteral("yeni ad");
    refreshTree();
    check(finishBackground(), "beklemede iptal");
    check(m_ops.size() == 3 && !m_ops[0].dirty && !m_ops[1].dirty && !m_ops[2].dirty, "sıradaki işlemler hesaplanmadı");
    check(pathsKey({m_ops[0]}) == pathsKey({direct}), "arka plan yolu doğrudan hesaptan farklı");
    check(m_ops[2].name == QStringLiteral("yeni ad"), "ad kayboldu");
    refreshTree();
    check(!m_ops[1].dirty, "artık kaba boşuna eskidi");
    undo();
    undo();
    check(m_ops.size() == 1 && !m_ops[0].dirty && !m_ops[0].path.empty(), "geri alınca hesaplanmış yol kayboldu");
    // Hesap sürerken ayar değişirse eski sonuç kullanılmaz
    computeIndex(0);
    m_ops[0].p.stepDown = 5;
    check(finishBackground() && !m_ops[0].dirty && m_ops[0].path.moves.size() < direct.path.moves.size(), "değişen işlemde eski yol kaldı");
    // Hesap sürerken silinen işlem
    computeIndex(0);
    m_ops.clear();
    check(finishBackground() && m_ops.empty() && !m_job, "silinen işlemin hesabı bitmedi");
    // Durdur
    m_ops.push_back(make(OpType::ZLevelRough, 1, QStringLiteral("d")));
    computeIndex(0);
    cancelBackground();
    check(finishBackground() && m_ops[0].dirty && !m_ops[0].queued, "durdurulan işlem");
    // Hesap sürerken kütük değişti
    computeIndex(0);
    m_stock.offsetTop += 3;
    check(finishBackground() && !m_ops[0].dirty, "kütük değişince hesap bitmedi");
    Operation high = make(OpType::ZLevelRough, 1, QStringLiteral("yüksek"));
    high.p = m_ops[0].p;
    computeOp(high);
    check(pathsKey({m_ops[0]}) == pathsKey({high}) && pathsKey({high}) != pathsKey({direct}), "kütük değişince eski yol kaldı");
    m_stock.offsetTop -= 3;
    m_forceBackground = false;
    // Simülasyonda hassas bölge: tıklanan yer gösterilir, kapatınca bütün parça geri gelir
    m_ops[0].dirty = true;
    computeOp(m_ops[0]);
    onSimulate(false);
    simSetPlaying(false);
    simSeek(m_player ? m_player->totalLength() : 0, true);
    const QVector3D mid = modelBounds().center();
    m_simFineBtn->setChecked(true);
    onPointPicked(mid, false);
    check(m_simFineShown && m_simFineBtn->isChecked(), "hassas bölge açılmadı");
    m_simFineBtn->click();
    check(!m_simFineShown && !m_simFineBtn->isChecked(), "hassas bölge kapanmadı");
    simClose();
    onShowModel();
    // Kılavuzdaki örnek iş: açık işin dosyasına yazılmaz, kaydedilmiş sayılır
    m_projectPath = QStringLiteral("/yok/benim.fcam");
    check(openSampleJob() && m_ops.size() >= 8 && m_projectPath.isEmpty() && !m_guard->isModified(), "örnek iş açılmadı");
    m_ops.clear();
    clearUndo();
    refreshTree();
}

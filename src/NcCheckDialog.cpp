#include "NcCheckDialog.h"
#include "SafeFile.h"
#include "Art.h"
#include "NcPanel.h"
#include "SimUi.h"
#include "Theme.h"
#include "Viewer.h"

#include <QCloseEvent>
#include <QComboBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QMatrix4x4>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QSettings>
#include <QSignalBlocker>
#include <QSplitter>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>

namespace {
constexpr int kTick = 33;  // ms

QVector3D rgb(const QColor &c) { return {float(c.redF()), float(c.greenF()), float(c.blueF())}; }

// Takımı bilinmeyen T için gösterge: ucu noktada duran koni
Mesh pointerMesh(float size) {
    Mesh m;
    const int n = 24;
    const float h = size * 2.6f, r = size * 0.55f;
    for (int i = 0; i < n; ++i) {
        const float a = float(i) * 6.2831853f / n, b = float(i + 1) * 6.2831853f / n;
        const QVector3D p(r * std::cos(a), r * std::sin(a), h), q(r * std::cos(b), r * std::sin(b), h);
        for (const auto &t : {std::array<QVector3D, 3>{QVector3D(), q, p}, std::array<QVector3D, 3>{QVector3D(0, 0, h), p, q}}) {
            Triangle tr;
            for (int k = 0; k < 3; ++k) tr.v[k] = t[size_t(k)];
            tr.normal = QVector3D::crossProduct(t[1] - t[0], t[2] - t[0]).normalized();
            m.triangles.push_back(tr);
        }
    }
    return m;
}
}  // namespace

NcCheckDialog::NcCheckDialog(NcCheckSetup setup, QWidget *parent) : QDialog(parent), m_s(std::move(setup)) {
    setWindowTitle(QStringLiteral("NC Kontrol"));
    setWindowFlags(windowFlags() | Qt::WindowMaximizeButtonHint);
    resize(1320, 820);
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(12, 12, 12, 12);
    root->setSpacing(8);

    // ---- Üst satır ----
    auto *top = new QHBoxLayout;
    top->setSpacing(8);
    const auto button = [&](const QString &icon, const QString &text, const QString &tip) {
        auto *b = new QPushButton(art::line(icon), text);
        b->setToolTip(tip);
        b->setAutoDefault(false);
        top->addWidget(b);
        return b;
    };
    QPushButton *open = button(QStringLiteral("folder-open"), QStringLiteral("NC dosyası aç"), QStringLiteral("Diskteki bir NC programını oku ve çiz"));
    QPushButton *mine = button(QStringLiteral("file-code"), QStringLiteral("Projedeki kod"), QStringLiteral("Açık projenin ürettiği kodu göster"));
    QPushButton *save = button(QStringLiteral("save"), QStringLiteral("Farklı kaydet"), QStringLiteral("Buradaki kodu yeni bir dosyaya yaz. Proje değişmez."));
    mine->setEnabled(!m_s.code.isEmpty());
    m_file = new QLabel;
    m_file->setStyleSheet(QStringLiteral("color: palette(dark);"));
    top->addWidget(m_file, 1);
    m_progress = new QProgressBar;
    m_progress->setFixedWidth(150);
    m_progress->hide();
    top->addWidget(m_progress);
    if (m_s.material) {
        m_matBtn = new QToolButton;
        m_matBtn->setText(QStringLiteral("Talaş kaldırma"));
        m_matBtn->setIcon(art::line(QStringLiteral("box")));
        m_matBtn->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        m_matBtn->setCheckable(true);
        m_matBtn->setToolTip(QStringLiteral("Bu kodla kütükten ne kalıyor: çarpma ve parçaya dalma da aranır"));
        top->addWidget(m_matBtn);
        connect(m_matBtn, &QToolButton::toggled, this, &NcCheckDialog::showMaterial);
    }
    root->addLayout(top);

    // ---- Kod + sorunlar | görünüm ----
    auto *split = new QSplitter(Qt::Horizontal);
    split->setChildrenCollapsible(false);
    auto *left = new QSplitter(Qt::Vertical);
    left->setChildrenCollapsible(false);
    m_code = new NcView;
    m_code->setReadOnly(false);
    m_code->setTextInteractionFlags(Qt::TextEditorInteraction);
    m_code->setPlaceholderText(QStringLiteral("NC dosyası açın ya da kodu buraya yapıştırın."));
    colorizeNc(m_code);
    left->addWidget(m_code);
    auto *ib = new QWidget;
    auto *iv = new QVBoxLayout(ib);
    iv->setContentsMargins(0, 4, 0, 0);
    iv->setSpacing(4);
    m_state = new QLabel;
    m_state->setTextFormat(Qt::RichText);
    iv->addWidget(m_state);
    m_issues = new QListWidget;
    m_issues->setWordWrap(true);
    m_issues->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    iv->addWidget(m_issues, 1);
    left->addWidget(ib);
    left->setStretchFactor(0, 3);
    left->setStretchFactor(1, 1);
    left->setSizes({520, 190});
    split->addWidget(left);

    auto *right = new QWidget;
    auto *rv = new QVBoxLayout(right);
    rv->setContentsMargins(0, 0, 0, 0);
    rv->setSpacing(6);
    m_view = new Viewer;
    m_view->setMinimumSize(360, 260);
    m_view->setSnapEnabled(false);
    m_view->setBackground(currentTheme().view1, currentTheme().view2);
    rv->addWidget(m_view, 1);
    auto *bar = new QHBoxLayout;
    bar->setSpacing(6);
    QToolButton *prev = simButton(QStringLiteral("skip-back"), QStringLiteral("Önceki satır"));
    m_play = simPlayButton();
    m_play->setToolTip(QStringLiteral("Oynat / durdur"));
    QToolButton *next = simButton(QStringLiteral("step-forward"), QStringLiteral("Sonraki satır"));
    m_bar = new TimeBar;
    m_speed = new QComboBox;
    for (int k : {1, 5, 20, 100, 500}) m_speed->addItem(QStringLiteral("%1×").arg(k), k);
    m_speed->setCurrentIndex(2);
    m_speed->setToolTip(QStringLiteral("Oynatma hızı (gerçek sürenin katı)"));
    bar->addWidget(prev);
    bar->addWidget(m_play);
    bar->addWidget(next);
    bar->addWidget(m_bar, 1);
    bar->addWidget(m_speed);
    if (m_s.dialect == nc::Dialect::Mill)
        for (const auto &[txt, v] : {std::pair{"3B", Viewer::View::Iso}, {"Üst", Viewer::View::Top}, {"Ön", Viewer::View::Front}}) {
            auto *b = new QToolButton;
            b->setText(QString::fromUtf8(txt));
            b->setAutoRaise(true);
            connect(b, &QToolButton::clicked, m_view, [this, v = v] { m_view->setView(v); });
            bar->addWidget(b);
        }
    rv->addLayout(bar);
    m_info = new QLabel;
    m_info->setTextFormat(Qt::RichText);
    m_info->setTextInteractionFlags(Qt::TextSelectableByMouse);
    rv->addWidget(m_info);
    split->addWidget(right);
    split->setStretchFactor(0, 0);
    split->setStretchFactor(1, 1);
    split->setSizes({430, 860});
    root->addWidget(split, 1);

    m_parseTimer = new QTimer(this);
    m_parseTimer->setSingleShot(true);
    m_parseTimer->setInterval(400);
    m_playTimer = new QTimer(this);
    m_playTimer->setInterval(kTick);
    m_matTimer = new QTimer(this);
    m_matTimer->setInterval(100);

    connect(open, &QPushButton::clicked, this, [this] {
        if (!maySwitch()) return;
        const QString p = QFileDialog::getOpenFileName(this, QStringLiteral("NC dosyası aç"), QSettings().value(QStringLiteral("nc/checkDir")).toString(),
                                                       QStringLiteral("NC kodu (*.nc *.tap *.txt *.cnc *.eia *.iso *.min *.prg);;Tüm dosyalar (*)"));
        if (!p.isEmpty()) openFile(p);
    });
    connect(mine, &QPushButton::clicked, this, [this] { if (maySwitch()) setCode(m_s.code, QStringLiteral("Projedeki kod")); });
    connect(save, &QPushButton::clicked, this, [this] { saveAs(); });
    connect(m_code, &QPlainTextEdit::textChanged, this, [this] { if (!m_syncing) m_parseTimer->start(); });
    connect(m_parseTimer, &QTimer::timeout, this, &NcCheckDialog::parse);
    for (QWidget *w : std::initializer_list<QWidget *>{m_bar, m_play, m_speed}) w->setProperty("fcNoUndo", true);
    if (m_matBtn) m_matBtn->setProperty("fcNoUndo", true);
    connect(m_code, &NcView::linePicked, this, [this](int line) {
        if (m_syncing || m_playing) return;
        setStep(m_prog.stepAtLine(line));
    });
    connect(m_issues, &QListWidget::itemClicked, this, [this](QListWidgetItem *it) {
        const int l = it->data(Qt::UserRole).toInt();
        if (l >= 0) gotoLine(l);
    });
    connect(m_bar, &QSlider::valueChanged, this, [this](int v) {
        if (m_syncing) return;
        setStep(v - 1);
        if (m_step >= 0) {
            m_syncing = true;
            m_code->gotoLine(m_prog.steps[size_t(m_step)].line);
            m_syncing = false;
        }
    });
    const auto lineStep = [this](int dir) {
        if (m_prog.steps.empty()) return;
        int i = std::clamp(m_step, 0, int(m_prog.steps.size()) - 1);
        const int l = m_prog.steps[size_t(i)].line;
        while (i + dir >= 0 && i + dir < int(m_prog.steps.size()) && m_prog.steps[size_t(i)].line == l) i += dir;
        // geri giderken o satırın son hareketi
        gotoLine(m_prog.steps[size_t(i)].line);
    };
    connect(prev, &QToolButton::clicked, this, [lineStep] { lineStep(-1); });
    connect(next, &QToolButton::clicked, this, [lineStep] { lineStep(1); });
    connect(m_play, &QToolButton::clicked, this, [this] {
        if (m_prog.steps.empty()) return;
        m_playing = !m_playing;
        setPlayIcon(m_play, m_playing);
        if (!m_playing) {
            m_playTimer->stop();
            rebuildOverlay();
            return;
        }
        if (m_step >= int(m_prog.steps.size()) - 1) setStep(0, 0);
        m_now = m_step > 0 ? m_time[size_t(m_step)] : 0;
        m_playTimer->start();
    });
    connect(m_playTimer, &QTimer::timeout, this, [this] {
        m_now += kTick / 1000.0 * m_speed->currentData().toInt();
        const auto it = std::lower_bound(m_time.begin(), m_time.end(), m_now);
        const int i = it == m_time.end() ? int(m_time.size()) - 1 : int(it - m_time.begin());
        const double a = i > 0 ? m_time[size_t(i - 1)] : 0, b = m_time[size_t(i)];
        setStep(i, b > a ? std::clamp((m_now - a) / (b - a), 0.0, 1.0) : 1);
        m_syncing = true;
        m_code->gotoLine(m_prog.steps[size_t(i)].line);
        m_syncing = false;
        if (it == m_time.end()) m_play->click();
    });
    connect(m_matTimer, &QTimer::timeout, this, [this] {
        if (!m_job.valid()) return;
        m_progress->setValue(m_percent->load());
        if (m_job.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
        m_matTimer->stop();
        m_progress->hide();
        NcMaterialResult r = m_job.get();
        if (r.ok) {
            m_hasMaterial = true;
            m_view->setMesh(r.mesh);
            m_view->setStockVisible(false);
            m_material = r.messages;
        } else {
            m_material = {r.error.isEmpty() ? QStringLiteral("Talaş kaldırma hesaplanamadı.") : r.error};
        }
        fillIssues();
    });

    if (m_s.scene) m_s.scene(m_view);
    setCode(m_s.code, m_s.code.isEmpty() ? QString() : QStringLiteral("Projedeki kod"));
    // Belge görüntüsü: FURCAM_NCSHOT=dosya.png, FURCAM_NCMAT=1 talaş kaldırmayla, FURCAM_NCLINE=<satır>
    if (const QString shot = qEnvironmentVariable("FURCAM_NCSHOT"); !shot.isEmpty())
        QTimer::singleShot(400, this, [this, shot] {
            if (qEnvironmentVariableIsSet("FURCAM_NCMAT")) showMaterial(true);
            if (const int l = qEnvironmentVariableIntValue("FURCAM_NCLINE"); l > 0) gotoLine(l - 1);
            auto *t = new QTimer(this);
            connect(t, &QTimer::timeout, this, [this, shot] {
                if (m_job.valid()) return;
                grab().save(shot);
            });
            t->start(500);
        });
}

NcCheckDialog::~NcCheckDialog() { stopMaterial(); }

void NcCheckDialog::stopMaterial() {
    if (m_cancel) m_cancel->store(true);
    if (m_job.valid()) m_job.wait(), m_job.get();
    m_matTimer->stop();
    m_progress->hide();
}

bool NcCheckDialog::openFile(const QString &path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        QMessageBox::warning(this, QStringLiteral("NC Kontrol"), QStringLiteral("Dosya açılamadı: %1").arg(path));
        return false;
    }
    if (f.size() > 60 * 1024 * 1024) {
        QMessageBox::warning(this, QStringLiteral("NC Kontrol"), QStringLiteral("Dosya çok büyük (%1 MB).").arg(f.size() / 1048576));
        return false;
    }
    QSettings().setValue(QStringLiteral("nc/checkDir"), QFileInfo(path).absolutePath());
    setCode(QString::fromLatin1(f.readAll()), QFileInfo(path).fileName());
    return true;
}

void NcCheckDialog::setCode(const QString &code, const QString &name) {
    m_name = name;
    m_syncing = true;
    QString c = code;
    c.remove(QLatin1Char('\r'));
    m_code->setPlainText(c);
    m_syncing = false;
    m_saved = m_code->toPlainText();
    m_step = -1;
    parse();
    if (m_s.dialect == nc::Dialect::Wire) m_view->setView(m_prog.steps.empty() || !std::any_of(m_prog.steps.begin(), m_prog.steps.end(), [](const nc::Step &s) { return !s.uvTo.isNull(); }) ? Viewer::View::Top : Viewer::View::Iso);
    else if (m_s.dialect == nc::Dialect::Lathe) m_view->setView(Viewer::View::Front);
    if (m_s.dialect == nc::Dialect::Wire) {  // sahnede parça yok: kesim yoluna sığdır
        Bounds b;
        for (const nc::Step &s : m_prog.steps) { b.expand(view(s, false)); b.expand(view(s, true)); }
        if (b.valid) b.expand(b.min - QVector3D(0, 0, 1));  // düz yolda kutunun yüksekliği sıfır kalmasın
        if (b.valid) m_view->setFitBox(b);
    }
    m_view->fitAll();
}

void NcCheckDialog::parse() {
    m_parseTimer->stop();
    stopMaterial();
    m_material.clear();
    if (m_playing) m_play->click();
    if (m_hasMaterial || (m_matBtn && m_matBtn->isChecked())) {  // kod değişti: eski sonuç geçersiz
        m_hasMaterial = false;
        const QSignalBlocker b(m_matBtn);
        m_matBtn->setChecked(false);
        if (m_s.scene) m_s.scene(m_view);
    }
    const int line = m_code->textCursor().blockNumber();
    m_prog = nc::read(m_code->toPlainText(), m_s.dialect, m_s.options);
    m_time.clear();
    double t = 0;
    for (const nc::Step &s : m_prog.steps) m_time.push_back(t += double(s.seconds));
    {
        const QSignalBlocker b(m_bar);
        m_bar->setRange(0, int(m_prog.steps.size()));
        std::vector<TimeBar::Part> parts;
        for (const nc::ToolUse &u : m_prog.tools) {
            if (u.lastStep <= u.firstStep) continue;
            TimeBar::Part p;
            p.from = int(u.firstStep);
            p.to = int(u.lastStep);
            p.number = QStringLiteral("T%1").arg(u.number);
            p.name = u.comment;
            p.seconds = m_time[u.lastStep - 1] - (u.firstStep ? m_time[u.firstStep - 1] : 0);
            parts.push_back(p);
        }
        if (parts.empty() && !m_prog.steps.empty()) parts.push_back({0, int(m_prog.steps.size()), QString(), QStringLiteral("Program"), t});
        m_bar->setParts(std::move(parts));
    }
    const bool dirty = m_code->toPlainText() != m_saved;
    m_file->setText(m_name.isEmpty() ? QString() : m_name + (dirty ? QStringLiteral(" (değiştirildi)") : QString()));
    m_toolShown = -1;
    fillIssues();
    // İlk açılışta programın tamamı, düzenlerken imlecin satırı
    setStep(m_step < 0 ? int(m_prog.steps.size()) - 1 : m_prog.stepAtLine(line));
}

QVector3D NcCheckDialog::view(const nc::Step &s, bool end, double frac) const {
    QVector3D p = end ? s.from + (s.to - s.from) * float(frac) : s.from;
    const double a = end ? double(s.a0) + (double(s.a) - double(s.a0)) * frac : double(s.a0);
    if (m_s.dialect == nc::Dialect::Mill && std::abs(a) > 1e-9) {  // parça döner: yol parçanın üstünde gösterilir
        const double k = -a * 3.14159265358979323846 / 180, y = p.y() - m_s.aY, z = p.z() - m_s.aZ;
        p.setY(float(m_s.aY + y * std::cos(k) - z * std::sin(k)));
        p.setZ(float(m_s.aZ + y * std::sin(k) + z * std::cos(k)));
    }
    return p + m_s.origin;
}

void NcCheckDialog::rebuildOverlay() {
    std::vector<Viewer::Segment> segs;
    segs.reserve(m_prog.steps.size() + 16);
    const bool light = m_view->lightBackground();
    const QVector3D rapid = rgb(m_s.dialect == nc::Dialect::Wire ? QColor(0xE08A2E) : QColor(0x2E7FD6)), feed = rgb(currentTheme().ribbon.accentBright), thread = rgb(QColor(0xB03AC0)), now = rgb(QColor(0xD61F69)), upper = rgb(QColor(0xB03AC0));
    const QVector3D bg = light ? QVector3D(0.82f, 0.86f, 0.89f) : QVector3D(0.25f, 0.28f, 0.31f);
    const int cur = m_step >= 0 && m_step < int(m_prog.steps.size()) ? m_prog.steps[size_t(m_step)].line : -1;
    const bool all = m_step >= int(m_prog.steps.size()) - 1;
    for (int i = 0; i < int(m_prog.steps.size()); ++i) {
        const nc::Step &s = m_prog.steps[size_t(i)];
        QVector3D c = s.type == nc::Step::Rapid ? rapid : s.type == nc::Step::Thread ? thread : feed;
        if (i > m_step) c = c * 0.25f + bg * 0.75f;  // henüz yapılmayan hareketler soluk
        else if (!all && s.line == cur) c = now;
        const QVector3D p = view(s, false), q = view(s, true);
        segs.push_back({p, q, c});
        if (m_s.dialect == nc::Dialect::Wire && s.type != nc::Step::Rapid && (!s.uvFrom.isNull() || !s.uvTo.isNull())) {
            const float h = float(m_s.wireHeight);
            const QVector3D pu = p + QVector3D(s.uvFrom.x(), s.uvFrom.y(), h), qu = q + QVector3D(s.uvTo.x(), s.uvTo.y(), h);
            const QVector3D cu = i > m_step ? upper * 0.25f + bg * 0.75f : upper;
            segs.push_back({pu, qu, cu});
            if (i % 6 == 0) segs.push_back({p, pu, cu * 0.5f + bg * 0.5f});
        }
    }
    m_view->setOverlay(std::move(segs));
}

void NcCheckDialog::setStep(int step, double frac) {
    const int n = int(m_prog.steps.size());
    step = std::clamp(step, -1, n - 1);
    const bool moved = step != m_step;
    m_step = step;
    {
        const QSignalBlocker b(m_bar);
        m_bar->setValue(step + 1);
        m_bar->update();
    }
    // Uzun programda oynatırken çizgiler her karede yeniden kurulmaz, yalnız takım gider
    if (!m_playing || (moved && n < 40000)) rebuildOverlay();
    if (step < 0) {
        m_view->setToolMesh(Mesh());
        m_toolShown = -1;
    } else {
        const nc::Step &s = m_prog.steps[size_t(step)];
        if (m_toolShown != s.tool) {
            Mesh t = m_s.toolMesh ? m_s.toolMesh(s.tool) : Mesh();
            if (t.empty()) {
                const QVector3D d = m_prog.cutBounds.valid ? m_prog.cutBounds.size() : QVector3D(50, 50, 50);
                t = pointerMesh(std::clamp(0.04f * std::max({d.x(), d.y(), d.z()}), 0.5f, 12.f));
            }
            m_view->setToolMesh(t);
            m_toolShown = s.tool;
        }
        m_view->setToolPosition(view(s, true, frac));
    }
    m_view->update();
    updateInfo();
}

void NcCheckDialog::gotoLine(int line) {
    m_syncing = true;
    m_code->gotoLine(line);
    m_syncing = false;
    setStep(m_prog.stepAtLine(line));
}

void NcCheckDialog::updateInfo() {
    if (m_prog.steps.empty()) {
        m_info->setText(m_code->document()->isEmpty() ? QString() : QStringLiteral("Bu kodda hareket bulunamadı."));
        return;
    }
    const auto n = [](double v) { return QString::number(v, 'f', 3); };
    QString t;
    if (m_step >= 0) {
        const nc::Step &s = m_prog.steps[size_t(m_step)];
        const QString kind = s.type == nc::Step::Rapid ? QStringLiteral("hızlı") : s.type == nc::Step::Thread ? QStringLiteral("diş") : QStringLiteral("kesme");
        const QString pos = m_s.dialect == nc::Dialect::Lathe ? QStringLiteral("X %1  Z %2").arg(n(2 * std::hypot(double(s.to.y()), double(s.to.z()))), n(s.to.x()))
                            : m_s.dialect == nc::Dialect::Wire ? QStringLiteral("X %1  Y %2").arg(n(s.to.x()), n(s.to.y()))
                                                               : QStringLiteral("X %1  Y %2  Z %3").arg(n(s.to.x()), n(s.to.y()), n(s.to.z()));
        t = QStringLiteral("<b>Satır %1</b> · %2%3 · %4").arg(s.line + 1).arg(s.tool > 0 ? QStringLiteral("T%1 · ").arg(s.tool) : QString(), kind, pos);
        if (std::abs(s.a) > 1e-6f) t += QStringLiteral("  %1 %2").arg(m_s.dialect == nc::Dialect::Lathe ? QStringLiteral("C") : QStringLiteral("A"), n(s.a));
        t += QStringLiteral(" · ");
    }
    if (m_s.dialect == nc::Dialect::Wire) t += QStringLiteral("kesim %1 mm").arg(m_prog.feedLength, 0, 'f', 1);
    else t += QStringLiteral("%1 / %2").arg(simClock(m_step >= 0 ? m_time[size_t(m_step)] : 0), simClock(m_prog.seconds));
    if (m_prog.cutBounds.valid) {
        const Bounds &b = m_prog.cutBounds;
        if (m_s.dialect == nc::Dialect::Mill) t += QStringLiteral(" · en derin Z %1").arg(n(b.min.z()));
        else if (m_s.dialect == nc::Dialect::Lathe) t += QStringLiteral(" · en geri Z %1").arg(n(b.min.x()));
    }
    m_info->setText(t);
}

void NcCheckDialog::fillIssues() {
    m_issues->clear();
    const auto row = [&](int level, int line, const QString &text) {
        static const char *icons[] = {"info", "triangle-alert", "triangle-alert"};
        const QColor col = level == nc::Issue::Error ? QColor(0xC8321E) : level == nc::Issue::Warning ? QColor(0xB86E00) : currentTheme().ribbon.dim;
        auto *it = new QListWidgetItem(art::line(QString::fromLatin1(icons[level]), col), line >= 0 ? QStringLiteral("Satır %1: %2").arg(line + 1).arg(text) : text);
        it->setData(Qt::UserRole, line);
        it->setToolTip(line >= 0 ? QStringLiteral("Satıra git") : QString());
        m_issues->addItem(it);
    };
    int bad = 0;
    for (const QString &m : m_material) {
        const bool info = m.startsWith(QStringLiteral("Bilgi: "));
        row(info ? nc::Issue::Info : nc::Issue::Error, -1, info ? m.mid(7) : m);
        bad += !info;
    }
    for (const nc::Issue &i : m_prog.issues) row(i.level, i.line, i.text);
    const int e = m_prog.count(nc::Issue::Error) + bad, w = m_prog.count(nc::Issue::Warning);
    if (m_prog.steps.empty() && m_code->document()->isEmpty()) m_state->setText(QString());
    else if (e) m_state->setText(QStringLiteral("<b style='color:#c8321e'>%1 hata</b>%2").arg(e).arg(w ? QStringLiteral(", %1 uyarı").arg(w) : QString()));
    else if (w) m_state->setText(QStringLiteral("<b style='color:#b86e00'>%1 uyarı</b>").arg(w));
    else m_state->setText(QStringLiteral("<b style='color:%1'>Şüpheli satır bulunmadı</b>%2").arg(currentTheme().ribbon.ok.name(), m_hasMaterial ? QStringLiteral(", çarpma ve dalma yok") : QString()));
}

void NcCheckDialog::showMaterial(bool on) {
    if (!m_s.material) return;
    if (m_matBtn->isChecked() != on) {
        m_matBtn->setChecked(on);  // sinyalle buraya döner
        return;
    }
    stopMaterial();
    m_material.clear();
    if (!on) {
        m_hasMaterial = false;
        if (m_s.scene) m_s.scene(m_view);
        fillIssues();
        return;
    }
    if (m_prog.steps.empty()) return;
    m_cancel = std::make_shared<std::atomic<bool>>(false);
    m_percent = std::make_shared<std::atomic<int>>(0);
    m_progress->setRange(0, 100);
    m_progress->setValue(0);
    m_progress->show();
    m_job = std::async(std::launch::async, [fn = m_s.material, prog = m_prog, cancel = m_cancel, percent = m_percent] {
        try {
            return fn(prog, [&](double f) {
                percent->store(int(f * 100));
                return !cancel->load();
            });
        } catch (const std::exception &e) {
            NcMaterialResult r;
            r.error = QStringLiteral("Talaş kaldırma hesaplanamadı: %1").arg(QString::fromLocal8Bit(e.what()));
            return r;
        }
    });
    m_matTimer->start();
}

bool NcCheckDialog::saveAs() {
    QString base = QFileInfo(m_name).suffix().isEmpty() ? m_s.baseName : QFileInfo(m_name).completeBaseName() + QStringLiteral("-duzeltilmis");
    if (base.isEmpty()) base = QStringLiteral("program");
    const QString dir = QSettings().value(QStringLiteral("nc/checkDir")).toString();
    QString path = QFileDialog::getSaveFileName(this, QStringLiteral("NC kodunu kaydet"), (dir.isEmpty() ? QString() : dir + QLatin1Char('/')) + base + QStringLiteral(".nc"),
                                                QStringLiteral("NC kodu (*.nc *.tap *.txt);;Tüm dosyalar (*)"));
    if (path.isEmpty()) return false;
    QString c = m_code->toPlainText();
    c.replace(QLatin1Char('\n'), QStringLiteral("\r\n"));
    const QByteArray data = c.toLatin1();
    QString err;
    if (!safefile::write(path, data, &err)) {
        QMessageBox::warning(this, QStringLiteral("NC Kontrol"), err);
        return false;
    }
    m_saved = m_code->toPlainText();
    m_name = QFileInfo(path).fileName();
    m_file->setText(m_name + QStringLiteral(" kaydedildi"));
    return true;
}

bool NcCheckDialog::maySwitch() {
    if (m_code->toPlainText() == m_saved) return true;
    QMessageBox box(QMessageBox::Question, windowTitle(), QStringLiteral("Koddaki değişiklikler kaydedilsin mi?"), QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, this);
    box.button(QMessageBox::Save)->setText(QStringLiteral("Kaydet"));
    box.button(QMessageBox::Discard)->setText(QStringLiteral("Kaydetme"));
    box.button(QMessageBox::Cancel)->setText(QStringLiteral("Vazgeç"));
    const int r = box.exec();
    return r == QMessageBox::Save ? saveAs() : r == QMessageBox::Discard;
}

void NcCheckDialog::reject() {
    if (maySwitch()) QDialog::reject();
}

void NcCheckDialog::closeEvent(QCloseEvent *e) {
    if (!maySwitch()) {
        e->ignore();
        return;
    }
    m_saved = m_code->toPlainText();  // ikinci kez sorulmasın
    QDialog::closeEvent(e);
}

#include "Launcher.h"
#include "RecentFiles.h"

#include <QApplication>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QProcess>
#include <QPushButton>
#include <QSettings>
#include <QStandardPaths>
#include <QStyle>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace {
const char *kRecentKeys[] = {"recent/files", "torna/recent", "tel/recent"};
const char *kModeNames[] = {"Freze", "Torna", "Tel Erozyon"};
// Başlangıç ekranı simgeleri (resources/baslat-*.svg kaynaklarından)
const char *kModeIcons[] = {":/baslat-freze.png", ":/baslat-torna.png", ":/baslat-tel.png"};
QIcon modeIcon(int mode) { return QIcon(QLatin1String(kModeIcons[std::clamp(mode, 0, 2)])); }
constexpr int kRoleMode = Qt::UserRole + 1;
constexpr int kThumbSize = 88;  // listedeki parça önizlemesi (piksel)
}  // namespace

QString Launcher::exePath(int mode) {
    static const char *names[] = {"FurCamFreze", "FurCamTorna", "FurCamTel"};
    QString exe = QDir(QCoreApplication::applicationDirPath()).filePath(QLatin1String(names[std::clamp(mode, 0, 2)]));
#ifdef Q_OS_WIN
    exe += QStringLiteral(".exe");
#endif
    return exe;
}

int Launcher::modeForFile(const QString &path) {
    const QString suf = QFileInfo(path).suffix().toLower();
    if (suf == QLatin1String("fcam") || suf == QLatin1String("stl")) return Freze;
    if (suf == QLatin1String("tcam")) return Torna;
    return -1;
}

Launcher::Launcher(QWidget *parent) : QWidget(parent) {
    setWindowTitle(QStringLiteral("FurCam %1").arg(QApplication::applicationVersion()));
    resize(1280, 780);
    setObjectName(QStringLiteral("launcher"));
    setStyleSheet(QStringLiteral(
        "#launcher { background: palette(base); }"
        "QLabel#startTitle { font-size: 34px; font-weight: 300; }"
        "QLabel#startSub { font-size: 14px; color: palette(dark); }"
        "QLabel#startHead { font-size: 18px; color: palette(link); margin-top: 10px; }"
        "QPushButton.modeTile { text-align: left; padding: 12px 16px; font-size: 17px; border: 1px solid palette(mid);"
        " background: palette(button); min-width: 330px; }"
        "QPushButton.modeTile:hover, QPushButton.smallTile:hover { background: palette(highlight); color: palette(highlighted-text); }"
        "QPushButton.smallTile { text-align: left; padding: 8px 16px; font-size: 14px; border: 1px solid palette(mid);"
        " background: palette(button); min-width: 330px; }"
        "QListWidget { border: 1px solid palette(mid); font-size: 14px; }"
        "QListWidget::item { padding: 6px; }"));

    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(44, 28, 44, 28);
    auto *top = new QHBoxLayout;
    auto *logo = new QLabel;
    logo->setPixmap(QIcon(QStringLiteral(":/furcam-logo.png")).pixmap(QSize(72, 72), devicePixelRatioF()));
    top->addWidget(logo);
    auto *tv = new QVBoxLayout;
    auto *title = new QLabel(QStringLiteral("FurCam"));
    title->setObjectName(QStringLiteral("startTitle"));
    auto *sub = new QLabel(QStringLiteral("Başlangıç  ·  sürüm %1").arg(QApplication::applicationVersion()));
    sub->setObjectName(QStringLiteral("startSub"));
    tv->addWidget(title);
    tv->addWidget(sub);
    top->addLayout(tv);
    top->addStretch(1);
    outer->addLayout(top);

    auto *cols = new QHBoxLayout;
    cols->setSpacing(30);
    outer->addLayout(cols, 1);
    auto head = [](const QString &t) {
        auto *l = new QLabel(t);
        l->setObjectName(QStringLiteral("startHead"));
        return l;
    };
    auto tile = [this](const QIcon &ic, const QString &t, const QString &sub, const char *cls, int iconSize, auto &&fn) {
        auto *b = new QPushButton(ic, t + QStringLiteral("\n") + sub);
        b->setProperty("class", QLatin1String(cls));
        b->setIconSize(QSize(iconSize, iconSize));
        b->setCursor(Qt::PointingHandCursor);
        connect(b, &QPushButton::clicked, this, fn);
        return b;
    };

    // ---- Yeni ----
    auto *c1 = new QVBoxLayout;
    c1->setSpacing(10);
    c1->addWidget(head(QStringLiteral("Yeni")));
    c1->addWidget(tile(modeIcon(Freze), QStringLiteral("Freze"), QStringLiteral("Wellon VMC 1160 · Mitsubishi M80 · 4. eksen"), "modeTile", 64,
                       [this] { launch(Freze, {QStringLiteral("--yeni")}); }));
    c1->addWidget(tile(modeIcon(Torna), QStringLiteral("Torna"), QStringLiteral("SMEC SL2500BM · Fanuc 0i-TF Plus · C ekseni"), "modeTile", 64,
                       [this] { launch(Torna); }));
    c1->addWidget(tile(modeIcon(Tel), QStringLiteral("Tel Erozyon"), QStringLiteral("Sodick VZ300L · Mitsubishi FX30"), "modeTile", 64,
                       [this] { launch(Tel); }));
    c1->addWidget(head(QStringLiteral("Aç")));
    c1->addWidget(tile(QIcon(QStringLiteral(":/baslat-ac.png")), QStringLiteral("Proje Aç"), QStringLiteral("Freze (.fcam) veya Torna (.tcam) projesi"), "smallTile", 48,
                       [this] { openProjectDialog(); }));
    c1->addStretch(1);
    cols->addLayout(c1);

    // ---- Son Kullanılan Dosyalar ----
    auto *c2 = new QVBoxLayout;
    c2->addWidget(head(QStringLiteral("Son Kullanılan Dosyalar")));
    m_files = new QListWidget;
    m_files->setIconSize(QSize(kThumbSize, kThumbSize));
    connect(m_files, &QListWidget::itemClicked, this, [this](QListWidgetItem *it) {
        const QString path = it->data(Qt::UserRole).toString();
        if (path.isEmpty()) return;
        launch(it->data(kRoleMode).toInt(), {path});
    });
    c2->addWidget(m_files, 1);
    cols->addLayout(c2, 3);

    // ---- Son Kullanılan Klasörler ----
    auto *c3 = new QVBoxLayout;
    c3->addWidget(head(QStringLiteral("Son Kullanılan Klasörler")));
    m_dirs = new QListWidget;
    m_dirs->setIconSize(QSize(24, 24));
    connect(m_dirs, &QListWidget::itemClicked, this, [this](QListWidgetItem *it) { openFromFolder(it->data(Qt::UserRole).toString()); });
    c3->addWidget(m_dirs, 1);
    cols->addLayout(c3, 2);

    refresh();
}

void Launcher::refresh() {
    struct R { QString path; int mode; QDateTime t; };
    std::vector<R> all;
    for (int m = 0; m < 3; ++m) {
        const QStringList l = recent::list(QLatin1String(kRecentKeys[m]));
        for (const QString &p : l) all.push_back({p, m, QFileInfo(p).lastRead()});
    }
    // en son kullanılan üstte (listeler kendi içinde sıralı; programlar arası dosya erişim zamanına göre)
    std::stable_sort(all.begin(), all.end(), [](const R &a, const R &b) { return a.t > b.t; });
    m_files->clear();
    m_dirs->clear();
    QStringList dirs;
    for (const R &r : all) {
        const QFileInfo fi(r.path);
        auto *it = new QListWidgetItem(modeIcon(r.mode),
                                       QStringLiteral("%1   [%2]\n%3  ·  %4")
                                           .arg(fi.fileName(), QLatin1String(kModeNames[r.mode]), QDir::toNativeSeparators(fi.absolutePath()),
                                                fi.lastModified().toString(QStringLiteral("dd.MM.yyyy HH:mm"))));
        it->setData(Qt::UserRole, r.path);
        it->setData(kRoleMode, r.mode);
        it->setToolTip(QStringLiteral("%1 ile aç: %2").arg(QLatin1String(kModeNames[r.mode]), QDir::toNativeSeparators(r.path)));
        m_files->addItem(it);
        queueThumbnail(r.path);
        if (!dirs.contains(fi.absolutePath())) dirs << fi.absolutePath();
        if (m_files->count() >= 20) break;
    }
    if (all.empty()) {
        auto *it = new QListWidgetItem(QStringLiteral("Henüz dosya açılmadı."));
        it->setFlags(Qt::NoItemFlags);
        m_files->addItem(it);
    }
    for (const QString &d : dirs) {
        auto *it = new QListWidgetItem(style()->standardIcon(QStyle::SP_DirIcon), QDir::toNativeSeparators(d));
        it->setData(Qt::UserRole, d);
        m_dirs->addItem(it);
    }
}

// Parça önizlemesi: dosya değişmedikçe diskteki kopyası kullanılır. Yoksa ayrı süreçte (FurCam --onizleme) sırayla
// çizilir; o sırada programın simgesi görünür. Büyük ya da bozuk dosya başlangıç ekranını bekletmez, çökertmez.
void Launcher::queueThumbnail(const QString &path) {
    const QFileInfo fi(path);
    const int px = int(std::lround(kThumbSize * devicePixelRatioF()));
    const QByteArray key = QStringLiteral("%1|%2|%3|%4|%5").arg(fi.absoluteFilePath()).arg(fi.lastModified().toMSecsSinceEpoch()).arg(fi.size()).arg(px)
                               .arg(QApplication::applicationVersion()).toUtf8();
    const QDir dir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + QStringLiteral("/onizleme"));
    const QString png = dir.filePath(QString::fromLatin1(QCryptographicHash::hash(key, QCryptographicHash::Sha1).toHex()) + QStringLiteral(".png"));
    if (setThumbnail(path, png)) return;
    dir.mkpath(QStringLiteral("."));
    m_thumbQueue.push_back({path, png});
    nextThumbnail();
}

void Launcher::nextThumbnail() {
    if (m_thumbProc || m_thumbQueue.isEmpty()) return;
    const auto [path, png] = m_thumbQueue.takeFirst();
    m_thumbProc = new QProcess(this);
    auto done = [this, path = path, png = png] {
        if (!m_thumbProc) return;
        const bool ok = m_thumbProc->exitStatus() == QProcess::NormalExit && m_thumbProc->exitCode() == 0;
        m_thumbProc->deleteLater();
        m_thumbProc = nullptr;
        if (ok) setThumbnail(path, png);
        nextThumbnail();
    };
    connect(m_thumbProc, &QProcess::finished, this, done);
    connect(m_thumbProc, &QProcess::errorOccurred, this, [done](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) done();
    });
    m_thumbProc->start(QCoreApplication::applicationFilePath(),
                       {QStringLiteral("--onizleme"), path, png, QString::number(int(std::lround(kThumbSize * devicePixelRatioF())))});
}

bool Launcher::setThumbnail(const QString &path, const QString &png) {
    QPixmap pm(png);
    if (pm.isNull()) return false;
    pm.setDevicePixelRatio(devicePixelRatioF());
    for (int i = 0; i < m_files->count(); ++i)
        if (m_files->item(i)->data(Qt::UserRole).toString() == path) m_files->item(i)->setIcon(QIcon(pm));
    return true;
}

Launcher::~Launcher() {
    if (!m_thumbProc) return;
    m_thumbProc->disconnect(this);
    m_thumbProc->kill();
    m_thumbProc->waitForFinished(2000);
}

bool Launcher::launch(int mode, const QStringList &args) {
    const QString exe = exePath(mode);
    if (!QFileInfo::exists(exe) || !QProcess::startDetached(exe, args, QFileInfo(exe).absolutePath())) {
        QMessageBox::warning(this, windowTitle(), QStringLiteral("%1 başlatılamadı:\n%2").arg(QLatin1String(kModeNames[std::clamp(mode, 0, 2)]), QDir::toNativeSeparators(exe)));
        return false;
    }
    close();
    return true;
}

void Launcher::openFile(const QString &path) {
    const int m = modeForFile(path);
    if (m >= 0) {
        launch(m, {path});
        return;
    }
    // STEP / IGES / DXF / DWG: hangi programda açılacağını sor
    const QString suf = QFileInfo(path).suffix().toLower();
    const bool drawing = suf == QLatin1String("dxf") || suf == QLatin1String("dwg");
    QMenu menu(this);
    QAction *f = menu.addAction(modeIcon(Freze), QStringLiteral("Freze ile aç"));
    QAction *t = menu.addAction(modeIcon(Torna), QStringLiteral("Torna ile aç"));
    QAction *w = drawing ? menu.addAction(modeIcon(Tel), QStringLiteral("Tel Erozyon ile aç")) : nullptr;
    QAction *chosen = menu.exec(QCursor::pos());
    if (chosen == f) launch(Freze, {path});
    else if (chosen == t) launch(Torna, {path});
    else if (w && chosen == w) launch(Tel, {path});
}

void Launcher::openProjectDialog() {
    const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("Proje aç"), QSettings().value(QStringLiteral("launcher/dir")).toString(),
                                                      QStringLiteral("FurCam projeleri (*.fcam *.tcam);;Freze projesi (*.fcam);;Torna projesi (*.tcam)"));
    if (path.isEmpty()) return;
    QSettings().setValue(QStringLiteral("launcher/dir"), QFileInfo(path).absolutePath());
    openFile(path);
}

void Launcher::openFromFolder(const QString &dir) {
    const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("Dosya aç"), dir,
                                                      QStringLiteral("FurCam dosyaları (*.fcam *.tcam *.step *.stp *.igs *.iges *.stl *.dxf *.dwg);;Tüm dosyalar (*)"));
    if (!path.isEmpty()) openFile(path);
}

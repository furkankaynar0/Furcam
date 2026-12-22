#include "Launcher.h"
#include "RecentFiles.h"
#include "RibbonIcons.h"
#include "Thumbnail.h"

#include <QApplication>
#include <QCoreApplication>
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
#include <QPointer>
#include <QPushButton>
#include <QSettings>
#include <QStyle>
#include <QThreadPool>
#include <QVBoxLayout>

namespace {
const char *kRecentKeys[] = {"recent/files", "torna/recent", "tel/recent"};
const char *kModeNames[] = {"Freze", "Torna", "Tel Erozyon"};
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
        "QLabel#startSub { font-size: 14px; color: palette(mid); }"
        "QLabel#startHead { font-size: 18px; color: palette(link); margin-top: 10px; }"
        "QPushButton.modeTile { text-align: left; padding: 16px 18px; font-size: 17px; border: 1px solid palette(mid);"
        " background: palette(button); min-width: 330px; }"
        "QPushButton.modeTile:hover, QPushButton.smallTile:hover { background: palette(highlight); color: palette(highlighted-text); }"
        "QPushButton.smallTile { text-align: left; padding: 10px 14px; font-size: 14px; border: 1px solid palette(mid);"
        " background: palette(button); min-width: 330px; }"
        "QListWidget { border: 1px solid palette(mid); font-size: 14px; }"
        "QListWidget::item { padding: 6px; }"));

    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(44, 28, 44, 28);
    auto *top = new QHBoxLayout;
    auto *logo = new QLabel;
    logo->setPixmap(QPixmap(QStringLiteral(":/furcam-logo.png")).scaled(72, 72, Qt::KeepAspectRatio, Qt::SmoothTransformation));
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
    auto tile = [this](Cmd ic, const QString &t, const QString &sub, const char *cls, int iconSize, auto &&fn) {
        auto *b = new QPushButton(cmdIcon(ic), t + QStringLiteral("\n") + sub);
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
    c1->addWidget(tile(Cmd::Machine, QStringLiteral("Freze"), QStringLiteral("Wellon VMC 1160 · Mitsubishi M80 · 4. eksen"), "modeTile", 44,
                       [this] { launch(Freze, {QStringLiteral("--yeni")}); }));
    c1->addWidget(tile(Cmd::Part, QStringLiteral("Torna"), QStringLiteral("SMEC SL2500BM · Fanuc 0i-TF Plus · C ekseni"), "modeTile", 44,
                       [this] { launch(Torna); }));
    c1->addWidget(tile(Cmd::FeatWire, QStringLiteral("Tel Erozyon"), QStringLiteral("Sodick VZ300L · Mitsubishi FX30"), "modeTile", 44,
                       [this] { launch(Tel); }));
    c1->addWidget(head(QStringLiteral("Aç")));
    c1->addWidget(tile(Cmd::Open, QStringLiteral("Proje Aç"), QStringLiteral("Freze (.fcam) veya Torna (.tcam) projesi"), "smallTile", 30,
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
    const Cmd icons[3] = {Cmd::Machine, Cmd::Part, Cmd::FeatWire};
    for (const R &r : all) {
        const QFileInfo fi(r.path);
        auto *it = new QListWidgetItem(cmdIcon(icons[r.mode]),
                                       QStringLiteral("%1   [%2]\n%3  ·  %4")
                                           .arg(fi.fileName(), QLatin1String(kModeNames[r.mode]), QDir::toNativeSeparators(fi.absolutePath()),
                                                fi.lastModified().toString(QStringLiteral("dd.MM.yyyy HH:mm"))));
        it->setData(Qt::UserRole, r.path);
        it->setData(kRoleMode, r.mode);
        it->setToolTip(QStringLiteral("%1 ile aç: %2").arg(QLatin1String(kModeNames[r.mode]), QDir::toNativeSeparators(r.path)));
        m_files->addItem(it);
        loadThumbnail(r.path);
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

// Parça önizlemesi arka planda hazırlanır; hazır olana kadar programın simgesi görünür
void Launcher::loadThumbnail(const QString &path) {
    const int px = int(kThumbSize * devicePixelRatioF());
    const qreal dpr = devicePixelRatioF();
    QPointer<Launcher> self(this);
    QThreadPool::globalInstance()->start([self, path, px, dpr] {
        QImage img = thumb::forFile(path, px);
        if (img.isNull()) return;
        img.setDevicePixelRatio(dpr);
        QMetaObject::invokeMethod(qApp, [self, path, img] {
            if (!self) return;
            for (int i = 0; i < self->m_files->count(); ++i)
                if (self->m_files->item(i)->data(Qt::UserRole).toString() == path) self->m_files->item(i)->setIcon(QIcon(QPixmap::fromImage(img)));
        });
    });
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
    QAction *f = menu.addAction(cmdIcon(Cmd::Machine), QStringLiteral("Freze ile aç"));
    QAction *t = menu.addAction(cmdIcon(Cmd::Part), QStringLiteral("Torna ile aç"));
    QAction *w = drawing ? menu.addAction(cmdIcon(Cmd::FeatWire), QStringLiteral("Tel Erozyon ile aç")) : nullptr;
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

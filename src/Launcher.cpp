#include "Launcher.h"
#include "Art.h"
#include "RecentFiles.h"
#include "Theme.h"
#include "Updater.h"

#include <QApplication>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QProcess>
#include <QPushButton>
#include <QEventLoop>
#include <QScrollBar>
#include <QSettings>
#include <QStandardPaths>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>
#include <cstdio>
#include <cmath>

namespace {
const char *kRecentKeys[] = {"recent/files", "torna/recent", "tel/recent"};
const char *kModeNames[] = {"Freze", "Torna", "Tel Erozyon"};
// Başlangıç ekranı simgeleri (resources/baslat-*.svg kaynaklarından)
const char *kModeIcons[] = {":/baslat-freze.png", ":/baslat-torna.png", ":/baslat-tel.png"};
QIcon modeIcon(int mode) { return QIcon(QLatin1String(kModeIcons[std::clamp(mode, 0, 2)])); }
constexpr int kRoleMode = Qt::UserRole + 1;
constexpr int kThumbSize = 88;  // listedeki parça önizlemesi (piksel)
const char *kModePictures[] = {":/kart-freze.png", ":/kart-torna.png", ":/kart-tel.png"};
const char *kModeTags[] = {"Freze", "Torna", "Tel"};
// Program renkleri: Freze turuncu, Torna yeşil, Tel Erozyon mavi
const QColor kModeColors[] = {QColor(0xC4500C), QColor(0x0B7A6B), QColor(0x1D5FC4)};

QColor mix(const QColor &a, const QColor &b, double t) {
    return QColor::fromRgbF(float(a.redF() + (b.redF() - a.redF()) * t), float(a.greenF() + (b.greenF() - a.greenF()) * t),
                            float(a.blueF() + (b.blueF() - a.blueF()) * t));
}

QFont condensedFont(int px) {
    QFont f(art::condensed());
    f.setPixelSize(px);
    f.setBold(true);
    return f;
}

// Büyük program kartı: üstte 3B resim, altta program simgesi, adı ve tezgahlar
class ModeCard : public QPushButton {
public:
    ModeCard(int mode, const QString &machine, const QString &detail) : m_mode(mode), m_machine(machine), m_detail(detail), m_pic(QLatin1String(kModePictures[mode])) {
        setCursor(Qt::PointingHandCursor);
        setMinimumSize(300, 230);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        setAccessibleName(QLatin1String(kModeNames[mode]));
        setText(QLatin1String(kModeNames[mode]));
    }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        const QPalette &pal = palette();
        const QColor base = currentTheme().ribbon.field, accent = kModeColors[m_mode];  // düğme stili renk geçişli: paletten düz renk gelmez
        const bool dark = currentTheme().dark, hot = underMouse() || hasFocus();
        const QRectF r = QRectF(rect()).adjusted(1, 1, -1, -1);
        QPainterPath card;
        card.addRoundedRect(r, 14, 14);
        p.save();
        p.setClipPath(card);
        p.fillRect(r, base);
        const int footH = 88;
        const QRectF top(r.left(), r.top(), r.width(), r.height() - footH);
        QRadialGradient g(top.center(), top.width() * 0.7);
        g.setColorAt(0, mix(base, accent, dark ? 0.10 : 0.03));
        g.setColorAt(1, mix(base, accent, (dark ? 0.32 : 0.24) + (hot ? 0.08 : 0)));
        p.fillRect(top, g);
        // resim kutuya sığar; Torna aynası sol kenardan girer
        const double k = std::min(top.width() / m_pic.width(), top.height() / m_pic.height()) * (m_mode == Launcher::Torna ? 1.12 : 1.06);
        const QSizeF sz(m_pic.width() * k, m_pic.height() * k);
        const double x = m_mode == Launcher::Torna ? top.left() : top.center().x() - sz.width() / 2;
        const double y = m_mode == Launcher::Torna ? top.top() : top.center().y() - sz.height() / 2;
        p.setClipRect(top, Qt::IntersectClip);
        p.drawPixmap(QRectF(QPointF(x, y), sz), m_pic, QRectF(m_pic.rect()));
        p.restore();

        const QRectF foot(r.left() + 18, top.bottom(), r.width() - 36, footH);
        modeIcon(m_mode).paint(&p, QRect(int(foot.left()), int(foot.top() + 18), 52, 52));
        const double tx = foot.left() + 68, tw = foot.right() - tx;
        p.setPen(currentTheme().ribbon.text);
        p.setFont(condensedFont(24));
        p.drawText(QRectF(tx, foot.top() + 8, tw, 32), Qt::AlignLeft | Qt::AlignVCenter, text());
        QFont f = font();
        f.setPixelSize(13);
        const QFontMetrics fm(f);
        p.setFont(f);
        p.drawText(QRectF(tx, foot.top() + 40, tw, 18), Qt::AlignLeft | Qt::AlignVCenter, fm.elidedText(m_machine, Qt::ElideRight, int(tw)));
        p.setPen(pal.color(QPalette::Dark));
        p.drawText(QRectF(tx, foot.top() + 58, tw, 18), Qt::AlignLeft | Qt::AlignVCenter, fm.elidedText(property("opening").toBool() ? QStringLiteral("Açılıyor...") : m_detail, Qt::ElideRight, int(tw)));
        p.setPen(QPen(hot ? accent : pal.color(QPalette::Mid), hot ? 2 : 1));
        p.setBrush(Qt::NoBrush);
        p.drawPath(card);
    }
    void enterEvent(QEnterEvent *e) override { QPushButton::enterEvent(e); update(); }
    void leaveEvent(QEvent *e) override { QPushButton::leaveEvent(e); update(); }

private:
    int m_mode;
    QString m_machine, m_detail;
    QPixmap m_pic;
};

constexpr int kRoleName = Qt::UserRole + 2;
constexpr int kRoleInfo = Qt::UserRole + 3;

// Son dosya satırı: parça önizlemesi, ad, yer ve tarih, sağda program etiketi
class FileDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const override {
        const auto *v = qobject_cast<const QListView *>(parent());
        return v && v->gridSize().isValid() ? v->gridSize() : QSize(300, kThumbSize + 10);
    }
    void paint(QPainter *p, const QStyleOptionViewItem &o, const QModelIndex &ix) const override {
        const QString name = ix.data(kRoleName).toString();
        if (name.isEmpty()) return QStyledItemDelegate::paint(p, o, ix);
        p->save();
        p->setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        const QPalette &pal = o.palette;
        const QRect r = o.rect.adjusted(2, 2, -10, -3);
        if (o.state & QStyle::State_MouseOver) {
            p->setPen(Qt::NoPen);
            p->setBrush(pal.color(QPalette::Highlight));
            p->drawRoundedRect(r, 9, 9);
        }
        p->setPen(pal.color(QPalette::Mid));
        p->drawLine(r.left(), o.rect.bottom(), r.right(), o.rect.bottom());
        const QRect th(r.left() + 6, r.top(), kThumbSize + 14, r.height());
        ix.data(Qt::DecorationRole).value<QIcon>().paint(p, th);
        const int mode = std::clamp(ix.data(kRoleMode).toInt(), 0, 2);
        const QString tag = QLatin1String(kModeTags[mode]);
        QFont tf = condensedFont(14);
        const int tagW = QFontMetrics(tf).horizontalAdvance(tag) + 20;
        const QRectF tr(r.right() - tagW - 6, r.center().y() - 13, tagW, 26);
        const QColor base = currentTheme().palette.color(QPalette::Base), c = kModeColors[mode];  // listenin kendi zemini saydam
        p->setPen(Qt::NoPen);
        p->setBrush(mix(base, c, currentTheme().dark ? 0.45 : 0.13));
        p->drawRoundedRect(tr, 7, 7);
        p->setPen(currentTheme().dark ? QColor(Qt::white) : c);
        p->setFont(tf);
        p->drawText(tr, Qt::AlignCenter, tag);
        const int tx = th.right() + 12, tw = int(tr.left()) - tx - 10;
        QFont nf = o.font;
        nf.setPixelSize(15);
        nf.setBold(true);
        p->setFont(nf);
        p->setPen(pal.color(QPalette::Text));
        p->drawText(QRect(tx, r.center().y() - 22, tw, 22), Qt::AlignLeft | Qt::AlignVCenter, QFontMetrics(nf).elidedText(name, Qt::ElideMiddle, tw));
        QFont sf = o.font;
        sf.setPixelSize(13);
        p->setFont(sf);
        p->setPen(pal.color(QPalette::Dark));
        p->drawText(QRect(tx, r.center().y() + 2, tw, 20), Qt::AlignLeft | Qt::AlignVCenter,
                    QFontMetrics(sf).elidedText(ix.data(kRoleInfo).toString(), Qt::ElideMiddle, tw));
        p->restore();
    }
};

QString niceDate(const QDateTime &t) {
    const qint64 days = t.date().daysTo(QDate::currentDate());
    if (days == 0) return QStringLiteral("bugün ") + t.toString(QStringLiteral("HH:mm"));
    if (days == 1) return QStringLiteral("dün ") + t.toString(QStringLiteral("HH:mm"));
    return t.toString(QStringLiteral("dd.MM.yyyy HH:mm"));
}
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
    if (suf == QLatin1String("telcam")) return Tel;
    return -1;
}

Launcher::Launcher(QWidget *parent) : QWidget(parent) {
    setWindowTitle(QStringLiteral("FurCam %1").arg(QApplication::applicationVersion()));
    resize(1280, 820);
    setObjectName(QStringLiteral("launcher"));
    applyStyle();

    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(36, 22, 36, 22);
    outer->setSpacing(18);
    auto *top = new QHBoxLayout;
    top->setSpacing(12);
    auto *logo = new QLabel;
    logo->setPixmap(QIcon(QStringLiteral(":/furcam-logo.png")).pixmap(QSize(48, 48), devicePixelRatioF()));
    top->addWidget(logo);
    auto *title = new QLabel(QStringLiteral("FurCam"));
    title->setObjectName(QStringLiteral("startTitle"));
    auto *ver = new QLabel(QStringLiteral("sürüm %1").arg(QApplication::applicationVersion()));
    ver->setObjectName(QStringLiteral("startSub"));
    top->addWidget(title);
    top->addWidget(ver, 0, Qt::AlignBottom);
    top->addStretch(1);
    auto *open = new QPushButton(art::line(QStringLiteral("folder-open")), QStringLiteral("Proje aç"));
    open->setToolTip(QStringLiteral("Freze (.fcam), Torna (.tcam) veya Tel Erozyon (.telcam) projesi"));
    connect(open, &QPushButton::clicked, this, [this] { openProjectDialog(); });
    // Tema burada da seçilir; üç program aynı ayarı kullanır
    auto *theme = new QPushButton(art::line(QStringLiteral("palette")), QStringLiteral("Tema"));
    auto *tm = new QMenu(theme);
    for (int i = 0; i < int(themes().size()); ++i) {
        const Theme &t = themes()[size_t(i)];
        connect(tm->addAction(themeSwatch(t), t.name), &QAction::triggered, this, [this, i] {
            QSettings().setValue(QStringLiteral("ui/theme"), i);
            applyAppTheme(themes()[size_t(i)]);
            applyStyle();
        });
    }
    theme->setMenu(tm);
    for (QPushButton *b : {open, theme}) {
        b->setMinimumHeight(38);
        b->setIconSize(QSize(20, 20));
        top->addWidget(b);
    }
    outer->addLayout(top);

    // ---- Yeni sürüm haberi: varsa üstte turuncu şerit ----
    m_updater = new Updater(this);
    auto *news = new QPushButton;
    news->setObjectName(QStringLiteral("news"));
    news->setCursor(Qt::PointingHandCursor);
    news->hide();
    outer->addWidget(news);
    connect(news, &QPushButton::clicked, m_updater, &Updater::openDialog);
    connect(m_updater, &Updater::available, news, [news, this](const QString &v) {
        news->setText(QStringLiteral("FurCam %1 yayında. %2").arg(v, m_updater->release().notes.isEmpty() ? QStringLiteral("İndirip kurmak için tıklayın.") : m_updater->release().notes.first() + QStringLiteral("   İndir ve kur  ›")));
        news->show();
    });
    m_updater->startQuietly();
    if (const QByteArray demo = qgetenv("FURCAM_UPDATE_DEMO"); !demo.isEmpty()) m_updater->feed(demo, false);  // ekran görüntüsü

    // ---- Programlar ----
    auto *cards = new QHBoxLayout;
    cards->setSpacing(18);
    auto card = [&](int mode, const QString &machine, const QString &detail, const QStringList &args) {
        auto *c = new ModeCard(mode, machine, detail);
        connect(c, &QPushButton::clicked, this, [this, mode, args] { launch(mode, args); });
        cards->addWidget(c, 1);
        m_cards.push_back(c);
    };
    card(Freze, QStringLiteral("Wellon VMC 1160"), QStringLiteral("Mitsubishi M80, 4. eksen"), {QStringLiteral("--yeni")});
    card(Torna, QStringLiteral("SMEC SL2500BM"), QStringLiteral("Fanuc 0i-TF Plus, C ekseni"), {});
    card(Tel, QStringLiteral("Mitsubishi FX30, Sodick VZ300L"), QStringLiteral("2 ve 4 eksen kesim"), {});
    outer->addLayout(cards, 5);

    auto *cols = new QHBoxLayout;
    cols->setSpacing(24);
    outer->addLayout(cols, 4);
    auto head = [](const QString &t) {
        auto *l = new QLabel(t);
        l->setObjectName(QStringLiteral("startHead"));
        return l;
    };

    // ---- Son dosyalar: iki sütun ----
    auto *c2 = new QVBoxLayout;
    auto *fh = new QHBoxLayout;
    fh->addWidget(head(QStringLiteral("Son dosyalar")));
    fh->addStretch(1);
    auto *search = new QLineEdit;
    search->setPlaceholderText(QStringLiteral("Dosya ara"));
    search->setClearButtonEnabled(true);
    search->addAction(art::line(QStringLiteral("search")), QLineEdit::LeadingPosition);
    search->setFixedWidth(230);
    fh->addWidget(search);
    c2->addLayout(fh);
    m_files = new QListWidget;
    m_files->setIconSize(QSize(kThumbSize, kThumbSize));
    m_files->setItemDelegate(new FileDelegate(m_files));
    m_files->setFlow(QListView::LeftToRight);
    m_files->setWrapping(true);
    m_files->setResizeMode(QListView::Adjust);
    m_files->setSelectionMode(QAbstractItemView::NoSelection);
    m_files->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_files->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_files->setMouseTracking(true);
    m_files->setCursor(Qt::PointingHandCursor);
    m_files->installEventFilter(this);
    connect(m_files, &QListWidget::itemClicked, this, [this](QListWidgetItem *it) {
        const QString path = it->data(Qt::UserRole).toString();
        if (path.isEmpty()) return;
        launch(it->data(kRoleMode).toInt(), {path});
    });
    connect(search, &QLineEdit::textChanged, this, [this](const QString &q) {
        for (int i = 0; i < m_files->count(); ++i) {
            QListWidgetItem *it = m_files->item(i);
            it->setHidden(!q.trimmed().isEmpty() && !it->data(Qt::UserRole).toString().contains(q.trimmed(), Qt::CaseInsensitive));
        }
    });
    c2->addWidget(m_files, 1);
    cols->addLayout(c2, 21);

    // ---- Klasörler ----
    auto *c3 = new QVBoxLayout;
    c3->addWidget(head(QStringLiteral("Klasörler")));
    c3->addSpacing(6);
    m_dirs = new QListWidget;
    m_dirs->setObjectName(QStringLiteral("dirs"));
    m_dirs->setIconSize(QSize(20, 20));
    m_dirs->setTextElideMode(Qt::ElideMiddle);
    m_dirs->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_dirs->setCursor(Qt::PointingHandCursor);
    connect(m_dirs, &QListWidget::itemClicked, this, [this](QListWidgetItem *it) { openFromFolder(it->data(Qt::UserRole).toString()); });
    c3->addWidget(m_dirs, 1);
    cols->addLayout(c3, 10);

    refresh();
}

void Launcher::applyStyle() {
    setStyleSheet(QStringLiteral(
        "#launcher { background: %2; }"
        "QLabel#startTitle { font-family: '%1'; font-size: 32px; font-weight: bold; }"
        "QLabel#startSub { font-size: 13px; color: palette(dark); }"
        "QLabel#startHead { font-family: '%1'; font-size: 20px; font-weight: bold; }"
        "QPushButton#news { background: %3; color: white; border: none; border-radius: 9px; padding: 10px 16px; font-size: 15px; font-weight: bold; text-align: left; }"
        "QListWidget { border: none; background: transparent; font-size: 14px; }"
        "QListWidget#dirs::item { padding: 11px 4px; border-bottom: 1px solid palette(mid); }"
        "QListWidget#dirs::item:hover { background: palette(highlight); color: palette(highlighted-text); }").arg(art::condensed(), currentTheme().ribbon.bg.name(), currentTheme().ribbon.accent.name()));
}

void Launcher::refresh() {
    m_recentKey = recentKey();
    m_thumbQueue.clear();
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
        auto *it = new QListWidgetItem(modeIcon(r.mode), QString());
        it->setData(kRoleName, fi.fileName());
        it->setData(kRoleInfo, QStringLiteral("%1, %2").arg(QDir(fi.absolutePath()).dirName(), niceDate(fi.lastModified())));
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
        auto *it = new QListWidgetItem(art::line(QStringLiteral("folder-open")), QDir::toNativeSeparators(d));
        it->setToolTip(QDir::toNativeSeparators(d));
        it->setData(Qt::UserRole, d);
        m_dirs->addItem(it);
    }
}

// Son dosyalar her zaman iki eşit sütun. Genişlik listenin dış ölçüsünden ve kaydırma çubuğunun yeri hep ayrılarak hesaplanır:
// iç alana bakılırsa çubuk görünüp kayboldukça dizilim değişir, dizilim değiştikçe çubuk görünüp kaybolur ve liste durmadan oynar.
bool Launcher::eventFilter(QObject *o, QEvent *e) {
    if (m_files && o == m_files && (e->type() == QEvent::Resize || e->type() == QEvent::StyleChange)) {
        const int bar = m_files->verticalScrollBar()->sizeHint().width();
        const QSize g(std::max(1, (m_files->contentsRect().width() - bar - 4) / 2), kThumbSize + 10);
        if (g != m_files->gridSize()) m_files->setGridSize(g);
    }
    return QWidget::eventFilter(o, e);
}

int Launcher::testFileList() {
    // Boyutlanma ve yeniden dizilim olaylarını sayar: pencere durağanken hiç olmamalı
    struct Counter : QObject {
        int n = 0;
        bool eventFilter(QObject *, QEvent *e) override {
            if (e->type() == QEvent::Resize) ++n;
            return false;
        }
    } moves;
    m_files->viewport()->installEventFilter(&moves);
    const auto spin = [](int ms) {
        QEventLoop l;
        QTimer::singleShot(ms, &l, &QEventLoop::quit);
        l.exec();
    };
    int bad = 0;
    show();
    for (int count : {1, 2, 3, 4, 5, 6, 8, 11, 20}) {
        m_files->clear();
        for (int i = 0; i < count; ++i) {
            auto *it = new QListWidgetItem(modeIcon(0), QString());
            it->setData(kRoleName, QStringLiteral("parca %1.step").arg(i));
            m_files->addItem(it);
        }
        for (const QSize &sz : {QSize(1280, 700), QSize(1280, 760), QSize(1280, 820), QSize(1400, 900), QSize(1600, 860), QSize(1920, 1040)}) {
            resize(sz);
            // Geç gelen tek bir boyut olayı oynama değildir; durmadan yinelenirse sayaç hiç sıfırda kalmaz
            spin(25);
            for (int k = 0; k < 10; ++k) {
                moves.n = 0;
                spin(35);
                if (moves.n == 0) break;
            }
            const bool two = count < 2 || (m_files->visualItemRect(m_files->item(1)).left() > m_files->visualItemRect(m_files->item(0)).left() &&
                                           m_files->visualItemRect(m_files->item(1)).right() <= m_files->viewport()->width());
            if (moves.n > 0 || !two) {
                ++bad;
                fprintf(stderr, "son dosyalar: %d dosya, pencere %dx%d: %d oynama, iki sutun %s\n", count, sz.width(), sz.height(), moves.n, two ? "evet" : "HAYIR");
            }
        }
    }
    m_files->viewport()->removeEventFilter(&moves);
    refresh();
    return bad;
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
    // Başlangıç ekranı açık kalır. Program birkaç saniyede açılır: kartta yazar ve ikinci tıklama ikinci pencere açmaz
    if (mode >= 0 && mode < int(m_cards.size())) {
        QPushButton *c = m_cards[size_t(mode)];
        c->setProperty("opening", true);
        c->setEnabled(false);
        c->update();
        QTimer::singleShot(3000, c, [c] {
            c->setProperty("opening", false);
            c->setEnabled(true);
            c->update();
        });
    }
    return true;
}

// Programlarda açılan dosyalar, bu ekrana dönülünce listeye gelir
void Launcher::changeEvent(QEvent *e) {
    QWidget::changeEvent(e);
    if (e->type() == QEvent::ActivationChange && isActiveWindow() && m_files && recentKey() != m_recentKey) refresh();
}

QString Launcher::recentKey() {
    QStringList k;
    for (const char *key : kRecentKeys)
        for (const QString &p : recent::list(QLatin1String(key))) k << p + QString::number(QFileInfo(p).lastModified().toMSecsSinceEpoch());
    return k.join(QLatin1Char('|'));
}

void Launcher::bringToFront() {
    if (isMinimized()) showNormal();
    else show();
    raise();
    activateWindow();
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
                                                      QStringLiteral("FurCam projeleri (*.fcam *.tcam *.telcam);;Freze projesi (*.fcam);;Torna projesi (*.tcam);;Tel erozyon projesi (*.telcam)"));
    if (path.isEmpty()) return;
    QSettings().setValue(QStringLiteral("launcher/dir"), QFileInfo(path).absolutePath());
    openFile(path);
}

void Launcher::openFromFolder(const QString &dir) {
    const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("Dosya aç"), dir,
                                                      QStringLiteral("FurCam dosyaları (*.fcam *.tcam *.telcam *.step *.stp *.igs *.iges *.stl *.dxf *.dwg);;Tüm dosyalar (*)"));
    if (!path.isEmpty()) openFile(path);
}

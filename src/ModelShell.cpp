// Modelleme bölümünün kabuğu: model ağacı, geri alma çubuğu, sol sekmeler, görünüş çubuğu, onay köşesi,
// seçimin yanında çıkan küçük çubuk ve S tuşunun komut kutusu
#include "ModelWorkspace.h"
#include "Art.h"
#include "Theme.h"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QFileInfo>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QScreen>
#include <QScrollBar>
#include <QSettings>
#include <QSlider>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace {
using MF = ModelFeature;
QString tr8(const char *s) { return QString::fromUtf8(s); }
const QColor kGreen(0x1B, 0x7F, 0x4B), kRed(0xC6, 0x28, 0x28);
const char *kPlanes[] = {"Üst düzlem", "Ön düzlem", "Yan düzlem"};
// Sade ağaç satırı: ok, küçük simge, ad
class TreeRow : public QWidget {
public:
    enum Mark { None, Plus, Minus };
    TreeRow(QIcon icon, QString name, QString dim, int level, Mark m, bool on, bool faded, bool error, bool head = false)
        : m_icon(std::move(icon)), m_name(std::move(name)), m_dim(std::move(dim)), m_level(level), m_mark(m), m_on(on), m_faded(faded), m_error(error), m_head(head) {
        setFixedHeight(head ? 32 : 27);
        setAttribute(Qt::WA_Hover);
        setCursor(Qt::PointingHandCursor);
    }
    std::function<void()> onClick, onMark, onDouble;
    std::function<void(QPoint)> onMenu;

protected:
    void paintEvent(QPaintEvent *) override {
        const RibbonColors &c = currentTheme().ribbon;
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        if (m_on || underMouse()) p.fillRect(rect(), m_on ? c.accentSoft : c.field);
        if (m_on) p.fillRect(QRect(0, 0, 3, height()), c.accentBright);
        double x = 10 + m_level * 20;
        const double cy = height() / 2.0;
        if (m_mark != None) {
            p.setPen(QPen(c.dim, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            if (m_mark == Plus) p.drawPolyline(QPolygonF({QPointF(x + 2, cy - 4), QPointF(x + 6, cy), QPointF(x + 2, cy + 4)}));
            else p.drawPolyline(QPolygonF({QPointF(x, cy - 2), QPointF(x + 4, cy + 2), QPointF(x + 8, cy - 2)}));
        }
        x += 14;
        p.setOpacity(m_faded ? 0.38 : 1);
        m_icon.paint(&p, QRect(int(x), int(cy) - 10, 26, 20));
        x += 33;
        QFont f(art::condensed());
        f.setPixelSize(m_head ? 16 : 15);
        f.setBold(m_head || m_on);
        p.setFont(f);
        p.setPen(m_error ? c.warn : c.text);
        const double w = QFontMetricsF(f).horizontalAdvance(m_name);
        p.drawText(QRectF(x, 0, width() - x - 6, height()), Qt::AlignVCenter, QFontMetricsF(f).elidedText(m_name, Qt::ElideRight, width() - x - 6));
        f.setBold(false);
        f.setPixelSize(13);
        p.setFont(f);
        p.setPen(c.dim);
        const QRectF r(x + w + 9, 0, width() - x - w - 17, height());
        if (r.width() > 24) p.drawText(r, Qt::AlignVCenter, QFontMetricsF(f).elidedText(m_dim, Qt::ElideRight, r.width()));
    }
    // İlk tık ağacı yeniden kurar, satır değişir: Qt çift tıkı kaçırır. Süreyi kendimiz tutarız.
    void mousePressEvent(QMouseEvent *e) override {
        static QString last;
        static quint64 when = 0;
        m_twice = e->button() == Qt::LeftButton && onDouble && last == m_name && e->timestamp() - when < quint64(QApplication::doubleClickInterval());
        last = m_twice || e->button() != Qt::LeftButton ? QString() : m_name;
        when = e->timestamp();
    }
    void mouseDoubleClickEvent(QMouseEvent *e) override { mousePressEvent(e); }
    void mouseReleaseEvent(QMouseEvent *e) override {
        if (!rect().contains(e->position().toPoint())) return;
        if (m_twice) {
            m_twice = false;
            return onDouble();
        }
        if (e->button() == Qt::RightButton) { if (onMenu) onMenu(e->globalPosition().toPoint()); }
        else if (m_mark != None && e->position().x() < 24 + m_level * 20 && onMark) onMark();
        else if (onClick) onClick();
    }
    QIcon m_icon;
    QString m_name, m_dim;
    int m_level;
    Mark m_mark;
    bool m_on, m_faded, m_error, m_head, m_twice = false;
};

// Geri alma çubuğu: sürüklenir, model o adıma kadar görünür
class RollBar : public QWidget {
public:
    RollBar(bool active) : m_active(active) {
        setFixedHeight(11);
        setCursor(Qt::SplitVCursor);
        setToolTip(tr8("Sürükle: model bu adıma kadar geri sarılır"));
    }
    std::function<void(int)> onDrop;   // ağaçtaki y

protected:
    void paintEvent(QPaintEvent *) override {
        const RibbonColors &c = currentTheme().ribbon;
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        p.setBrush(m_active ? c.accentBright : c.disabled);
        p.drawRoundedRect(QRectF(10, 4, width() - 20, 4), 2, 2);
        p.drawRoundedRect(QRectF(width() / 2.0 - 13, 1, 26, 10), 4, 4);
    }
    void mousePressEvent(QMouseEvent *) override { m_from = y(); }
    void mouseMoveEvent(QMouseEvent *e) override {
        move(x(), std::clamp(y() + int(e->position().y()) - 5, 0, std::max(0, parentWidget()->height() - height())));
        raise();
    }
    void mouseReleaseEvent(QMouseEvent *) override {
        if (std::abs(y() - m_from) > 3 && onDrop) onDrop(y() + 5);
        else move(x(), m_from);
    }
    int m_from = 0;
    bool m_active;
};


QPushButton *flatButton(const QString &icon, const QString &tip, QSize size, int px, const QColor &col = QColor()) {
    auto *b = new QPushButton(art::line(icon, col), QString());
    b->setObjectName(QStringLiteral("swBtn"));
    b->setToolTip(tip);
    b->setIconSize(QSize(px, px));
    b->setFixedSize(size);
    b->setFocusPolicy(Qt::NoFocus);
    return b;
}
}  // namespace

// ============================================================================================
// Sol taraf
// ============================================================================================
QWidget *ModelWorkspace::buildTabs() {
    auto *tabs = new QWidget;
    tabs->setObjectName(QStringLiteral("swTabs"));
    tabs->setAttribute(Qt::WA_StyledBackground, true);
    auto *l = new QHBoxLayout(tabs);
    l->setContentsMargins(8, 5, 8, 0);
    l->setSpacing(2);
    const char *ic[] = {"list-tree", "sliders-horizontal", "ruler"}, *n[] = {"Ağaç", "Ayar", "Ölçüler"},
               *tip[] = {"Model ağacı: düzlemler, çizimler ve adımlar", "Açık komutun ayarları", "Modelin bütün ölçüleri tek listede"};
    for (int i = 0; i < 3; ++i) {
        auto *b = new QPushButton(art::line(tr8(ic[i])), QStringLiteral(" ") + tr8(n[i]));
        b->setObjectName(QStringLiteral("swTab"));
        b->setToolTip(tr8(tip[i]));
        b->setCheckable(true);
        b->setFocusPolicy(Qt::NoFocus);
        connect(b, &QPushButton::clicked, this, [this, i] { setTab(i); });
        l->addWidget(b, 1);
        m_tabs[i] = b;
    }
    return tabs;
}

void ModelWorkspace::setTab(int t) {
    if (t == 1 && !m_edit) {
        emit message(tr8("Açık komut yok. Üstten bir komut seç ya da ağaçta bir adıma çift tıkla."));
        t = 0;
    }
    m_tab = t;
    if (t == 2) refreshDims();
    placeShell();
}

QWidget *ModelWorkspace::buildPanelBar() {
    auto *bar = new QWidget;
    bar->setObjectName(QStringLiteral("swBar"));
    bar->setAttribute(Qt::WA_StyledBackground, true);
    auto *l = new QHBoxLayout(bar);
    l->setContentsMargins(10, 5, 12, 5);
    l->setSpacing(4);
    auto *ok = flatButton(QStringLiteral("check"), tr8("Tamam (Enter)"), {40, 32}, 24, kGreen);
    auto *no = flatButton(QStringLiteral("x"), tr8("Vazgeç (Esc)"), {40, 32}, 24, kRed);
    connect(ok, &QPushButton::clicked, this, [this] { accept(); });
    connect(no, &QPushButton::clicked, this, &ModelWorkspace::cancel);
    l->addWidget(ok);
    l->addWidget(no);
    l->addStretch(1);
    return bar;
}

void ModelWorkspace::refreshTree() {
    m_view->refSel = m_edit ? m_edit : m_mark;
    if (!m_tree) return;
    const int scroll = m_treeScroll ? m_treeScroll->verticalScrollBar()->value() : 0;
    while (QLayoutItem *i = m_tree->takeAt(0)) {
        if (i->widget()) {
            i->widget()->hide();
            i->widget()->deleteLater();
        }
        delete i;
    }
    m_rows.clear();
    m_tree->setSpacing(0);
    // Çizim, onu ilk kullanan adımın altında durur
    std::map<int, std::vector<int>> under;
    std::set<int> child;
    for (const auto &f : m_model.features) {
        std::vector<int> use{f.integer("sketch"), f.integer("path")};
        for (const auto &v : f.p[QStringLiteral("sketches")].toArray()) use.push_back(v.toInt());
        for (int s : use)
            if (s && m_model.find(s) && child.insert(s).second) under[f.id].push_back(s);
    }
    auto put = [&](TreeRow *w) {
        m_tree->addWidget(w);
        return w;
    };
    put(new TreeRow(art::line(QStringLiteral("box")), m_fileName.isEmpty() ? tr8("Parça") : QFileInfo(m_fileName).completeBaseName(), QString(), 0, TreeRow::None, false, false, false, true));
    {
        const QString m = m_model.material.isEmpty() ? tr8("çelik") : m_model.material;
        auto *w = put(new TreeRow(art::line(QStringLiteral("layers")), tr8("Malzeme"), m, 0, TreeRow::None, false, false, false));
        w->setToolTip(tr8("Ağırlık bu malzemeye göre hesaplanır (%1 g/cm³). Değiştirmek için tıkla").arg(m_model.density()));
        auto pick = [this](QPoint g) {
            QMenu mn;
            for (const auto &x : SolidModel::materials()) {
                QAction *a = mn.addAction(QStringLiteral("%1   %2 g/cm³").arg(x.first).arg(x.second));
                a->setCheckable(true);
                a->setChecked(x.second == m_model.density());
                connect(a, &QAction::triggered, this, [this, n = x.first] {
                    if (m_edit && !accept()) return;
                    m_model.material = n == SolidModel::materials()[0].first ? QString() : n;
                    commit(tr8("Malzeme"));
                    refreshTree();
                    refreshCard();
                });
            }
            mn.exec(g);
        };
        w->onClick = [pick] { pick(QCursor::pos()); };
        w->onMenu = pick;
    }
    for (int i = 0; i < 3; ++i) {
        auto *w = put(new TreeRow(art::line(QStringLiteral("square")), tr8(kPlanes[i]), QString(), 0, TreeRow::None, m_view->planeSel == i, false, false));
        w->setToolTip(tr8("Tıkla: düzlemi göster. Çift tıkla: bu düzleme çizim aç"));
        w->onClick = [this, i] {
            if (m_choosing) return QTimer::singleShot(0, this, [this, i] { setPlane(i); });
            if (m_edit) return;
            m_mark = 0;
            m_view->setAccentFeature(0);
            m_view->selection.clear();
            m_view->planeSel = i;
            m_view->refreshColors();
            showContext(mapFromGlobal(QCursor::pos()), CtxPlane);
            QTimer::singleShot(0, this, [this] { refreshTree(); });
        };
        w->onDouble = [this, i] {
            if (m_edit) return;
            m_view->planeSel = i;
            QTimer::singleShot(0, this, [this] { newSketch(); });
        };
    }
    put(new TreeRow(art::line(QStringLiteral("crosshair")), tr8("Sıfır noktası"), QString(), 0, TreeRow::None, false, false, false));

    const int n = int(m_model.features.size()), stop = m_model.roll < 0 ? n : std::min(m_model.roll, n);
    bool drawn = false;
    auto bar = [&] {
        drawn = true;
        if (!n) return;
        auto *b = new RollBar(stop < n);
        b->onDrop = [this](int y) {
            int to = 0;
            for (const auto &r : m_rows)
                if (r.first->geometry().center().y() < y) to = std::max(to, r.second + 1);
            QTimer::singleShot(0, this, [this, to] { rollTo(to); });
        };
        m_tree->addWidget(b);
    };
    auto add = [&](const MF &f, int level) {
        const bool sk = f.type == MF::SketchF, guide = isGuide(f), err = m_model.errors.count(f.id) > 0;
        const int at = m_model.indexOf(f.id), id = f.id;
        QString name = f.name;
        if (sk && !f.sketch.empty() && f.sketch.freedom() > 0) name.prepend(QStringLiteral("(-) "));
        auto *w = put(new TreeRow(err ? art::line(QStringLiteral("triangle-alert"), currentTheme().ribbon.warn) : featureIcon(f), name, subtitle(f), level,
                                  !under.count(id) ? TreeRow::None : m_shut.count(id) ? TreeRow::Plus : TreeRow::Minus, id == m_edit || id == m_mark, at >= stop || (guide ? !sketchShown(f) : f.off), err));
        w->setToolTip(err ? subtitle(f) : f.sketch.empty() || !name.startsWith(QStringLiteral("(-)")) ? tr8("Tıkla: seç. Çift tıkla: düzenle. Sağ tık: diğer işler") : tr8("(-): çizimin ölçüsü eksik. Çift tıkla: düzenle"));
        w->onClick = [this, id] {
            if (m_edit) return;
            m_view->selection.clear();
            m_view->planeSel = -1;
            m_mark = id;
            m_view->refSel = id;
            m_view->setAccentFeature(id);
            showContext(mapFromGlobal(QCursor::pos()), CtxFeature);
            QTimer::singleShot(0, this, [this] {
                refreshTree();
                refreshCard();
            });
        };
        w->onDouble = [this, id] {
            if (m_edit == id) return setTab(1);
            QTimer::singleShot(0, this, [this, id] {
                if (m_edit && !accept()) return;
                if (m_model.find(id)) edit(id, false);
            });
        };
        w->onMark = [this, id] {
            if (!m_shut.erase(id)) m_shut.insert(id);
            QTimer::singleShot(0, this, [this] { refreshTree(); });
        };
        w->onMenu = [this, id](QPoint g) {
            hideContext();
            featureMenu(id, g);
        };
        m_rows.push_back({w, at});
    };
    for (const auto &f : m_model.features) {
        if (child.count(f.id)) continue;
        if (!drawn && m_model.indexOf(f.id) >= stop) bar();
        add(f, 0);
        if (!m_shut.count(f.id))
            for (int s : under[f.id]) add(*m_model.find(s), 1);
    }
    if (!drawn) bar();
    if (!n) {  // boş sayfa: nereden başlanacağı görünsün
        auto dashed = [&](const QString &icon, const QString &t, auto fn) {
            auto *b = new QPushButton(art::line(icon), QStringLiteral(" ") + t);
            b->setObjectName(QStringLiteral("modelNew"));
            b->setFocusPolicy(Qt::NoFocus);
            connect(b, &QPushButton::clicked, this, fn);
            auto *w = new QWidget;
            auto *l = new QVBoxLayout(w);
            l->setContentsMargins(12, 6, 12, 0);
            l->addWidget(b);
            m_tree->addWidget(w);
        };
        dashed(QStringLiteral("plus"), tr8("Yeni çizim"), [this] { newSketch(true); });
        dashed(QStringLiteral("box"), tr8("Blokla başla"), [this] { start(CBlock); });
        dashed(QStringLiteral("cylinder"), tr8("Silindirle başla"), [this] { start(CCylinder); });
        if (currentPart && !currentPart().isEmpty()) dashed(QStringLiteral("pencil"), tr8("Açık parçayı düzenle"), [this] { editCurrentPart(); });
        auto *l = new QLabel(tr8("Çizimle başla: çizgi, yay ve daireyle şekli çiz, ölçülerini ver, sonra Yükselt ile katıya çevir. Bitince \"Parçaya aktar\"."));
        l->setObjectName(QStringLiteral("modelDim"));
        l->setWordWrap(true);
        l->setContentsMargins(12, 8, 12, 0);
        m_tree->addWidget(l);
    }
    m_tree->addStretch(1);
    m_save->setEnabled(m_model.hasSolid());
    if (scroll) QTimer::singleShot(0, this, [this, scroll] { m_treeScroll->verticalScrollBar()->setValue(scroll); });
    if (m_tab == 2 && !(QApplication::focusWidget() && m_dimPage->isAncestorOf(QApplication::focusWidget()))) refreshDims();
}

void ModelWorkspace::toggleFeature(int id) {
    if (m_edit == id || (m_edit && !accept())) return;
    MF *f = m_model.find(id);
    if (!f) return;
    hideContext();
    const bool sk = isGuide(*f);
    if (sk) f->p[QStringLiteral("show")] = !sketchShown(*f);
    else f->off = !f->off;
    rebuild();
    commit(sk ? tr8("Göster / gizle") : tr8("Adımı aç / kapat"));
    refreshTree();
}

void ModelWorkspace::rollTo(int n) {
    if (m_edit && !accept()) return;
    if (n < 0 || n >= int(m_model.features.size())) n = -1;
    if (n == m_model.roll) return refreshTree();
    hideContext();
    m_mark = 0;
    m_view->selection.clear();
    m_view->setAccentFeature(0);
    m_model.roll = n;
    rebuild();
    commit(n < 0 ? tr8("Geri alma çubuğu sona") : tr8("Geri sarma"));
    refreshTree();
    if (n >= 0) emit message(tr8("Model geri sarıldı. Şimdi eklenen adım çubuğun üstüne girer. Sona dönmek için çubuğu aşağı çek."));
}

void ModelWorkspace::rollToEnd() {
    if (m_model.roll < 0) return;
    rollTo(-1);
    emit message(tr8("Geri alma çubuğu sona alındı, model bütün adımlarıyla."));
}

// ============================================================================================
// Görünümün üstündekiler
// ============================================================================================
void ModelWorkspace::orient(int i) {
    m_view->remember();
    if (i == 0) m_view->setView(Viewer::View::Iso);
    else if (i <= 6) {
        static const Vec3 n[] = {{0, 0, 1}, {0, 0, -1}, {0, -1, 0}, {0, 1, 0}, {-1, 0, 0}, {1, 0, 0}};
        Frame f;
        f.n = n[i - 1];
        m_view->lookAt(f);
    } else {  // dik bak: seçili yüzey, düzlem ya da açık çizim
        Frame f;
        if (isSketching()) f = m_view->frame();
        else if (const MF *r = m_model.find(m_mark); r && r->type == MF::RefPlane) {
            if (!m_model.frame(*r, f)) return;
        } else if (m_view->planeSel >= 0) f = SolidModel::planeFrame(m_view->planeSel, 0);
        else if (m_view->selection.size() == 1 && m_view->selection[0].face) {
            const int k = m_model.faceIndex(m_view->selection[0].ref);
            if (k < 0 || m_model.faces()[size_t(k)].kind != ModelFace::Plane) return emit message(tr8("Dik bakmak için düz bir yüzey seç."));
            f = SolidModel::faceFrame(m_model.faces()[size_t(k)]);
        } else return emit message(tr8("Önce düz bir yüzey ya da düzlem seç."));
        m_view->lookAt(f);
    }
    if (!isSketching()) m_view->fitModel();
    hideContext();
}

void ModelWorkspace::applyCut() {
    const Bounds b = m_model.mesh().bounds();
    if (m_cutAxis && b.valid) {
        const int a = m_cutAxis - 1;
        const double lo = double(b.min[a]), hi = double(b.max[a]);
        m_view->cut(m_cutAxis, lo + (hi - lo) * m_cutPos->value() / 1000.0, m_cutFlip);
    } else m_view->cut(0, 0, false);
}

void ModelWorkspace::addViewAction(QAction *a) {
    auto *b = new QToolButton;
    b->setDefaultAction(a);
    b->setObjectName(QStringLiteral("swTool"));
    b->setIconSize(QSize(20, 20));
    b->setFixedSize(34, 30);
    b->setFocusPolicy(Qt::NoFocus);
    static_cast<QHBoxLayout *>(m_heads->layout())->addWidget(b);
}

void ModelWorkspace::buildShell() {
    m_heads = new QFrame(m_view);
    m_heads->setObjectName(QStringLiteral("swHeads"));
    auto *l = new QHBoxLayout(m_heads);
    l->setContentsMargins(6, 3, 6, 3);
    l->setSpacing(1);
    auto add = [&](const char *ic, const char *tip, bool drop, auto fn) {
        auto *b = flatButton(tr8(ic), tr8(tip), QSize(drop ? 46 : 34, 30), 20);
        if (drop) b->setText(QStringLiteral("▾"));
        connect(b, &QPushButton::clicked, this, [b, fn] { fn(b); });
        l->addWidget(b);
        return b;
    };
    auto below = [](QPushButton *b) { return b->mapToGlobal(QPoint(0, b->height() + 4)); };
    add("maximize", "Tümünü sığdır (F)", false, [this](QPushButton *) {
        m_view->remember();
        m_view->fitModel();
    });
    add("zoom-in", "Alana yakınlaş: köşeden köşeye sürükle", false, [this](QPushButton *) { m_view->setZoomArea(true); });
    add("undo-2", "Önceki görünüş", false, [this](QPushButton *) {
        if (!m_view->previousView()) emit message(tr8("Önceki görünüş yok."));
    });
    add("scissors", "Kesit görünüşü: parçanın içini göster", false, [this](QPushButton *) {
        const bool on = m_cutBox->isHidden();
        if (on && !m_model.hasSolid()) return emit message(tr8("Kesit için önce bir parça gerekiyor."));
        m_cutBox->setVisible(on);
        m_cutAxis = on ? std::max(1, m_cutBox->property("axis").toInt()) : 0;
        applyCut();
        placeShell();
    });
    auto *line = new QFrame;
    line->setObjectName(QStringLiteral("swLine"));
    line->setFixedSize(1, 22);
    l->addWidget(line);
    add("box", "Görünüş yönü", true, [this, below](QPushButton *b) {
        QMenu m;
        const char *n[] = {"İzometrik", "Üst", "Alt", "Ön", "Arka", "Sol", "Sağ", "Seçilen yüzeye dik"};
        for (int i = 0; i < 8; ++i) {
            if (i == 7) m.addSeparator();
            m.addAction(tr8(n[i]), this, [this, i] { orient(i); });
        }
        m.exec(below(b));
    });
    add("eye", "Göster / gizle", true, [this, below](QPushButton *b) {
        QMenu m;
        auto item = [&](const QString &t, bool on, auto fn) {
            QAction *a = m.addAction(t);
            a->setCheckable(true);
            a->setChecked(on);
            connect(a, &QAction::triggered, this, fn);
        };
        item(tr8("Ana düzlemler"), m_view->planesShown == 7, [this](bool on) {
            m_view->planesShown = on ? 7 : 0;
            m_view->update();
        });
        item(tr8("Çizimdeki bağ işaretleri"), m_view->opt.badges, [this](bool on) {
            m_view->opt.badges = on;
            QSettings().setValue(QStringLiteral("model/badges"), on);
            if (isSketching()) buildPanel();
            m_view->update();
        });
        if (!isSketching() && !m_edit) {
            m.addSeparator();
            for (const auto &f : m_model.features)
                if (isGuide(f)) item(f.name, sketchShown(f), [this, id = f.id](bool) { toggleFeature(id); });
        }
        m.exec(below(b));
    });
    add("layers", "Görüntü şekli", true, [this, below](QPushButton *b) {
        QMenu m;
        const char *n[] = {"Kenar çizgili", "Kenar çizgisiz", "Tel kafes"};
        for (int i = 0; i < 3; ++i) {
            QAction *a = m.addAction(tr8(n[i]), this, [this, i] { m_view->setDisplay(i); });
            a->setCheckable(true);
            a->setChecked(m_view->display() == i);
        }
        m.exec(below(b));
    });

    // Kesit ayarı
    m_cutBox = new QFrame(m_view);
    m_cutBox->setObjectName(QStringLiteral("swHeads"));
    {
        auto *c = new QHBoxLayout(m_cutBox);
        c->setContentsMargins(8, 4, 8, 4);
        c->setSpacing(4);
        std::vector<QPushButton *> ax;
        for (int i = 1; i <= 3; ++i) {
            auto *b = new QPushButton(QString(QLatin1Char("XYZ"[i - 1])));
            b->setObjectName(QStringLiteral("swAxis"));
            b->setCheckable(true);
            b->setChecked(i == 1);
            b->setFixedSize(30, 26);
            b->setFocusPolicy(Qt::NoFocus);
            c->addWidget(b);
            ax.push_back(b);
        }
        for (int i = 0; i < 3; ++i)
            connect(ax[size_t(i)], &QPushButton::clicked, this, [this, ax, i] {
                for (int k = 0; k < 3; ++k) ax[size_t(k)]->setChecked(k == i);
                m_cutAxis = i + 1;
                m_cutBox->setProperty("axis", i + 1);
                applyCut();
            });
        m_cutPos = new QSlider(Qt::Horizontal);
        m_cutPos->setRange(0, 1000);
        m_cutPos->setValue(500);
        m_cutPos->setFixedWidth(190);
        m_cutPos->setFocusPolicy(Qt::NoFocus);
        connect(m_cutPos, &QSlider::valueChanged, this, [this] { applyCut(); });
        c->addWidget(m_cutPos);
        auto *fl = flatButton(QStringLiteral("refresh-cw"), tr8("Öbür yarıyı göster"), {30, 26}, 17);
        connect(fl, &QPushButton::clicked, this, [this] {
            m_cutFlip = !m_cutFlip;
            applyCut();
        });
        c->addWidget(fl);
        auto *x = flatButton(QStringLiteral("x"), tr8("Kesiti kapat"), {30, 26}, 17);
        connect(x, &QPushButton::clicked, this, [this] {
            m_cutBox->hide();
            m_cutAxis = 0;
            applyCut();
        });
        c->addWidget(x);
        m_cutBox->hide();
    }

    // Onay köşesi
    m_corner = new QFrame(m_view);
    m_corner->setObjectName(QStringLiteral("swHeads"));
    {
        auto *c = new QHBoxLayout(m_corner);
        c->setContentsMargins(5, 4, 5, 4);
        c->setSpacing(4);
        auto *ok = flatButton(QStringLiteral("check"), tr8("Tamam (Enter)"), {44, 38}, 29, kGreen);
        auto *no = flatButton(QStringLiteral("x"), tr8("Vazgeç"), {44, 38}, 29, kRed);
        connect(ok, &QPushButton::clicked, this, [this] { accept(); });
        connect(no, &QPushButton::clicked, this, &ModelWorkspace::cancel);
        c->addWidget(ok);
        c->addWidget(no);
        m_corner->hide();
    }
    m_fly = new QPushButton(m_view);
    m_fly->setObjectName(QStringLiteral("swFly"));
    m_fly->setFocusPolicy(Qt::NoFocus);
    m_fly->setToolTip(tr8("Komut açıkken model ağacını göster"));
    connect(m_fly, &QPushButton::clicked, this, [this] { setTab(m_tab == 1 ? 0 : 1); });
    m_fly->hide();
}

void ModelWorkspace::placeShell() {
    if (!m_heads) return;
    const bool ed = m_edit != 0;
    if (!ed && m_tab == 1) m_tab = 0;
    m_panel->setVisible(m_tab == 1);
    m_treePage->setVisible(m_tab == 0);
    m_dimPage->setVisible(m_tab == 2);
    for (int i = 0; i < 3; ++i) m_tabs[i]->setChecked(m_tab == i);
    if (QWidget *n = m_noteBox->parentWidget(); !n->isHidden())  // sarılan yazı kırpılmasın
        n->setFixedHeight(std::max(n->layout()->heightForWidth(m_side->width() - 2), n->layout()->minimumSize().height()));
    m_heads->adjustSize();
    m_corner->setVisible(ed && !m_choosing);
    m_corner->adjustSize();
    m_corner->move(m_view->width() - m_corner->width() - 12, 10);
    m_fly->setVisible(ed);
    m_fly->setIcon(art::line(m_tab == 1 ? QStringLiteral("chevron-right") : QStringLiteral("chevron-left")));
    m_fly->setText(QStringLiteral(" ") + (m_tab == 1 ? (m_fileName.isEmpty() ? tr8("Parça") : QFileInfo(m_fileName).completeBaseName()) : tr8("Ayara dön")));
    m_fly->adjustSize();
    m_fly->move(10, 12);
    m_heads->move((m_view->width() - m_heads->width()) / 2, 10);
    m_cutBox->adjustSize();
    m_cutBox->move((m_view->width() - m_cutBox->width()) / 2, 14 + m_heads->height());
}

// ============================================================================================
// Seçimin yanındaki küçük çubuk ve S kutusu
// ============================================================================================
int ModelWorkspace::owner(const ModelRef &r) const {
    const QString k = r.key;
    const int c = k.indexOf(QLatin1Char(':'));
    const int id = k.startsWith(QLatin1Char('f')) && c > 1 ? k.mid(1, c - 1).toInt() : 0;
    return m_model.find(id) ? id : 0;
}

void ModelWorkspace::hideContext() {
    if (m_ctx) m_ctx->hide();
}

void ModelWorkspace::showContext(QPoint at, Ctx what) {
    if (m_ctx) m_ctx->deleteLater();
    m_ctx = new QFrame(this);
    m_ctx->setObjectName(QStringLiteral("swHeads"));
    auto *l = new QHBoxLayout(m_ctx);
    l->setContentsMargins(4, 3, 4, 3);
    l->setSpacing(1);
    auto add = [&](const QIcon &ic, const QString &tip, auto fn) {
        auto *b = new QPushButton(ic, QString());
        b->setObjectName(QStringLiteral("swBtn"));
        b->setToolTip(tip);
        b->setIconSize(QSize(30, 22));
        b->setFixedSize(38, 32);
        b->setFocusPolicy(Qt::NoFocus);
        connect(b, &QPushButton::clicked, this, [this, fn] {
            hideContext();
            QTimer::singleShot(0, this, fn);
        });
        l->addWidget(b);
    };
    auto line = [](const char *n) { return art::line(tr8(n)); };
    int id = m_mark;
    if (what == CtxFace || what == CtxEdge) id = m_view->selection.empty() ? 0 : owner(m_view->selection[0].ref);
    const MF *f = m_model.find(id);
    if (what == CtxFace) {
        const int k = m_view->selection.empty() ? -1 : m_model.faceIndex(m_view->selection[0].ref);
        if (k >= 0 && m_model.faces()[size_t(k)].kind == ModelFace::Plane) {
            add(line("m_cizim"), tr8("Bu yüzeye çizim aç"), [this] { newSketch(); });
            add(line("crosshair"), tr8("Yüzeye dik bak"), [this] { orient(7); });
            add(art::picture(QStringLiteral("m_delik")), tr8("Bu yüzeye delik aç"), [this] { start(CHole); });
        }
    } else if (what == CtxEdge) {
        add(art::picture(QStringLiteral("m_radus")), tr8("Radüs"), [this] { start(CFillet); });
        add(art::picture(QStringLiteral("m_pah")), tr8("Pah"), [this] { start(CChamfer); });
    } else if (what == CtxPlane) {
        add(line("m_cizim"), tr8("Bu düzleme çizim aç"), [this] { newSketch(); });
        add(line("crosshair"), tr8("Düzleme dik bak"), [this] { orient(7); });
    }
    if (f && what == CtxFeature && f->type == MF::RefPlane) {
        add(line("m_cizim"), tr8("Bu düzleme çizim aç"), [this] { newSketch(); });
        add(line("crosshair"), tr8("Düzleme dik bak"), [this] { orient(7); });
    }
    if (f && what != CtxPlane) {
        add(line("pencil"), tr8("Düzenle: %1").arg(f->name), [this, id] { if (m_model.find(id)) edit(id, false); });
        if (const int s = f->integer("sketch"); s && m_model.find(s)) add(line("pencil-ruler"), tr8("Çizimini düzenle: %1").arg(m_model.find(s)->name), [this, s] { if (m_model.find(s)) edit(s, false); });
        if (what == CtxFeature) {
            add(line("eye"), isGuide(*f) ? (sketchShown(*f) ? tr8("Gizle") : tr8("Göster")) : f->off ? tr8("Adımı aç") : tr8("Adımı kapat (modelde yok sayılır)"), [this, id] { toggleFeature(id); });
            add(line("arrow-up"), tr8("Buraya kadar geri sar"), [this, id] { rollTo(m_model.indexOf(id) + 1); });
            add(line("trash-2"), tr8("Sil"), [this, id] {
                m_mark = 0;
                m_view->setAccentFeature(0);
                removeFeature(id);
            });
        }
    }
    m_ctx->adjustSize();
    // Farenin sağ üstünde, pencerenin içinde
    QPoint p = at + (what == CtxFeature || what == CtxPlane ? QPoint(18, 14) : QPoint(16, -m_ctx->height() - 12));
    p.setX(std::clamp(p.x(), 4, std::max(4, width() - m_ctx->width() - 4)));
    p.setY(std::clamp(p.y(), 4, std::max(4, height() - m_ctx->height() - 4)));
    m_ctx->move(p);
    m_ctx->show();
    m_ctx->raise();
}

void ModelWorkspace::showShortcuts(QPoint g) {
    hideContext();
    auto *w = new QFrame(this, Qt::Popup);
    w->setAttribute(Qt::WA_DeleteOnClose);
    w->setObjectName(QStringLiteral("swHeads"));
    auto *l = new QGridLayout(w);
    l->setContentsMargins(6, 6, 6, 6);
    l->setSpacing(2);
    std::vector<QAction *> a;
    const bool sk = isSketching();
    if (sk)
        for (auto t : {ModelView::Line, ModelView::Arc, ModelView::Circle, ModelView::Rect, ModelView::Slot, ModelView::Dim, ModelView::Trim, ModelView::Fillet, ModelView::Offset, ModelView::Mirror}) a.push_back(toolAction(t));
    else
        for (auto c : {CSketch, CExtrude, CCut, CRevolve, CHole, CFillet, CChamfer, CPattern, CMirror, CShell}) a.push_back(command(c));
    for (size_t i = 0; i < a.size(); ++i) {
        auto *b = new QToolButton;
        b->setObjectName(QStringLiteral("swTool"));
        b->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
        b->setIcon(a[i]->icon());
        b->setText(a[i]->text());
        b->setToolTip(a[i]->toolTip());
        b->setIconSize(sk ? QSize(26, 26) : QSize(52, 36));
        b->setFixedSize(74, sk ? 54 : 64);
        connect(b, &QToolButton::clicked, this, [this, w, act = a[i]] {
            w->close();
            QTimer::singleShot(0, act, [act] { act->trigger(); });
        });
        l->addWidget(b, int(i) / 5, int(i) % 5);
    }
    w->adjustSize();
    const QRect s = QGuiApplication::screenAt(g) ? QGuiApplication::screenAt(g)->availableGeometry() : window()->geometry();
    QPoint p = g + QPoint(8, 8);
    p.setX(std::clamp(p.x(), s.left(), std::max(s.left(), s.right() - w->width())));
    p.setY(std::clamp(p.y(), s.top(), std::max(s.top(), s.bottom() - w->height())));
    w->move(p);
    w->show();
}

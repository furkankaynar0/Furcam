#include "ModelWorkspace.h"
#include "LatheSpecial.h"
#include "MoldParts.h"
#include "Art.h"
#include "DwgImport.h"
#include "TechDrawDialog.h"
#include "Theme.h"

#include <QDateTime>
#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>
#include <array>
#include <cmath>

namespace {
using MF = ModelFeature;

QString num(double v, int dec = 3) {
    QString s = QString::number(v, 'f', dec);
    if (s.contains(QLatin1Char('.'))) {
        while (s.endsWith(QLatin1Char('0'))) s.chop(1);
        if (s.endsWith(QLatin1Char('.'))) s.chop(1);
    }
    return s == QLatin1String("-0") ? QStringLiteral("0") : s;
}
QString tr8(const char *s) { return QString::fromUtf8(s); }

// Sayı kutusu: işlem yazılabilir (120/2+5), ok tuşları birer artırır, birim sağda durur
class NumEdit : public QLineEdit {
public:
    NumEdit(double v, QString unit, std::function<void(double)> set) : m_unit(std::move(unit)), m_set(std::move(set)), m_v(v) {
        setText(num(v));
        setTextMargins(2, 0, m_unit.isEmpty() ? 0 : 26, 0);
        setFixedSize(116, 30);
        setCursorPosition(0);
        connect(this, &QLineEdit::textEdited, this, [this](const QString &t) {
            double x = 0;
            const bool ok = evalExpression(t, x);
            bad(!ok);
            if (ok && std::abs(x - m_v) > 1e-12) {
                m_v = x;
                m_set(x);
            }
        });
        connect(this, &QLineEdit::editingFinished, this, [this] {
            bad(false);
            setText(num(m_v));
        });
    }
    void show(double v) {  // dışarıdan (ok, çizim) gelen değer
        m_v = v;
        if (!hasFocus() || !isModified()) setText(num(v));
    }

protected:
    void paintEvent(QPaintEvent *e) override {
        QLineEdit::paintEvent(e);
        if (m_unit.isEmpty()) return;
        QPainter p(this);
        p.setPen(currentTheme().ribbon.dim);
        p.drawText(rect().adjusted(0, 0, -9, 0), Qt::AlignRight | Qt::AlignVCenter, m_unit);
    }
    void keyPressEvent(QKeyEvent *e) override {
        if (e->key() == Qt::Key_Up) return bump(1);
        if (e->key() == Qt::Key_Down) return bump(-1);
        QLineEdit::keyPressEvent(e);
    }
    void focusInEvent(QFocusEvent *e) override {
        QLineEdit::focusInEvent(e);
        QTimer::singleShot(0, this, [this] { selectAll(); });
    }

private:
    void bump(double d) {
        m_v += d;
        setText(num(m_v));
        selectAll();
        m_set(m_v);
    }
    void bad(bool b) {
        if (property("bad").toBool() == b) return;
        setProperty("bad", b);
        setStyleSheet(b ? QStringLiteral("border: 2px solid #C62828;") : QString());
    }
    QString m_unit;
    std::function<void(double)> m_set;
    double m_v;
};

const char *pictureOf(const MF &f) {
    switch (f.type) {
    case MF::SketchF: return "";
    case MF::Extrude: return f.integer("op") == MF::Cut ? "m_kes" : "m_yukselt";
    case MF::Revolve: return "m_dondur";
    case MF::Sweep: return "m_supur";
    case MF::Loft: return "m_gecis";
    case MF::Hole: return "m_delik";
    case MF::Fillet: return "m_radus";
    case MF::Chamfer: return "m_pah";
    case MF::Shell: return "m_kabuk";
    case MF::Draft: return "m_egim";
    case MF::Pattern: return "m_cogalt";
    case MF::Mirror: return "m_aynala";
    case MF::Combine: return "m_birlestir";
    case MF::Transform: return "m_tasi";
    case MF::Block: return "m_blok";
    case MF::Cylinder: return "m_silindir";
    case MF::Import: return "m_blok";
    case MF::RemoveFaces: return "m_delik_kapat";
    case MF::Mold: return "m_kalip";
    case MF::Standard: return "m_eleman";
    case MF::Gear: return "m_disli";
    case MF::Electrode: return "m_elektrot";
    case MF::RefPlane: return "m_duzlem";
    case MF::Helix: return "m_helis";
    case MF::Rib: return "m_kaburga";
    case MF::Wrap: return "m_sar2";
    case MF::TypeCount: break;
    }
    return "m_blok";
}
// Listeden seçilen elemanın ölçüleri ve olağan boyları
QJsonObject standardDefaults(moldparts::Kind k, int i) {
    const auto &t = moldparts::sizes(k);
    const moldparts::Size &z = t[size_t(std::clamp(i, 0, int(t.size()) - 1))];
    QJsonObject o{{QStringLiteral("kind"), int(k)}, {QStringLiteral("size"), z.name}, {QStringLiteral("d"), z.d}, {QStringLiteral("fit"), z.fit}, {QStringLiteral("head"), z.head}, {QStringLiteral("headH"), z.headH}, {QStringLiteral("what"), 0}};
    if (k == moldparts::Pillar || k == moldparts::Bush) o[QStringLiteral("plate")] = 40;
    if (k == moldparts::Pillar) o[QStringLiteral("len")] = 60;
    if (k == moldparts::Bolt) o[QStringLiteral("plate")] = 30, o[QStringLiteral("len")] = std::ceil((30 - z.d + 1.5 * z.d) / 5) * 5;
    if (k == moldparts::Dowel) o[QStringLiteral("len")] = std::round(z.d * 4);
    if (k == moldparts::Ejector) o[QStringLiteral("seal")] = std::max(10.0, std::round(z.d * 3)), o[QStringLiteral("play")] = 0.5, o[QStringLiteral("away")] = 0;
    return o;
}
}  // namespace

QIcon ModelWorkspace::featureIcon(const ModelFeature &f) { return f.type == MF::SketchF ? art::line(QStringLiteral("m_cizim")) : art::picture(tr8(pictureOf(f))); }

// ============================================================================================
// Kurulum
// ============================================================================================
ModelWorkspace::ModelWorkspace(QWidget *parent) : QWidget(parent) {
    setObjectName(QStringLiteral("modelWorkspace"));
    auto *h = new QHBoxLayout(this);
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(0);

    // ---- Sol: model ağacı ----
    m_side = new QWidget;
    m_side->setObjectName(QStringLiteral("modelSide"));
    m_side->setAttribute(Qt::WA_StyledBackground, true);
    m_side->setFixedWidth(308);
    auto *sv = new QVBoxLayout(m_side);
    sv->setContentsMargins(12, 12, 12, 12);
    sv->setSpacing(8);
    sv->setContentsMargins(0, 0, 0, 0);
    sv->setSpacing(0);
    sv->addWidget(buildTabs());
    m_treePage = new QWidget;
    auto *outer = sv;
    outer->addWidget(m_treePage, 1);
    sv = new QVBoxLayout(m_treePage);
    sv->setContentsMargins(0, 6, 0, 10);
    sv->setSpacing(0);
    auto *sc = m_treeScroll = new QScrollArea;
    sc->setWidgetResizable(true);
    sc->setFrameShape(QFrame::NoFrame);
    sc->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_treeBody = new QWidget;
    m_treeBody->setObjectName(QStringLiteral("modelTree"));
    m_tree = new QVBoxLayout(m_treeBody);
    m_tree->setContentsMargins(0, 0, 0, 0);
    m_tree->setSpacing(6);
    sc->setWidget(m_treeBody);
    sv->addWidget(sc, 1);
    auto *bt = new QHBoxLayout;
    m_import = new QPushButton(art::line(QStringLiteral("file-up")), tr8(" DXF / STEP al"));
    m_import->setToolTip(tr8("DXF / DWG çizimi yeni bir çizim olarak gelir; STEP parçası üstünde delik, cep açılıp delik kapatılabilir"));
    m_save = new QPushButton(art::line(QStringLiteral("download")), tr8(" STEP kaydet"));
    m_save->setToolTip(tr8("Modeli STEP dosyası olarak kaydet"));
    for (QPushButton *b : {m_import, m_save}) {
        b->setFocusPolicy(Qt::NoFocus);
        b->setMinimumHeight(32);
        bt->addWidget(b, 1);
    }
    connect(m_import, &QPushButton::clicked, this, &ModelWorkspace::importDialog);
    connect(m_save, &QPushButton::clicked, this, &ModelWorkspace::saveStepDialog);
    bt->setContentsMargins(10, 0, 10, 0);
    sv->addLayout(bt);
    h->addWidget(m_side);

    m_view = new ModelView;
    m_view->setModel(&m_model);
    m_view->installEventFilter(this);
    h->addWidget(m_view, 1);

    // ---- Sağ: ayar penceresi ----
    m_panel = new QFrame;
    outer->addWidget(m_panel, 1);
    m_dimPage = new QScrollArea;
    m_dimPage->setWidgetResizable(true);
    m_dimPage->setFrameShape(QFrame::NoFrame);
    m_dimPage->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_dimPage->hide();
    outer->addWidget(m_dimPage, 1);
    m_panel->setObjectName(QStringLiteral("modelPanel"));
    m_panel->installEventFilter(this);
    auto *pv = new QVBoxLayout(m_panel);
    pv->setContentsMargins(1, 1, 1, 1);
    pv->setSpacing(0);
    auto *head = new QWidget;
    head->setObjectName(QStringLiteral("modelPanelHead"));
    head->setAttribute(Qt::WA_StyledBackground, true);
    head->setFixedHeight(42);
    auto *ph = new QHBoxLayout(head);
    ph->setContentsMargins(15, 0, 8, 0);
    m_title = new QLabel;
    m_title->setObjectName(QStringLiteral("modelTitle"));
    ph->addWidget(m_title, 1);
    m_trash = new QPushButton;
    auto *x = new QPushButton;
    for (auto *b : {m_trash, x}) {
        b->setObjectName(QStringLiteral("modelHeadBtn"));
        b->setIconSize(QSize(17, 17));
        b->setFixedSize(30, 30);
        b->setFocusPolicy(Qt::NoFocus);
        ph->addWidget(b);
    }
    m_trash->setIcon(art::line(QStringLiteral("trash-2")));
    m_trash->setToolTip(tr8("Bu adımı sil"));
    x->setIcon(art::line(QStringLiteral("x"), Qt::white));
    x->setToolTip(tr8("Kapat (çizimde: çizimi bitir)"));
    connect(m_trash, &QPushButton::clicked, this, [this] {
        const int id = m_edit;
        if (!id) return;
        if (m_isNew && !isSketching()) return cancel();
        closePanel();
        removeFeature(id);
    });
    connect(x, &QPushButton::clicked, this, [this] { isSketching() ? void(accept()) : cancel(); });
    pv->addWidget(head);
    pv->addWidget(buildPanelBar());
    m_scroll = new QScrollArea;
    m_scroll->setObjectName(QStringLiteral("modelScroll"));
    m_scroll->setWidgetResizable(true);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    pv->addWidget(m_scroll, 1);
    m_noteBox = new QFrame;
    m_noteBox->setObjectName(QStringLiteral("modelNote"));
    auto *nh = new QHBoxLayout(m_noteBox);
    nh->setContentsMargins(9, 7, 9, 7);
    nh->setSpacing(8);
    m_noteIcon = new QLabel;
    m_note = new QLabel;
    m_note->setWordWrap(true);
    nh->addWidget(m_noteIcon, 0, Qt::AlignTop);
    nh->addWidget(m_note, 1);
    auto *nw = new QWidget;
    auto *nl = new QVBoxLayout(nw);
    nl->setContentsMargins(15, 4, 15, 10);
    nl->addWidget(m_noteBox);
    pv->addWidget(nw);
    auto *foot = new QWidget;
    foot->setObjectName(QStringLiteral("modelFoot"));
    foot->setAttribute(Qt::WA_StyledBackground, true);
    auto *fh = new QHBoxLayout(foot);
    fh->setContentsMargins(12, 7, 15, 8);
    fh->addStretch(1);
    m_cancel = new QPushButton(tr8("Vazgeç"));
    m_ok = new QPushButton(tr8("Tamam"));
    m_ok->setObjectName(QStringLiteral("ok"));
    for (auto *b : {m_cancel, m_ok}) {
        b->setMinimumSize(b == m_ok ? 110 : 78, 34);
        fh->addWidget(b);
    }
    connect(m_cancel, &QPushButton::clicked, this, &ModelWorkspace::cancel);
    connect(m_ok, &QPushButton::clicked, this, [this] { accept(); });
    pv->addWidget(foot);
    foot->hide();
    x->hide();
    m_panel->hide();

    buildShell();

    // ---- Alt kart ----
    m_card = new QFrame(m_view);
    m_card->setObjectName(QStringLiteral("modelCard"));
    auto *ch = new QHBoxLayout(m_card);
    ch->setContentsMargins(14, 7, 10, 7);
    ch->setSpacing(12);
    m_cardText = new QLabel;
    m_cardText->setTextFormat(Qt::RichText);
    ch->addWidget(m_cardText);
    m_transfer = new QPushButton(tr8("Parçaya aktar"));
    m_transfer->setObjectName(QStringLiteral("ok"));
    m_transfer->setMinimumHeight(34);
    m_transfer->setFocusPolicy(Qt::NoFocus);
    m_transfer->setToolTip(tr8("Modeli Parça adımına geçirir: unsur bulma, stratejiler ve simülasyon STEP açmışsın gibi çalışır"));
    connect(m_transfer, &QPushButton::clicked, this, [this] {
        if (m_edit && !accept()) return;
        rollToEnd();
        emit transferRequested();
    });
    ch->addWidget(m_transfer);

    m_timer = new QTimer(this);
    m_timer->setSingleShot(true);
    m_timer->setInterval(35);
    connect(m_timer, &QTimer::timeout, this, [this] { rebuild(); });

    // ---- Eylemler ----
    struct TA { ModelView::Tool t; const char *icon, *name, *tip; };
    const TA ta[] = {
        {ModelView::Select, "m_sec", "Seç", "Seç ve sürükle (Esc). S tuşu komut kutusunu açar"},
        {ModelView::Line, "m_cizgi", "Çizgi", "Art arda çizgi; boy ve açı yazılabilir (L)"},
        {ModelView::Arc, "m_yay", "Yay", "İki uç ve ortası; R yazılabilir (A)"},
        {ModelView::Circle, "m_daire", "Daire", "Merkez ve çap (C)"},
        {ModelView::Rect, "m_dikdortgen", "Dikdörtgen", "İki köşe ya da ortadan; en ve boy yazılabilir (R)"},
        {ModelView::Polygon, "m_cokgen", "Çokgen", "Üçgen, altıgen...; köşe sayısı sağda (P)"},
        {ModelView::Slot, "m_kanal", "Kanal", "İki ucu yuvarlak kanal (K)"},
        {ModelView::Spline, "m_egri", "Eğri", "Noktalardan geçen serbest eğri (E)"},
        {ModelView::Text, "m_yazi", "Yazı", "Kazınacak ya da kabartılacak yazı"},
        {ModelView::Trim, "m_kirp", "Kırp", "Tıklanan parçayı en yakın kesişmeye kadar sil (T)"},
        {ModelView::Extend, "m_uzat", "Uzat", "Ucu sıradaki çizgiye kadar uzat (U)"},
        {ModelView::Fillet, "m_kose_r", "Köşe R", "Köşeyi yuvarla (Q)"},
        {ModelView::Chamfer, "m_kose_pah", "Köşe pah", "Köşeyi pahla"},
        {ModelView::Offset, "m_ofset", "Ofset", "Çizgiyi / zinciri paralel kopyala; mesafe ölçü olarak kalır (O)"},
        {ModelView::Mirror, "m_aynala", "Aynala", "Seçilenleri çizgiye göre aynala"},
        {ModelView::Pattern, "m_cogalt", "Çoğalt", "Sıra ya da daire boyunca çoğalt"},
        {ModelView::Move, "m_tasi", "Taşı", "Taşı, döndür, ölçekle"},
        {ModelView::Dim, "m_olcu", "Ölçü", "Çizgi, daire, iki nokta, iki çizgi arası, açı (D)"},
        {ModelView::Tangent, "m_teget", "Teğet", "İki çizgiyi teğet yap"},
        {ModelView::Concentric, "m_es_merkez", "Eş merkez", "İki dairenin merkezini birleştir"},
        {ModelView::Perp, "m_dik", "Dik", "İki çizgiyi dik yap"},
        {ModelView::Parallel, "m_paralel", "Paralel", "İki çizgiyi paralel yap"},
        {ModelView::Equal, "m_esit", "Eşit", "Boyları ya da çapları eşitle"},
        {ModelView::Horizontal, "m_yatay", "Yatay", "Çizgiyi ya da iki noktayı yatay yap"},
        {ModelView::Vertical, "m_dusey", "Düşey", "Çizgiyi ya da iki noktayı düşey yap"},
        {ModelView::Symmetric, "m_simetrik", "Simetrik", "İki noktayı bir çizgiye göre simetrik yap"},
        {ModelView::Coincident, "m_cakistir", "Çakıştır", "Noktayı noktaya ya da çizgiye bağla"},
        {ModelView::Midpoint, "m_orta_nokta", "Orta nokta", "Noktayı çizginin ortasına bağla"},
        {ModelView::Fix, "m_sabitle", "Sabitle", "Yerini kilitle"},
        {ModelView::Construction, "m_yardimci", "Yardımcı", "Yardımcı (kesikli) çizgiye çevir: eksen, ayna çizgisi (G)"},
        {ModelView::Project, "m_kenar_al", "Kenar al", "Parçanın kenarını çizime kopyala"},
    };
    auto *grp = new QActionGroup(this);
    for (const TA &a : ta) {
        auto *q = new QAction(art::line(tr8(a.icon)), tr8(a.name), this);
        q->setToolTip(tr8(a.tip));
        q->setStatusTip(q->toolTip());
        q->setCheckable(true);
        grp->addAction(q);
        const auto tool = a.t;
        connect(q, &QAction::triggered, this, [this, tool] {
            if (!isSketching()) {  // çizim açık değil: önce çizim başlar
                newSketch();
                if (!isSketching()) return syncTools();
            }
            m_view->setTool(tool);
            m_view->setFocus();
        });
        m_toolActs[int(a.t)] = q;
    }
    struct CA { Command c; const char *icon, *name, *tip; };
    const CA ca[] = {
        {CExtrude, "m_yukselt", "Yükselt", "Çizimdeki bölgeyi katıya çevir"},
        {CCut, "m_kes", "Kes", "Çizimdeki bölgeyi parçadan kes: cep, kanal, boydan boya"},
        {CRevolve, "m_dondur", "Döndür", "Bölgeyi eksen etrafında döndür"},
        {CSweep, "m_supur", "Süpür", "Kesiti bir yol boyunca süpür"},
        {CLoft, "m_gecis", "Geçiş", "İki ya da daha çok çizim arasında geçiş"},
        {CHole, "m_delik", "Delik", "Yüzeye tıkla: düz, imbus faturalı, havşalı, diş altı"},
        {CFillet, "m_radus", "Radüs", "Kenarları yuvarla"},
        {CChamfer, "m_pah", "Pah", "Kenarları pahla"},
        {CShell, "m_kabuk", "Kabuk", "İçini boşalt, et kalınlığı ver"},
        {CDraft, "m_egim", "Eğim", "Duvarlara kalıptan çıkma açısı ver"},
        {CPattern, "m_cogalt", "Çoğalt", "Bir adımı sıra ya da daire boyunca çoğalt"},
        {CMirror, "m_aynala", "Aynala", "Bir adımı ya da bütün parçayı aynala"},
        {CCombine, "m_birlestir", "Birleştir", "Ayrı gövdeleri birleştir, çıkar, ortak kısmı al"},
        {CBlock, "m_blok", "Blok", "Ölçüsünü yazarak blok ekle"},
        {CCylinder, "m_silindir", "Silindir", "Ölçüsünü yazarak silindir ekle"},
        {CRemoveFaces, "m_delik_kapat", "Delik kapat", "Gelen parçadaki deliği, cebi ya da radüsü kapat"},
        {CTransform, "m_tasi", "Taşı, ölçekle", "Parçayı taşı, döndür, çekme payı ver"},
        {CMold, "m_kalip", "Kalıp ayır", "Parçadan üst blok (dişi) ve alt blok (maça) çıkar: çekme payı, düz bölme yüzeyi, yan maça"},
        {CStandard, "m_eleman", "Kalıp elemanı", "Kolon, burç, itici, cıvata, merkezleme pimi: deliğini açar, gövdesini koyar"},
        {CGear, "m_disli", "Dişli çark", "Modül ve diş sayısıyla düz dişli; Tel Erozyon için DXF"},
        {CElectrode, "m_elektrot", "Elektrot", "Dalma erozyon için: cebe tıkla, kaba ve finiş elektrotu boşluğuyla çıksın"},
        {CRefPlane, "m_duzlem", "Düzlem", "Yardımcı düzlem: yüzeye paralel, açılı ya da üç noktadan. Üstüne çizim açılır"},
        {CHelix, "m_helis", "Helis", "Helis eğrisi: yay yap ya da Süpür'de yol olarak kullan (vida, kanal)"},
        {CRib, "m_kaburga", "Kaburga", "İki duvar arasına bir çizgi çiz, destek duvarı kendiliğinden dolsun"},
        {CWrap, "m_sar2", "Yüzeye sar", "Yazıyı ya da şekli silindirin üstüne sar: kabartma ya da oyma"},
    };
    for (const CA &a : ca) {
        auto *q = new QAction(art::picture(tr8(a.icon)), tr8(a.name), this);
        q->setToolTip(tr8(a.tip));
        q->setStatusTip(q->toolTip());
        const Command c = a.c;
        connect(q, &QAction::triggered, this, [this, c] { start(c); });
        m_cmdActs[int(a.c)] = q;
    }
    {
        auto *q = new QAction(art::picture(QStringLiteral("m_cizim3")), tr8("Çizim"), this);
        q->setToolTip(tr8("Yeni çizim: düzlemi ya da düz bir yüzeyi seç, çiz"));
        connect(q, &QAction::triggered, this, [this] { newSketch(true); });
        m_cmdActs[int(CSketch)] = q;
    }
    m_check = new QAction(art::picture(QStringLiteral("m_cikma")), tr8("Çıkma kontrolü"), this);
    m_check->setCheckable(true);
    m_check->setToolTip(tr8("Yüzeyleri kalıptan çıkma açısına göre renklendir: ters açı kırmızı, dik duvar turuncu"));
    m_check->setStatusTip(m_check->toolTip());
    buildCheck();
    m_drawing = new QAction(art::picture(QStringLiteral("m_teknik")), tr8("Teknik resim"), this);
    m_drawing->setToolTip(tr8("Modelden ölçülü teknik resim: ön, üst, soldan görünüş ve kesit; PDF ve DXF"));
    m_drawing->setStatusTip(m_drawing->toolTip());
    connect(m_drawing, &QAction::triggered, this, [this] {
        if (m_edit && !accept()) return;
        if (!m_model.hasSolid()) return emit message(tr8("Önce bir parça gerekiyor."));
        techdraw::Dialog d(m_model, m_fileName.isEmpty() ? tr8("Parça") : QFileInfo(m_fileName).completeBaseName(), QSettings().value(QStringLiteral("model/dir")).toString(), this);
        d.exec();
    });
    m_finish = new QAction(art::line(QStringLiteral("onay")), tr8("Çizimi bitir"), this);
    m_finish->setToolTip(tr8("Çizimi bitir, katıya geç"));
    connect(m_finish, &QAction::triggered, this, [this] { accept(); });
    m_finish->setEnabled(false);

    // ---- Görünümden gelenler ----
    connect(m_view, &ModelView::picked, this, &ModelWorkspace::onPicked);
    connect(m_view, &ModelView::sketchChanged, this, [this](const QString &what) {
        commit(what);
        buildPanel();
        refreshTree();
    });
    connect(m_view, &ModelView::sketchMoving, this, [this] {
        const Sketch *s = m_view->sketch();
        for (auto &d : m_dimEdits)
            if (const SkConstraint *c = s ? s->constraint(d.first) : nullptr) static_cast<NumEdit *>(d.second)->show(c->value);
    });
    connect(m_view, &ModelView::toolChanged, this, [this] {
        syncTools();
        if (isSketching()) buildPanel();
    });
    connect(m_view, &ModelView::statusChanged, this, &ModelWorkspace::refreshCard);
    connect(m_view, &ModelView::selectionChanged, this, [this] {
        refreshCard();
        refreshNote();
    });
    connect(m_view, &ModelView::message, this, [this](const QString &t) {
        note(t, true);
        emit message(t);
    });
    connect(m_view, &ModelView::planePicked, this, [this](int i) {
        if (m_choosing) return QTimer::singleShot(0, this, [this, i] { setPlane(i); });
        const MF *f = cur();
        if (f && (f->type == MF::RefPlane || f->type == MF::Helix)) {
            if (setBase(i)) buildPanel();
            return;
        }
        if (f || i < 100) return;
        m_view->selection.clear();
        m_view->planeSel = -1;
        m_mark = m_view->refSel = i - 100;
        m_view->refreshColors();
        refreshTree();
        refreshCard();
        showContext(m_view->mapTo(this, m_view->mapFromGlobal(QCursor::pos())), CtxFeature);
    });
    connect(m_view, &ModelView::cameraMoving, this, &ModelWorkspace::hideContext);
    connect(m_view, &ModelView::shortcutBox, this, [this] { showShortcuts(QCursor::pos()); });
    connect(m_view, &ModelView::regionClicked, this, [this](int i) {
        MF *f = cur();
        if (!f) return;
        const MF *s = m_model.find(f->integer("sketch"));
        if (!s) return;
        const auto rg = m_model.regions(s->sketch);
        if (i < 0 || i >= int(rg.size())) return;
        QJsonArray a = f->p[QStringLiteral("regions")].toArray();
        int at = -1;
        for (int k = 0; k < a.size(); ++k)
            if (rg[size_t(i)].contains({a[k].toObject()[QStringLiteral("x")].toDouble(), a[k].toObject()[QStringLiteral("y")].toDouble()})) at = k;
        if (at >= 0) a.removeAt(at);
        else a.append(rg[size_t(i)].toJson());
        f->p[QStringLiteral("regions")] = a;
        f->p[QStringLiteral("none")] = a.isEmpty();
        refreshRegions();
        rebuildSoon();
        buildPanel();
    });
    connect(m_view, &ModelView::arrowDragged, this, [this](double l) {
        MF *f = cur();
        if (!f || f->type != MF::Extrude) return;
        if (f->flag("both")) l *= 2;
        if (l < 0) {
            f->p[QStringLiteral("rev")] = !f->flag("rev");
            l = -l;
        }
        f->p[QStringLiteral("h")] = std::max(0.1, l);
        if (m_height) static_cast<NumEdit *>(m_height)->show(std::max(0.1, l));
        updateArrow();
        rebuildSoon();
    });
    connect(m_view, &ModelView::arrowReleased, this, &ModelWorkspace::buildPanel);
    connect(m_view, &ModelView::doubleClicked, this, [this](int face) {
        if (m_edit) return;
        const QString k = m_model.faces()[size_t(face)].ref.key;
        const int id = k.mid(1, k.indexOf(QLatin1Char(':')) - 1).toInt();
        if (m_model.find(id)) edit(id, false);
    });
    connect(m_view, &ModelView::textEditRequested, this, [this](int ent) {
        Sketch *s = m_view->sketch();
        if (!s || !s->ents.count(ent)) return;
        bool ok = false;
        const QString t = QInputDialog::getText(this, tr8("Yazı"), tr8("Yazı"), QLineEdit::Normal, s->ents[ent].text, &ok);
        if (!ok || t.trimmed().isEmpty()) return;
        s->ents[ent].text = t;
        m_view->sketchReset();
        commit(tr8("Yazı değişti"));
    });
    connect(m_view, &ModelView::rightClicked, this, [this](const QPoint &g) {
        QMenu m;
        if (m_edit) {
            m.addAction(tr8("Tamam"), this, [this] { accept(); });
            m.addAction(tr8("Vazgeç"), this, [this] { cancel(); });
        } else {
            const bool face = m_view->selection.size() == 1 && m_view->selection[0].face, edge = !m_view->selection.empty() && !m_view->selection[0].face;
            if (face) {
                m.addAction(tr8("Bu yüzeye çiz"), this, &ModelWorkspace::newSketch);
                m.addAction(tr8("Delik aç"), this, [this] { start(CHole); });
                m.addAction(tr8("Kapat (delik / cep / radüs)"), this, [this] { start(CRemoveFaces); });
                m.addAction(tr8("Kabuk: bu yüzey açık kalsın"), this, [this] { start(CShell); });
                m.addSeparator();
            } else if (edge) {
                m.addAction(tr8("Radüs"), this, [this] { start(CFillet); });
                m.addAction(tr8("Pah"), this, [this] { start(CChamfer); });
                m.addSeparator();
            }
            m.addAction(tr8("Yeni çizim"), this, &ModelWorkspace::newSketch);
            m.addAction(tr8("Tümünü sığdır"), this, [this] { m_view->fitAll(); });
        }
        m.exec(g);
    });

    const QSettings st;
    m_view->opt.snapPoint = st.value(QStringLiteral("model/snapPoint"), true).toBool();
    m_view->opt.snapDir = st.value(QStringLiteral("model/snapDir"), true).toBool();
    m_view->opt.snapGrid = st.value(QStringLiteral("model/snapGrid"), false).toBool();
    m_view->opt.badges = st.value(QStringLiteral("model/badges"), true).toBool();
    applyColors();
    load({});
}

void ModelWorkspace::applyColors() {
    const RibbonColors &c = currentTheme().ribbon;
    setStyleSheet(ribbonFill(QStringLiteral(R"(
#modelSide { background: @page; border-right: 1px solid @border; }
#modelTree { background: transparent; }
#modelSide QScrollArea { background: transparent; border: none; }
#modelHead { font-family: '@cond'; font-weight: bold; font-size: 15px; color: @text; }
#modelDim { color: @dim; }
QPushButton#modelNew { background: transparent; border: 1px solid @border; border-radius: 3px; color: @dim; font-weight: bold; min-height: 34px; }
QPushButton#modelNew:hover { border-color: @accentBright; color: @text; background: @accentSoft; }
#modelPanel { background: @page; border: none; }
#modelPanelHead { background: @bg; border-bottom: 1px solid @border; }
#swTabs { background: @bg; border-bottom: 1px solid @border; }
QPushButton#swTab { background: transparent; border: none; border-bottom: 3px solid transparent; border-radius: 0; color: @dim; min-height: 30px; padding: 0; }
QPushButton#swTab:checked { color: @text; font-weight: bold; border-bottom-color: @accentBright; }
#swBar { background: @page; border-bottom: 1px solid @border; }
#swHeads { background: @page; border: 1px solid @border; border-radius: 4px; }
#swLine { background: @border; border: none; }
QPushButton#swBtn { background: transparent; border: none; border-radius: 3px; color: @dim; padding: 0; min-height: 0; }
QPushButton#swBtn:hover { background: @accentSoft; }
QToolButton#swTool { background: transparent; border: none; border-radius: 3px; color: @text; padding: 0; }
QToolButton#swTool:hover { background: @accentSoft; }
QToolButton#swTool:checked { background: @accentSoft; border: 1px solid @accentBright; }
QPushButton#swAxis { background: transparent; border: 1px solid @border; border-radius: 3px; color: @text; font-weight: bold; padding: 0; min-height: 0; }
QPushButton#swAxis:checked { background: @accentSoft; border-color: @accentBright; }
QPushButton#swFly { background: transparent; border: none; color: @text; font-weight: bold; padding: 2px 6px; min-height: 24px; }
#modelTitle { color: @text; font-family: '@cond'; font-weight: bold; font-size: 18px; background: transparent; }
QPushButton#modelHeadBtn { background: transparent; border: none; border-radius: 6px; padding: 0; min-height: 0; }
QPushButton#modelHeadBtn:hover { background: @accentSoft; }
#modelCheckHead { background: @head; color: white; font-family: '@cond'; font-weight: bold; font-size: 18px; padding-left: 15px; border-top-left-radius: 11px; border-top-right-radius: 11px; }
#modelCheckText { color: @dim; }
#modelScroll, #modelForm { background: transparent; border: none; }
#modelFoot { border-top: 1px solid @border; }
#modelSection { font-family: '@cond'; font-weight: bold; font-size: 15px; color: @text; padding-top: 5px; }
#modelLabel { color: @text; }
#modelNote { background: @accentSoft; border: none; border-radius: 8px; }
#modelNote QLabel { color: @text; background: transparent; }
#modelCard { background: @page; border: 1px solid @border; border-radius: 4px; }
#modelSegBox { background: @bg; border-radius: 8px; }
QPushButton#modelSeg { background: transparent; border: none; border-radius: 6px; color: @dim; font-weight: bold; min-height: 28px; padding: 0 4px; }
QPushButton#modelSeg:hover { color: @text; }
QPushButton#modelSeg:checked { background: @field; color: @text; border: 1px solid @border; }
QPushButton#modelPlane { min-height: 26px; padding: 0 4px; }
QPushButton#modelPlane:checked { border: 2px solid @accentBright; background: @accentSoft; }
QLineEdit#modelName { background: transparent; border: 1px solid transparent; padding: 0; min-height: 20px; }
QLineEdit#modelName:hover { border-color: @border; }
QLineEdit#modelName:focus { background: @field; border-color: @accentBright; }
QPushButton#modelMini { border: none; background: transparent; min-height: 0; padding: 0; }
QPushButton#modelMini:hover { background: @bg; border-radius: 5px; }
)"), c));
    m_view->setBackground(currentTheme().view1, currentTheme().view2);
    m_view->refreshModel();
    refreshTree();
}

void ModelWorkspace::setFileName(const QString &n) {
    m_fileName = n;
    m_file->setText(QFontMetrics(m_file->font()).elidedText(n, Qt::ElideMiddle, 170));
}

// ============================================================================================
// Belge ve geri al
// ============================================================================================
void ModelWorkspace::load(const QJsonObject &o) {
    closePanel();
    m_model.fromJson(o);
    m_hist = {m_model.toJson()};
    m_labels = {QString()};
    m_pos = 0;
    m_pending = -1;
    m_view->selection.clear();
    rebuild(true);
    refreshTree();
    emit changed();
}

void ModelWorkspace::commit(const QString &label) {
    m_hist.resize(size_t(m_pos + 1));
    m_labels.resize(size_t(m_pos + 1));
    m_hist.push_back(m_model.toJson());
    m_labels.push_back(label);
    if (m_hist.size() > 200) {
        m_hist.erase(m_hist.begin());
        m_labels.erase(m_labels.begin());
    }
    m_pos = int(m_hist.size()) - 1;
    m_beforePos = std::min(m_beforePos, m_pos);
    emit changed();
}

void ModelWorkspace::restore(const QJsonObject &doc) {
    const int sk = m_view->sketchId(), ed = m_edit;
    m_model.fromJson(doc);
    if (sk && m_model.find(sk)) {
        // Çizimin içinde kal
        m_model.upTo = std::max(0, m_model.indexOf(sk));
        m_model.rebuild();
        m_view->refreshModel();
        m_view->sketchReset();
        buildPanel();
    } else {
        if (sk) {
            m_view->endSketch();
            emit sketchModeChanged(false);
        }
        if (ed) closePanel();
        rebuild();
    }
    refreshTree();
    refreshCard();
}

// Adım penceresi açıkken değişen her değer kendi içinde geri alınır; ilk değere dönülünce Ctrl+Z pencereyi kapatır
void ModelWorkspace::notePanel() {
    if (!m_edit || isSketching() || m_choosing) return;
    const QJsonObject now = m_model.toJson();
    if (!m_panelHist.empty() && m_panelHist[size_t(m_panelPos)] == now) return;
    if (QApplication::mouseButtons() != Qt::NoButton) return QTimer::singleShot(150, this, &ModelWorkspace::notePanel);  // ok sürükleniyor: bırakınca tek adım
    const qint64 t = QDateTime::currentMSecsSinceEpoch();
    if (m_panelPos > 0 && t - m_panelAt < 400) --m_panelPos;  // yazılan rakamlar tek adım
    m_panelAt = t;
    m_panelHist.resize(m_panelHist.empty() ? 0 : size_t(m_panelPos + 1));
    m_panelHist.push_back(now);
    m_panelPos = int(m_panelHist.size()) - 1;
    emit changed();
}

void ModelWorkspace::stepPanel(int to) {
    m_panelPos = to;
    m_model.fromJson(m_panelHist[size_t(to)]);
    rebuild();
    refreshPick();
    refreshRegions();
    buildPanel();
    updateArrow();
    refreshTree();
    emit changed();
}

void ModelWorkspace::undo() {
    if (m_edit && !isSketching() && !m_choosing) {
        if (m_timer->isActive()) {
            rebuild();
        }
        if (m_panelPos > 0 && size_t(m_panelPos) < m_panelHist.size()) {
            stepPanel(m_panelPos - 1);
            return emit message(tr8("Son değer geri alındı."));
        }
        return cancel();  // değişen değer kalmadı: pencere kapanır
    }
    if (!canUndo()) return emit message(tr8("Geri alınacak bir şey yok."));
    const QString l = m_labels[size_t(m_pos)];
    --m_pos;
    restore(m_hist[size_t(m_pos)]);
    emit changed();
    emit message(tr8("Geri alındı: %1").arg(l));
}
void ModelWorkspace::redo() {
    if (m_edit && !isSketching() && !m_choosing) {
        if (m_panelPos + 1 < int(m_panelHist.size())) stepPanel(m_panelPos + 1);
        return;
    }
    if (!canRedo()) return emit message(tr8("Yinelenecek bir şey yok."));
    if (m_edit && !isSketching()) return;
    ++m_pos;
    restore(m_hist[size_t(m_pos)]);
    emit changed();
    emit message(tr8("Yinelendi: %1").arg(m_labels[size_t(m_pos)]));
}

void ModelWorkspace::rebuildSoon() { m_timer->start(); }

void ModelWorkspace::rebuild(bool fit) {
    m_timer->stop();
    // Düzenlenen adıma kadar kurulur; sonrakiler Tamam'da eklenir
    m_model.upTo = m_edit ? m_model.indexOf(m_edit) : -1;
    const bool had = m_view->shownMesh().bounds().valid;
    const bool wait = m_model.features.size() > 6 && !m_edit;
    if (wait) QApplication::setOverrideCursor(Qt::WaitCursor);
    m_model.rebuild();
    if (wait) QApplication::restoreOverrideCursor();
    refreshView();
    if (fit || (!had && m_model.hasSolid() && !isSketching())) m_view->fitModel();
    updateArrow();
    refreshCard();
    refreshNote();
    refreshTree();
    notePanel();
}

void ModelWorkspace::refreshView() {
    // Katıda görünen çizimler: gizlenmemiş olanlar + açık adımın çizimi
    std::set<int> vis;
    for (const auto &f : m_model.features)
        if (f.type == MF::SketchF && !f.off && (m_model.upTo < 0 || m_model.indexOf(f.id) <= m_model.upTo) && f.flag("show", m_model.dependents(f.id).empty())) vis.insert(f.id);
    if (const MF *f = cur()) {
        if (f->integer("sketch")) vis.insert(f->integer("sketch"));
        if (f->integer("path")) vis.insert(f->integer("path"));
        for (const auto &v : f->p[QStringLiteral("sketches")].toArray()) vis.insert(v.toInt());
    }
    m_view->shownSketches = vis;
    // Düzlemler ve helis eğrileri
    m_view->refShapes.clear();
    // Düzlem adımında temel henüz bir yüzey değilse seçilebilecek düzlemler de görünür
    if (const MF *f = cur(); f && f->type != MF::SketchF) m_view->planesShown = f->type == MF::RefPlane && f->integer("kind") != 2 && !f->p.contains(QStringLiteral("face")) ? 7 : 0;
    const int stop = m_model.upTo >= 0 ? m_model.upTo + 1 : m_model.roll >= 0 ? m_model.roll : int(m_model.features.size());
    const int path = cur() ? cur()->integer("path") : 0;
    for (int i = 0; i < std::min(stop, int(m_model.features.size())); ++i) {
        const MF &f = m_model.features[size_t(i)];
        if ((f.type != MF::RefPlane && f.type != MF::Helix) || f.off || m_model.errors.count(f.id)) continue;
        ModelView::RefShape r;
        r.id = f.id;
        r.name = f.name;
        r.plane = f.type == MF::RefPlane;
        r.on = (isGuide(f) && sketchShown(f)) || f.id == m_edit || f.id == path;
        if (r.plane ? !m_model.frame(f, r.f) : (r.pts = m_model.curve(f.id)).empty()) continue;
        m_view->refShapes.push_back(std::move(r));
    }
    m_view->refSel = m_edit ? m_edit : m_mark;
    refreshCheck();
    m_view->refreshModel();
}

// ============================================================================================
// Model ağacı
// ============================================================================================
std::vector<int> ModelWorkspace::sketchesBefore(int id) const {
    std::vector<int> o;
    for (const auto &f : m_model.features) {
        if (f.id == id) break;
        if (f.type == MF::SketchF) o.push_back(f.id);
    }
    return o;
}

QString ModelWorkspace::subtitle(const MF &f) const {
    const auto e = m_model.errors.find(f.id);
    if (e != m_model.errors.end()) return e->second;
    if (f.off) return tr8("Kapalı");
    auto mm = [](double v) { return num(v) + QStringLiteral(" mm"); };
    auto sk = [&] {
        const MF *s = m_model.find(f.integer("sketch"));
        return s ? s->name : tr8("Çizim yok");
    };
    switch (f.type) {
    case MF::SketchF: {
        int d = 0;
        for (const auto &c : f.sketch.cons) d += c.isDimension();
        static const char *pl[] = {"Üst düzlem", "Ön düzlem", "Yan düzlem"};
        const QString p = f.p.contains(QStringLiteral("face")) ? tr8("Yüzeyde") : m_model.find(f.integer("pf")) ? m_model.find(f.integer("pf"))->name : tr8(pl[std::clamp(f.integer("plane"), 0, 2)]);
        if (f.id == m_view->sketchId()) return p + tr8(", çiziliyor");
        return p + (d ? tr8(", %1 ölçü").arg(d) : tr8(", ölçüsüz"));
    }
    case MF::Extrude: return sk() + QStringLiteral(", ") + (f.integer("end") == 1 ? tr8("boydan boya") : f.integer("end") == 2 ? tr8("yüzeye kadar") : (f.integer("op") == MF::Cut ? tr8("derinlik ") : QString()) + mm(f.num("h", 10)));
    case MF::Revolve: return sk() + QStringLiteral(", ") + num(f.num("angle", 360)) + QStringLiteral("°");
    case MF::Sweep: {
        const MF *p = m_model.find(f.integer("path"));
        return sk() + (p ? tr8(", yol: ") + p->name : QString());
    }
    case MF::Loft: return tr8("%1 çizim arasında").arg(f.p[QStringLiteral("sketches")].toArray().size());
    case MF::Hole: {
        const int n = int(f.p[QStringLiteral("pts")].toArray().size());
        QString t = QStringLiteral("Ø%1").arg(num(f.num("dia", 10)));
        if (!f.p[QStringLiteral("bolt")].toString().isEmpty()) t = f.p[QStringLiteral("bolt")].toString();
        return (n > 1 ? tr8("%1 adet ").arg(n) : QString()) + t + (f.flag("through") ? tr8(", boydan boya") : tr8(", derinlik ") + num(f.num("depth", 20)));
    }
    case MF::Fillet:
    case MF::Chamfer: {
        const QJsonArray a = f.p[QStringLiteral("items")].toArray();
        std::set<double> r;
        for (const auto &v : a) r.insert(v.toObject()[QStringLiteral("r")].toDouble());
        QStringList l;
        for (double v : r) l << (f.type == MF::Fillet ? QStringLiteral("R") : QString()) + num(v);
        return tr8("%1 kenar, ").arg(a.size()) + l.join(QStringLiteral(" / "));
    }
    case MF::Shell: return tr8("Et kalınlığı ") + mm(f.num("t", 3));
    case MF::Draft: return tr8("%1 yüzey, ").arg(f.refs("faces").size()) + num(f.num("angle", 1)) + QStringLiteral("°");
    case MF::Pattern:
    case MF::Mirror: {
        const MF *s = m_model.find(f.integer("src"));
        const QString n = s ? s->name : tr8("Bütün parça");
        if (f.type == MF::Mirror) return n;
        return n + QStringLiteral(", ") + (f.flag("round") ? tr8("daire boyunca %1").arg(f.integer("n", 4)) : QStringLiteral("%1 × %2").arg(f.integer("nx", 2)).arg(f.integer("ny", 1)));
    }
    case MF::RefPlane: {
        if (f.integer("kind") == 2) return tr8("Üç noktadan");
        static const char *pl[] = {"Üst", "Ön", "Yan"};
        const MF *b = m_model.find(f.integer("pf"));
        const QString base = f.p.contains(QStringLiteral("face")) ? tr8("Yüzey") : b ? b->name : tr8(pl[std::clamp(f.integer("plane"), 0, 2)]);
        return base + QStringLiteral(", ") + (f.integer("kind") == 1 ? num(f.num("angle", 45)) + QStringLiteral("°") : mm(f.num("offset")));
    }
    case MF::Helix: {
        const MF *s = m_model.find(f.integer("sketch"));
        return (s ? s->name : QStringLiteral("Ø") + num(f.num("dia", 20))) + tr8(", adım %1, %2 tur").arg(num(f.num("pitch", 5)), num(f.num("turns", 5)));
    }
    case MF::Rib: return sk() + QStringLiteral(", ") + mm(f.num("t", 5));
    case MF::Wrap: return sk() + (f.integer("op") == MF::Cut ? tr8(", oyma ") : tr8(", kabartma ")) + mm(f.num("t", 1));
    case MF::Combine: return tr8(f.integer("op") == 0 ? "Tek gövde" : f.integer("op") == 1 ? "Son gövde çıkarıldı" : "Ortak kısım");
    case MF::Transform: return std::abs(f.num("scale", 100) - 100) > 1e-9 ? tr8("Ölçek %") + num(f.num("scale", 100), 4) : QStringLiteral("X%1 Y%2 Z%3").arg(num(f.num("dx")), num(f.num("dy")), num(f.num("dz")));
    case MF::Block: return QStringLiteral("%1 × %2 × %3 mm").arg(num(f.num("w", 100)), num(f.num("d", 60)), num(f.num("h", 30)));
    case MF::Cylinder: return QStringLiteral("Ø%1 × %2 mm").arg(num(f.num("dia", 50)), num(f.num("h", 40)));
    case MF::Import: return f.p[QStringLiteral("file")].toString();
    case MF::RemoveFaces: return tr8("%1 yüzey kapatıldı").arg(f.refs("faces").size());
    case MF::Mold: {
        static const char *o[] = {"Üst ve alt blok", "Üst blok", "Alt blok", "Kapalı kalıp", "Yan maçalar"};
        return tr8(o[std::clamp(f.integer("out"), 0, 4)]) + tr8(", bölme Z") + num(f.num("z")) + (std::abs(f.num("shrink")) > 1e-9 ? tr8(", çekme %") + num(f.num("shrink")) : QString());
    }
    case MF::Standard: {
        const int n = int(f.p[QStringLiteral("pts")].toArray().size());
        const auto k = moldparts::Kind(f.integer("kind"));
        return (n > 1 ? tr8("%1 adet ").arg(n) : QString()) + moldparts::kindName(k) + QLatin1Char(' ') + f.p[QStringLiteral("size")].toString() + (f.integer("what") == 1 ? tr8(", yalnız delik") : QString());
    }
    case MF::Gear: return tr8("Modül %1, %2 diş, genişlik %3").arg(num(f.num("mod", 2)), num(f.integer("teeth", 24)), num(f.num("width", 20)));
    case MF::Electrode: {
        const int w = f.integer("which");
        return tr8(w == 0 ? "Finiş, boşluk " : w == 1 ? "Kaba, boşluk " : "Finiş ve kaba, boşluk ") + (w != 1 ? num(f.num("fin", 0.1)) : QString()) + (w == 2 ? QStringLiteral(" / ") : QString()) + (w ? num(f.num("rough", 0.25)) : QString());
    }
    case MF::TypeCount: break;
    }
    return {};
}

void ModelWorkspace::featureMenu(int id, const QPoint &g) {
    if (m_edit && m_edit != id && !accept()) return;
    const MF *f = m_model.find(id);
    if (!f) return;
    QMenu m;
    m.addAction(tr8("Düzenle"), this, [this, id] {
        if (m_edit != id) edit(id, false);
    });
    if (const int s = f->integer("sketch"); s && m_model.find(s)) m.addAction(tr8("Çizimini düzenle"), this, [this, s] {
        if (m_edit && !accept()) return;
        edit(s, false);
    });
    m.addAction(tr8("Adını değiştir"), this, [this, id] {
        MF *f = m_model.find(id);
        bool ok = false;
        const QString t = QInputDialog::getText(this, tr8("Adını değiştir"), tr8("Ad"), QLineEdit::Normal, f->name, &ok).trimmed();
        if (!ok || t.isEmpty()) return;
        m_model.find(id)->name = t;
        commit(tr8("Ad"));
        refreshTree();
        if (m_edit == id) m_title->setText(t);
    });
    if (m_edit != id) {
        m.addAction(isGuide(*f) ? (sketchShown(*f) ? tr8("Gizle") : tr8("Göster")) : f->off ? tr8("Adımı aç") : tr8("Adımı kapat"), this, [this, id] { toggleFeature(id); });
        m.addAction(tr8("Buraya kadar geri sar"), this, [this, id] { rollTo(m_model.indexOf(id) + 1); });
        if (m_model.roll >= 0) m.addAction(tr8("Sona al"), this, [this] { rollTo(-1); });
    }
    if (f->type != MF::SketchF && m_edit != id) {
        m.addSeparator();
        m.addAction(tr8("Yukarı taşı"), this, [this, id] { moveFeature(id, -1); });
        m.addAction(tr8("Aşağı taşı"), this, [this, id] { moveFeature(id, 1); });
    }
    m.addSeparator();
    m.addAction(tr8("Sil"), this, [this, id] {
        if (m_edit == id) closePanel();
        removeFeature(id);
    });
    m.exec(g);
}

void ModelWorkspace::moveFeature(int id, int dir) {
    const int i = m_model.indexOf(id), j = i + dir;
    if (i < 0 || j < 0 || j >= int(m_model.features.size())) return;
    std::swap(m_model.features[size_t(i)], m_model.features[size_t(j)]);
    rebuild();
    if (!m_model.errors.empty()) {  // sırası değişince bozuluyorsa geri al
        std::swap(m_model.features[size_t(i)], m_model.features[size_t(j)]);
        rebuild();
        emit message(tr8("Bu adım komşusuna bağlı, yeri değiştirilemiyor."));
        return;
    }
    commit(tr8("Sıra"));
    refreshTree();
}

void ModelWorkspace::removeFeature(int id) {
    const MF *f = m_model.find(id);
    if (!f) return;
    const QString n = f->name;
    // Yalnız bu adımın kullandığı çizim ağaçta görünür kalır; ona bağlı adımlar hata gösterir
    const auto dep = m_model.dependents(id);
    m_model.remove(id);
    rebuild();
    commit(tr8("\"%1\" silindi").arg(n));
    refreshTree();
    emit message(dep.empty() ? tr8("\"%1\" silindi. Geri almak için Ctrl+Z.").arg(n) : tr8("\"%1\" silindi. Ona bağlı %2 adım uyarı veriyor. Geri almak için Ctrl+Z.").arg(n).arg(dep.size()));
}

void ModelWorkspace::deleteKey() {
    if (isSketching()) return m_view->deleteSelection();
    if (!m_edit && m_model.find(m_mark)) {
        const int id = m_mark;
        hideContext();
        m_mark = 0;
        m_view->setAccentFeature(0);
        return removeFeature(id);
    }
    if (m_edit) {
        const int id = m_edit;
        if (m_isNew) return cancel();
        closePanel();
        removeFeature(id);
    }
}

// ============================================================================================
// Adım başlat / düzenle / bitir
// ============================================================================================
void ModelWorkspace::start(Command c) {
    if (c == CSketch) return newSketch(true);
    if (m_edit && !accept()) return;
    const auto sel = m_view->selection;
    MF f;
    const bool solid = m_model.hasSolid();
    // Çizim isteyen komutlar: son kullanılmamış çizim, yoksa son çizim (geri alma çubuğunun altındakiler sayılmaz)
    int sk = 0;
    const auto markType = m_model.find(m_mark);
    for (const auto &x : m_model.features)
        if ((m_model.roll < 0 || m_model.indexOf(x.id) < m_model.roll) && x.type == MF::SketchF && (m_model.dependents(x.id).empty() || !sk || !m_model.dependents(sk).empty())) sk = x.id;
    if (markType && markType->type == MF::SketchF) sk = m_mark;  // ağaçta seçili çizim
    if ((c == CRib || c == CWrap) && !solid) return emit message(tr8("Önce bir parça gerekiyor: çizip Yükselt'e bas ya da Blok ekle."));
    if (c == CRib) {  // kaburganın çizgisi açık olur
        const MF *m = m_model.find(m_mark);
        if (!m || m->type != MF::SketchF) {
            sk = 0;
            for (const auto &x : m_model.features)
                if ((m_model.roll < 0 || m_model.indexOf(x.id) < m_model.roll) && x.type == MF::SketchF && !x.sketch.empty() && m_model.dependents(x.id).empty() && m_model.regions(x.sketch).empty()) sk = x.id;
        }
    }
    if (c == CWrap && !(markType && markType->type == MF::SketchF)) {
        sk = 0;
        for (const auto &x : m_model.features)
            if ((m_model.roll < 0 || m_model.indexOf(x.id) < m_model.roll) && x.type == MF::SketchF && m_model.dependents(x.id).empty() && !m_model.regions(x.sketch).empty()) sk = x.id;
    }
    if ((c <= CLoft || c == CRib || c == CWrap) && !sk) {
        m_pending = c;
        emit message(tr8("Önce çizim gerekiyor: şekli çiz, bitince \"%1\" açılacak.").arg(m_cmdActs[int(c)]->text()));
        if (c == CRib || c == CWrap) {
            // Düzlem seçimi: kaburgada iki duvarı kesen, sarmada silindirin karşısındaki düzlem
            m_view->selection.clear();
            newSketch(true);
        } else newSketch();
        return;
    }
    if (((c >= CHole && c <= CCombine) || c == CRemoveFaces || c == CTransform || c == CMold || c == CStandard || c == CElectrode) && !solid) {
        emit message(tr8("Önce bir parça gerekiyor: çizip Yükselt'e bas ya da Blok ekle."));
        return;
    }
    auto regions = [&] {
        const auto rg = m_model.regions(m_model.find(sk)->sketch);
        QJsonArray a;
        if (!rg.empty()) a.append(rg[0].toJson());
        // Yazı çizimi: bütün harfler
        const auto &ents = m_model.find(sk)->sketch.ents;
        if (!rg.empty() && rg[0].ents.size() == 1 && ents.count(rg[0].ents[0]) && ents.at(rg[0].ents[0]).type == SkEntity::Text) {
            a = {};
            for (const auto &r : rg) a.append(r.toJson());
        }
        return a;
    };
    const int op = MF::Add;
    switch (c) {
    case CExtrude:
    case CCut:
        f.type = MF::Extrude;
        f.p = {{QStringLiteral("sketch"), sk}, {QStringLiteral("regions"), regions()}, {QStringLiteral("op"), c == CCut ? int(MF::Cut) : op}, {QStringLiteral("h"), c == CCut ? 10 : 20}};
        break;
    case CRevolve: f.type = MF::Revolve; f.p = {{QStringLiteral("sketch"), sk}, {QStringLiteral("regions"), regions()}, {QStringLiteral("op"), op}, {QStringLiteral("angle"), 360}}; break;
    case CSweep: {
        f.type = MF::Sweep;
        // Kapalı bölgesi olan kesit, olmayan yol
        int prof = 0, path = 0;
        for (const auto &x : m_model.features)
            if (x.type == MF::SketchF && !x.sketch.empty()) (m_model.regions(x.sketch).empty() ? path : prof) = x.id;
            else if (x.type == MF::Helix && x.num("wire") <= 0) path = x.id;
        f.p = {{QStringLiteral("sketch"), prof ? prof : sk}, {QStringLiteral("path"), path}, {QStringLiteral("op"), op}};
        break;
    }
    case CLoft: {
        f.type = MF::Loft;
        QJsonArray a;
        for (const auto &x : m_model.features)
            if (x.type == MF::SketchF && m_model.dependents(x.id).empty() && !m_model.regions(x.sketch).empty()) a.append(x.id);
        f.p = {{QStringLiteral("sketches"), a}, {QStringLiteral("op"), op}};
        break;
    }
    case CHole: {
        f.type = MF::Hole;
        f.p = {{QStringLiteral("dia"), 10}, {QStringLiteral("depth"), 20}, {QStringLiteral("tip"), 118}, {QStringLiteral("pts"), QJsonArray()}};
        const QJsonObject last = QJsonDocument::fromJson(QSettings().value(QStringLiteral("model/hole")).toByteArray()).object();
        for (const QString &k : last.keys()) f.p[k] = last[k];
        break;
    }
    case CFillet:
    case CChamfer: {
        f.type = c == CFillet ? MF::Fillet : MF::Chamfer;
        QJsonArray a;
        for (const auto &s : sel)
            if (!s.face) a.append(QJsonObject{{QStringLiteral("edge"), s.ref.toJson()}, {QStringLiteral("r"), c == CFillet ? m_lastR : m_lastC}});
        f.p = {{QStringLiteral("items"), a}};
        break;
    }
    case CShell:
    case CDraft:
    case CRemoveFaces: {
        f.type = c == CShell ? MF::Shell : c == CDraft ? MF::Draft : MF::RemoveFaces;
        if (c == CShell) f.p = {{QStringLiteral("t"), 3}};
        if (c == CDraft) f.p = {{QStringLiteral("angle"), 1}, {QStringLiteral("z"), double(m_model.mesh().bounds().min.z())}};
        std::vector<ModelRef> r;
        for (const auto &s : sel)
            if (s.face) {
                if (c == CRemoveFaces) {
                    for (int k : m_model.pocketFaces(m_model.faceIndex(s.ref))) r.push_back(m_model.faces()[size_t(k)].ref);
                } else r.push_back(s.ref);
            }
        f.setRefs("faces", r);
        break;
    }
    case CPattern:
    case CMirror: {
        f.type = c == CPattern ? MF::Pattern : MF::Mirror;
        int src = 0;
        for (const auto &x : m_model.features)
            if (x.type == MF::Extrude || x.type == MF::Revolve || x.type == MF::Hole || x.type == MF::Sweep || x.type == MF::Loft || x.type == MF::Block || x.type == MF::Cylinder || x.type == MF::Standard || x.type == MF::Gear || x.type == MF::Rib || x.type == MF::Wrap || (x.type == MF::Helix && x.num("wire") > 0)) src = x.id;
        f.p = {{QStringLiteral("src"), src}};
        if (c == CPattern)
            for (const auto &k : {std::pair<const char *, double>{"nx", 2}, {"ny", 1}, {"nz", 1}, {"dx", 30}, {"dy", 30}, {"dz", 30}, {"n", 4}, {"angle", 360}, {"axis", 2}}) f.p[tr8(k.first)] = k.second;
        break;
    }
    case CCombine: f.type = MF::Combine; f.p = {{QStringLiteral("op"), 0}}; break;
    case CBlock: {
        f.type = MF::Block;
        f.p = {{QStringLiteral("w"), 100}, {QStringLiteral("d"), 60}, {QStringLiteral("h"), 30}, {QStringLiteral("ref"), 4}, {QStringLiteral("op"), op}};
        if (solid) f.p[QStringLiteral("z")] = double(m_model.mesh().bounds().max.z());
        break;
    }
    case CCylinder:
        f.type = MF::Cylinder;
        f.p = {{QStringLiteral("dia"), 50}, {QStringLiteral("h"), 40}, {QStringLiteral("axis"), 2}, {QStringLiteral("op"), op}};
        if (solid) f.p[QStringLiteral("z")] = double(m_model.mesh().bounds().max.z());
        break;
    case CTransform: f.type = MF::Transform; f.p = {{QStringLiteral("scale"), 100}}; break;
    case CMold: {
        f.type = MF::Mold;
        f.p = QJsonDocument::fromJson(QSettings().value(QStringLiteral("model/mold")).toByteArray()).object();
        for (const auto &k : {std::pair<const char *, double>{"shrink", 0}, {"mx", 30}, {"my", 30}, {"up", 30}, {"dn", 30}})
            if (!f.p.contains(tr8(k.first))) f.p[tr8(k.first)] = k.second;
        f.p[QStringLiteral("z")] = m_model.suggestedSplit();
        f.p[QStringLiteral("gap")] = std::round(double(m_model.mesh().bounds().size().z()) * 1.2 + 40);
        f.p[QStringLiteral("out")] = 0;
        break;
    }
    case CStandard: {
        f.type = MF::Standard;
        f.p = QJsonDocument::fromJson(QSettings().value(QStringLiteral("model/standard")).toByteArray()).object();
        if (!f.p.contains(QStringLiteral("d"))) f.p = standardDefaults(moldparts::Pillar, 2);
        f.p[QStringLiteral("pts")] = QJsonArray();
        break;
    }
    case CGear: {
        f.type = MF::Gear;
        f.p = {{QStringLiteral("mod"), 2}, {QStringLiteral("teeth"), 24}, {QStringLiteral("pa"), 20}, {QStringLiteral("width"), 20}, {QStringLiteral("bore"), 12}, {QStringLiteral("axis"), 2}, {QStringLiteral("op"), solid ? int(MF::NewBody) : op}};
        if (solid) f.p[QStringLiteral("z")] = double(m_model.mesh().bounds().max.z());
        break;
    }
    case CElectrode: {
        f.type = MF::Electrode;
        f.p = QJsonDocument::fromJson(QSettings().value(QStringLiteral("model/electrode")).toByteArray()).object();
        for (const auto &k : {std::pair<const char *, QJsonValue>{"fin", 0.1}, {"rough", 0.25}, {"which", 0}, {"ext", 5}, {"base", true}, {"bm", 5}, {"bh", 15}, {"side", 0}})
            if (!f.p.contains(tr8(k.first))) f.p[tr8(k.first)] = k.second;
        f.p[QStringLiteral("out")] = 0;
        std::vector<ModelRef> r;
        for (const auto &s : sel)
            if (s.face)
                for (int k : m_model.pocketFaces(m_model.faceIndex(s.ref))) r.push_back(m_model.faces()[size_t(k)].ref);
        f.setRefs("faces", r);
        break;
    }
    case CRefPlane: {
        f.type = MF::RefPlane;
        f.p = {{QStringLiteral("kind"), 0}, {QStringLiteral("plane"), std::max(0, m_view->planeSel)}, {QStringLiteral("offset"), 20}, {QStringLiteral("angle"), 45}};
        if (markType && markType->type == MF::RefPlane) f.p[QStringLiteral("pf")] = m_mark;
        for (const auto &s : sel) {
            const int k = s.face ? m_model.faceIndex(s.ref) : m_model.edgeIndex(s.ref);
            if (k < 0) continue;
            if (s.face && m_model.faces()[size_t(k)].kind == ModelFace::Plane) f.p[QStringLiteral("face")] = s.ref.toJson();
            if (!s.face && m_model.edges()[size_t(k)].kind == ModelEdge::Line) f.p[QStringLiteral("edge")] = s.ref.toJson();
        }
        if (f.p.contains(QStringLiteral("edge")) && f.p.contains(QStringLiteral("face"))) f.p[QStringLiteral("kind")] = 1, f.p[QStringLiteral("offset")] = 0;
        else f.p.remove(QStringLiteral("edge"));
        break;
    }
    case CHelix: {
        f.type = MF::Helix;
        f.p = {{QStringLiteral("dia"), 20}, {QStringLiteral("pitch"), 5}, {QStringLiteral("turns"), 5}, {QStringLiteral("op"), solid ? int(MF::NewBody) : op}};
        if (m_view->planeSel >= 0) f.p[QStringLiteral("plane")] = m_view->planeSel;
        if (markType && markType->type == MF::RefPlane) f.p[QStringLiteral("pf")] = m_mark;
        // Yalnız daire çizilmişse helis onun çevresinde döner
        for (const auto &x : m_model.features) {
            if (x.type != MF::SketchF || (x.id != m_mark && !m_model.dependents(x.id).empty())) continue;
            int circles = 0, other = 0;
            for (const auto &e : x.sketch.ents)
                if (!Sketch::reserved(e.first)) ++(e.second.type == SkEntity::Circle ? circles : other);
            if (circles == 1 && !other) f.p[QStringLiteral("sketch")] = x.id;
        }
        break;
    }
    case CRib: f.type = MF::Rib; f.p = {{QStringLiteral("sketch"), sk}, {QStringLiteral("t"), 5}, {QStringLiteral("side"), 0}}; break;
    case CWrap: {
        f.type = MF::Wrap;
        f.p = {{QStringLiteral("sketch"), sk}, {QStringLiteral("t"), 1}, {QStringLiteral("op"), op}};
        int only = -1, n = 0;
        for (size_t k = 0; k < m_model.faces().size(); ++k)
            if (m_model.faces()[k].kind == ModelFace::Cylinder) only = int(k), ++n;
        if (sel.size() == 1 && sel[0].face) f.p[QStringLiteral("face")] = sel[0].ref.toJson();
        else if (n == 1) f.p[QStringLiteral("face")] = m_model.faces()[size_t(only)].ref.toJson();
        break;
    }
    case CSketch:
    case CommandCount: return;
    }
    m_view->planeSel = -1;
    const QJsonObject before = m_model.toJson();
    const int id = m_model.add(f);
    m_before = before;
    edit(id, true);
    if ((c == CHole || c == CStandard) && sel.size() == 1 && sel[0].face) {
        const int k = m_model.faceIndex(sel[0].ref);
        if (k >= 0 && m_model.faces()[size_t(k)].kind == ModelFace::Plane) {
            cur()->p[QStringLiteral("face")] = sel[0].ref.toJson();
            buildPanel();
        }
    }
}

void ModelWorkspace::edit(int id, bool isNew) {
    if (!isNew) m_before = m_model.toJson();
    m_beforePos = m_pos;
    m_edit = id;
    m_tab = 1;
    m_mark = 0;
    hideContext();
    m_isNew = isNew;
    m_choosing = false;
    m_pickTo = false;
    m_view->selection.clear();
    const MF *f = m_model.find(id);
    if (!f) return;
    if (f->type == MF::SketchF) {
        beginSketchEdit(id);
        return;
    }
    // Eğimin başlangıç yüksekliği vb. önceki duruma göre: yalnız bu adıma kadar kur
    refreshPick();
    rebuild();
    refreshRegions();
    m_view->setAccentFeature(id);
    emit sketchModeChanged(false);  // şeritte Katı sekmesi
    buildPanel();
    updateArrow();
    refreshTree();
    m_panelHist.clear();
    m_panelPos = 0;
    notePanel();
    if (m_view->isVisible()) m_view->setFocus();
}

void ModelWorkspace::beginSketchEdit(int id) {
    m_edit = id;
    m_tab = 1;
    m_mark = 0;
    hideContext();
    m_view->planesShown = 0;
    m_choosing = false;
    m_model.upTo = m_model.indexOf(id);
    m_model.rebuild();
    m_view->setPick(ModelView::PickNone);
    m_view->setAccentFeature(0);
    m_view->setArrow(false);
    m_view->setRegions(0, {}, {});
    m_view->setMarks({});
    m_view->shownSketches.clear();
    m_view->beginSketch(id);
    if (m_model.hasSolid() || !m_model.find(id)->sketch.empty()) m_view->fitModel();
    m_finish->setEnabled(true);
    buildPanel();
    refreshTree();
    refreshCard();
    emit sketchModeChanged(true);
}

void ModelWorkspace::newSketch(bool ask) {
    if (m_edit && !accept()) return;
    m_before = m_model.toJson();
    m_beforePos = m_pos;
    MF f;
    bool ready = !m_model.hasSolid() && !ask;
    if (m_view->planeSel >= 0) {
        f.p[QStringLiteral("plane")] = m_view->planeSel;
        ready = true;
    }
    if (const MF *r = m_model.find(m_mark); r && r->type == MF::RefPlane) {
        f.p[QStringLiteral("pf")] = m_mark;
        ready = true;
    }
    m_view->planeSel = -1;
    hideContext();
    if (m_view->selection.size() == 1 && m_view->selection[0].face) {
        const int k = m_model.faceIndex(m_view->selection[0].ref);
        if (k >= 0 && m_model.faces()[size_t(k)].kind == ModelFace::Plane) {
            f.p[QStringLiteral("face")] = m_view->selection[0].ref.toJson();
            ready = true;
        }
    }
    m_view->selection.clear();
    m_isNew = true;
    const int id = m_model.add(f);
    if (ready) {
        beginSketchEdit(id);
        m_view->setTool(ModelView::Line);
        return;
    }
    // Parça var: önce düzlem ya da yüzey seçilir
    m_edit = id;
    m_tab = 1;
    m_mark = 0;
    m_choosing = true;
    m_view->planesShown = 7;
    m_view->setPick(ModelView::PickFaces);
    m_finish->setEnabled(false);
    buildPanel();
    refreshTree();
    refreshCard();
    emit sketchModeChanged(true);
}

void ModelWorkspace::setPlane(int plane) {
    MF *f = cur();
    if (!f) return;
    if (plane == 3) {  // yüzey seç
        if (!m_model.hasSolid() && m_model.indexOf(f->id) == 0) return note(tr8("Yüzey seçmek için önce bir parça olmalı."), true);
        const bool was = isSketching();
        if (was) m_view->endSketch();
        m_choosing = true;
        m_view->planesShown = 7;
        m_finish->setEnabled(false);
        m_view->setPick(ModelView::PickFaces);
        m_view->setView(Viewer::View::Iso);
        buildPanel();
        refreshCard();
        return;
    }
    if (!setBase(plane)) return;
    const bool fresh = f->sketch.empty();
    beginSketchEdit(f->id);
    if (!m_isNew || !fresh) commit(tr8("Çizim düzlemi"));
    if (fresh) m_view->setTool(ModelView::Line);
}

std::vector<int> ModelWorkspace::planesBefore(int id) const {
    std::vector<int> o;
    for (const auto &f : m_model.features) {
        if (f.id == id) break;
        if (f.type == MF::RefPlane && !f.off) o.push_back(f.id);
    }
    return o;
}

bool ModelWorkspace::setBase(int plane) {
    MF *f = cur();
    if (!f) return false;
    if (plane >= 100) {
        const auto l = planesBefore(f->id);
        if (std::find(l.begin(), l.end(), plane - 100) == l.end()) {
            note(tr8("Bu düzlem ağaçta bu adımdan sonra geliyor."), true);
            return false;
        }
        f->p[QStringLiteral("pf")] = plane - 100;
    } else {
        f->p.remove(QStringLiteral("pf"));
        f->p[QStringLiteral("plane")] = plane;
    }
    f->p.remove(QStringLiteral("face"));
    if (f->type != MF::SketchF) rebuildSoon();
    return true;
}

bool ModelWorkspace::accept() {
    if (!m_edit) return true;
    MF *f = cur();
    if (!f) {
        closePanel();
        return true;
    }
    if (f->type == MF::SketchF) {
        const bool empty = f->sketch.empty();
        const bool isNew = m_isNew;
        const int id = m_edit;
        const QJsonObject before = m_before;
        const int bp = m_beforePos;
        const QString name = f->name;
        closePanel();
        if (empty && isNew) {  // boş çizim iz bırakmaz
            m_pending = -1;
            m_model.fromJson(before);
            m_hist.resize(size_t(bp + 1));
            m_labels.resize(size_t(bp + 1));
            m_pos = bp;
            rebuild();
            refreshTree();
            emit changed();
            return true;
        }
        m_view->setView(Viewer::View::Iso);
        rebuild(true);
        if (m_hist[size_t(m_pos)] != m_model.toJson()) commit(name);
        refreshTree();
        const int p = m_pending;
        m_pending = -1;
        if (p >= 0 && m_model.find(id)) start(Command(p));
        else if (isNew) emit message(tr8("Çizim hazır. Yükselt ya da Kes ile katıya çevir."));
        return true;
    }
    if (m_timer->isActive()) rebuild();
    const auto e = m_model.errors.find(m_edit);
    if (e != m_model.errors.end() && (m_isNew || !m_before.isEmpty())) {
        const bool soft = f->type == MF::Fillet || f->type == MF::Chamfer ? e->second.contains(tr8("kalanlara")) : false;
        if (!soft) {
            note(e->second, true);
            emit message(e->second);
            return false;
        }
    }
    // Son değerler bir sonraki delik / radüs için hatırlanır
    if (f->type == MF::Hole) {
        QJsonObject k;
        for (const char *n : {"dia", "depth", "through", "kind", "cbDia", "cbDepth", "csDia", "csAngle", "tip", "bolt", "use"})
            if (f->p.contains(QLatin1String(n))) k[QLatin1String(n)] = f->p[QLatin1String(n)];
        QSettings().setValue(QStringLiteral("model/hole"), QJsonDocument(k).toJson(QJsonDocument::Compact));
    }
    if (f->type == MF::Mold) {
        QJsonObject k;
        for (const char *n : {"shrink", "mx", "my", "up", "dn", "slide", "slm", "sla", "slp"}) if (f->p.contains(QLatin1String(n))) k[QLatin1String(n)] = f->p[QLatin1String(n)];
        QSettings().setValue(QStringLiteral("model/mold"), QJsonDocument(k).toJson(QJsonDocument::Compact));
    }
    if (f->type == MF::Electrode) {
        QJsonObject k = f->p;
        for (const char *n : {"faces", "out", "side"}) k.remove(QLatin1String(n));
        QSettings().setValue(QStringLiteral("model/electrode"), QJsonDocument(k).toJson(QJsonDocument::Compact));
    }
    if (f->type == MF::Standard) {
        QJsonObject k = f->p;
        for (const char *n : {"pts", "face", "plane", "offset"}) k.remove(QLatin1String(n));
        QSettings().setValue(QStringLiteral("model/standard"), QJsonDocument(k).toJson(QJsonDocument::Compact));
    }
    const QString name = f->name;
    const bool isNew = m_isNew;
    // Adımın çizimi artık katının altında: çizgileri gizlenir
    closePanel();
    rebuild();
    if (m_hist[size_t(m_pos)] != m_model.toJson()) commit(isNew ? tr8("%1 eklendi").arg(name) : tr8("%1 değişti").arg(name));
    refreshTree();
    if (!m_model.errors.empty()) emit message(tr8("Bu değişiklikten sonra %1 adım uyarı veriyor; model ağacına bak.").arg(m_model.errors.size()));
    return true;
}

void ModelWorkspace::cancel() {
    if (!m_edit) return;
    const QJsonObject before = m_before;
    const bool sketch = isSketching();
    m_pending = -1;
    closePanel();
    m_model.fromJson(before);
    rebuild();
    if (sketch && m_pos != m_beforePos) {
        commit(tr8("Çizimden vazgeç"));  // yanlışlıkla basılırsa Ctrl+Z ile döner
        emit message(tr8("Çizim bırakıldı. Geri almak için Ctrl+Z."));
    }
    if (sketch) m_view->setView(Viewer::View::Iso);
    refreshTree();
    refreshCard();
}

void ModelWorkspace::closePanel() {
    const bool sk = isSketching() || m_choosing;
    m_timer->stop();
    if (isSketching()) m_view->endSketch();
    m_edit = 0;
    m_panelHist.clear();
    m_panelPos = 0;
    m_isNew = m_choosing = m_pickTo = false;
    m_view->planesShown = 0;
    m_height = nullptr;
    m_dimEdits.clear();
    m_finish->setEnabled(false);
    m_tab = 0;
    placeShell();
    m_view->setPick(ModelView::PickAny);
    m_view->setAccentFeature(0);
    m_view->setArrow(false);
    m_view->setRegions(0, {}, {});
    m_view->setMarks({});
    m_view->selection.clear();
    syncTools();
    if (sk) emit sketchModeChanged(false);
}

void ModelWorkspace::syncTools() {
    const int t = isSketching() ? int(m_view->tool()) : -1;
    for (auto it = m_toolActs.begin(); it != m_toolActs.end(); ++it) {
        QActionGroup *g = it.value()->actionGroup();
        if (g) g->setExclusive(false);
        it.value()->setChecked(it.key() == t);
        if (g) g->setExclusive(true);
    }
}

// ============================================================================================
// Seçim
// ============================================================================================
void ModelWorkspace::refreshPick() {
    const MF *f = cur();
    ModelView::Pick p = ModelView::PickAny;
    if (f) switch (f->type) {
        case MF::Extrude: p = m_pickTo ? ModelView::PickFaces : ModelView::PickRegions; break;
        case MF::Revolve:
        case MF::Sweep: p = ModelView::PickRegions; break;
        case MF::Hole:
        case MF::Standard:
        case MF::Shell:
        case MF::Draft:
        case MF::Electrode:
        case MF::RemoveFaces: p = ModelView::PickFaces; break;
        case MF::RefPlane: p = f->integer("kind") == 1 ? ModelView::PickAny : ModelView::PickFaces; break;
        case MF::Helix:
        case MF::Wrap: p = ModelView::PickFaces; break;
        case MF::Fillet:
        case MF::Chamfer: p = ModelView::PickEdges; break;
        default: p = ModelView::PickNone;
        }
    m_view->setPick(p);
}

void ModelWorkspace::refreshRegions() {
    const MF *f = cur();
    const MF *s = f ? m_model.find(f->integer("sketch")) : nullptr;
    if (!s || (f->type != MF::Extrude && f->type != MF::Revolve && f->type != MF::Sweep)) return m_view->setRegions(0, {}, {});
    auto rg = m_model.regions(s->sketch);
    std::vector<char> on(rg.size(), 0);
    const QJsonArray a = f->p[QStringLiteral("regions")].toArray();
    for (const auto &v : a)
        for (size_t i = 0; i < rg.size(); ++i)
            if (rg[i].contains({v.toObject()[QStringLiteral("x")].toDouble(), v.toObject()[QStringLiteral("y")].toDouble()})) on[i] = 1;
    if (a.isEmpty() && !on.empty()) on[0] = 1;
    m_view->setRegions(s->id, std::move(rg), std::move(on));
}

void ModelWorkspace::updateArrow() {
    const MF *f = cur();
    if (!f || f->type != MF::Extrude || f->integer("end") != 0) return m_view->setArrow(false);
    const MF *s = m_model.find(f->integer("sketch"));
    Frame fr;
    if (!s || !m_model.frame(*s, fr)) return m_view->setArrow(false);
    const QJsonArray a = f->p[QStringLiteral("regions")].toArray();
    QPointF q;
    if (!a.isEmpty()) {
        // Bölgenin sınır kutusunun ortası, dışarıda kalırsa iç noktası
        q = {a[0].toObject()[QStringLiteral("x")].toDouble(), a[0].toObject()[QStringLiteral("y")].toDouble()};
        for (const auto &r : m_model.regions(s->sketch))
            if (r.contains(q)) {
                QPointF lo(1e300, 1e300), hi(-1e300, -1e300);
                for (QPointF p : r.loops[0]) lo = {std::min(lo.x(), p.x()), std::min(lo.y(), p.y())}, hi = {std::max(hi.x(), p.x()), std::max(hi.y(), p.y())};
                if (r.contains((lo + hi) / 2)) q = (lo + hi) / 2;
                break;
            }
    } else {
        const auto rg = m_model.regions(s->sketch);
        if (rg.empty()) return m_view->setArrow(false);
        q = rg[0].inside;
    }
    double sg = f->integer("op") == MF::Cut ? -1 : 1;
    if (f->flag("rev")) sg = -sg;
    const double h = f->num("h", 10);
    m_view->setArrow(true, fr.at(q) + fr.n * (f->num("start") * sg), fr.n * sg, f->flag("both") ? h / 2 : h, num(h));
}

QString ModelWorkspace::edgeText(const ModelRef &r) const {
    const int i = m_model.edgeIndex(r);
    if (i < 0) return num(r.size, 1) + tr8(" mm kenar");
    const ModelEdge &e = m_model.edges()[size_t(i)];
    if (e.kind == ModelEdge::Circle) return (e.closed ? QStringLiteral("Ø%1 daire").arg(num(2 * e.radius, 2)) : QStringLiteral("R%1 yay").arg(num(e.radius, 2)));
    return num(e.length, 1) + (e.kind == ModelEdge::Line ? tr8(" mm düz kenar") : tr8(" mm eğri kenar"));
}
QString ModelWorkspace::faceText(const ModelRef &r) const {
    const int i = m_model.faceIndex(r);
    if (i < 0) return tr8("Yüzey");
    const ModelFace &f = m_model.faces()[size_t(i)];
    if (f.kind == ModelFace::Cylinder) return (f.concave ? QStringLiteral("Ø%1 delik / iç yüzey") : QStringLiteral("Ø%1 dış yüzey")).arg(num(2 * f.radius, 2));
    if (f.kind == ModelFace::Plane) {
        if (f.normal.z > 0.999) return QStringLiteral("Üst yüzey Z%1").arg(num(f.center.z, 2));
        if (f.normal.z < -0.999) return QStringLiteral("Alt yüzey Z%1").arg(num(f.center.z, 2));
        if (std::abs(f.normal.x) > 0.999) return QStringLiteral("Yan yüzey X%1").arg(num(f.center.x, 2));
        if (std::abs(f.normal.y) > 0.999) return QStringLiteral("Yan yüzey Y%1").arg(num(f.center.y, 2));
        return tr8("Eğik düz yüzey");
    }
    return f.kind == ModelFace::Cone ? tr8("Konik yüzey") : tr8("Eğri yüzey");
}

void ModelWorkspace::onPicked(int face, int edge, QVector3D p, bool add) {
    MF *f = cur();
    const QString own = QStringLiteral("f%1:").arg(m_edit);
    if (!f) {
        // Serbest seçim: bilgi, sonra Radüs / Delik / Yeni çizim bu seçimle başlar
        auto &sel = m_view->selection;
        if (!add) sel.clear();
        if (face >= 0 || edge >= 0) {
            ModelView::Sel s;
            s.face = face >= 0;
            s.ref = s.face ? m_model.faces()[size_t(face)].ref : m_model.edges()[size_t(edge)].ref;
            const auto it = std::find(sel.begin(), sel.end(), s);
            if (it != sel.end()) sel.erase(it);
            else sel.push_back(s);
        }
        m_mark = 0;
        m_view->planeSel = -1;
        m_view->setAccentFeature(0);
        m_view->refreshColors();
        refreshTree();
        refreshCard();
        if (sel.size() == 1) showContext(m_view->mapTo(this, m_view->mapFromGlobal(QCursor::pos())), sel[0].face ? CtxFace : CtxEdge);
        else hideContext();
        return;
    }
    if (m_choosing) {
        if (face < 0) return;
        const ModelFace &k = m_model.faces()[size_t(face)];
        if (k.kind != ModelFace::Plane) return note(tr8("Çizim için düz bir yüzey seç."), true);
        f->p[QStringLiteral("face")] = k.ref.toJson();
        f->p.remove(QStringLiteral("pf"));
        f->p[QStringLiteral("offset")] = 0;
        const bool fresh = f->sketch.empty();
        beginSketchEdit(f->id);
        if (!fresh) commit(tr8("Çizim düzlemi"));
        if (fresh) m_view->setTool(ModelView::Line);
        return;
    }
    switch (f->type) {
    case MF::Extrude:
        if (m_pickTo && face >= 0) {
            f->p[QStringLiteral("to")] = m_model.faces()[size_t(face)].ref.toJson();
            m_pickTo = false;
            refreshPick();
            rebuildSoon();
            buildPanel();
        }
        break;
    case MF::Fillet:
    case MF::Chamfer: {
        if (edge < 0) return;
        const ModelEdge &e = m_model.edges()[size_t(edge)];
        if (e.ref.key.contains(own)) return note(tr8("Bu kenarı bu adımın kendisi oluşturdu. Asıl kenarı seç ya da listeden çıkar."), true);
        QJsonArray a = f->p[QStringLiteral("items")].toArray();
        const double r = f->type == MF::Fillet ? m_lastR : m_lastC;
        std::vector<ModelRef> pick{e.ref};
        if (m_sameSize)
            for (const ModelEdge &x : m_model.edges())
                if (!(x.ref == e.ref) && x.kind == e.kind && std::abs(x.length - e.length) < 1e-3 && std::abs(x.radius - e.radius) < 1e-4 && !x.ref.key.contains(own)) pick.push_back(x.ref);
        for (const ModelRef &q : pick) a.append(QJsonObject{{QStringLiteral("edge"), q.toJson()}, {QStringLiteral("r"), r}});
        f->p[QStringLiteral("items")] = a;
        rebuildSoon();
        buildPanel();
        break;
    }
    case MF::Shell:
    case MF::Draft:
    case MF::Electrode:
    case MF::RemoveFaces: {
        if (face < 0) return;
        if (f->type == MF::Electrode && f->integer("out") == 1) return note(tr8("Yüzey seçmek için üstten \"Parçada\"ya geç."), true);
        const ModelRef k = m_model.faces()[size_t(face)].ref;
        if (k.key.startsWith(own)) return note(tr8("Bu yüzeyi bu adımın kendisi oluşturdu."), true);
        auto r = f->refs("faces");
        std::vector<ModelRef> pick{k};
        if (f->type == MF::RemoveFaces || (f->type == MF::Electrode && !m_oneFace)) {
            pick.clear();
            for (int i : m_model.pocketFaces(face)) pick.push_back(m_model.faces()[size_t(i)].ref);
        }
        for (const ModelRef &q : pick) {
            const auto it = std::find_if(r.begin(), r.end(), [&](const ModelRef &x) { return !x.key.isEmpty() && x.key == q.key; });
            if (it != r.end() && (pick.size() == 1 || f->type == MF::Electrode)) r.erase(it);
            else if (it == r.end()) r.push_back(q);
        }
        f->setRefs("faces", r);
        rebuildSoon();
        buildPanel();
        break;
    }
    case MF::Hole:
    case MF::Standard:
        if (face >= 0) addHole(face, p);
        break;
    case MF::RefPlane: {
        const int kind = f->integer("kind");
        if (kind == 2) {
            if (face < 0) return;
            QJsonArray a = f->p[QStringLiteral("pts3")].toArray();
            if (a.size() >= 3) a = QJsonArray();
            QJsonArray q;
            for (float v : {p.x(), p.y(), p.z()}) q.append(std::round(double(v) * 1e4) / 1e4);
            a.append(q);
            f->p[QStringLiteral("pts3")] = a;
        } else if (edge >= 0) {
            const ModelEdge &e = m_model.edges()[size_t(edge)];
            if (e.kind != ModelEdge::Line) return note(tr8("Düzlem düz bir kenarın çevresinde döner."), true);
            f->p[QStringLiteral("edge")] = e.ref.toJson();
        } else if (face >= 0) {
            const ModelFace &k = m_model.faces()[size_t(face)];
            if (k.kind != ModelFace::Plane) return note(tr8("Düz bir yüzeye tıkla."), true);
            f->p[QStringLiteral("face")] = k.ref.toJson();
            f->p.remove(QStringLiteral("pf"));
        } else return;
        rebuildSoon();
        buildPanel();
        break;
    }
    case MF::Helix: {
        if (face < 0 || f->integer("sketch")) return;
        const ModelFace &k = m_model.faces()[size_t(face)];
        if (k.ref.key.startsWith(own)) return;
        if (k.kind != ModelFace::Plane) return note(tr8("Helisin başlayacağı düz yüzeye tıkla."), true);
        f->p[QStringLiteral("face")] = k.ref.toJson();
        f->p.remove(QStringLiteral("pf"));
        // Daireye tıklandıysa merkezine oturur
        Frame fr;
        if (m_model.frame(*f, fr)) {
            const QPointF q = fr.to2d({p.x(), p.y(), p.z()});
            for (const ModelEdge &e : m_model.edges())
                if (e.kind == ModelEdge::Circle && (e.center.q() - p).length() < 1e-3f) f->p[QStringLiteral("cx")] = std::round(q.x() * 1e3) / 1e3, f->p[QStringLiteral("cy")] = std::round(q.y() * 1e3) / 1e3;
        }
        rebuildSoon();
        buildPanel();
        break;
    }
    case MF::Wrap: {
        if (face < 0) return;
        const ModelFace &k = m_model.faces()[size_t(face)];
        if (k.ref.key.startsWith(own)) return note(tr8("Bu yüzeyi bu adımın kendisi oluşturdu."), true);
        if (k.kind != ModelFace::Cylinder) return note(tr8("Silindir bir yüzeye tıkla."), true);
        f->p[QStringLiteral("face")] = k.ref.toJson();
        rebuildSoon();
        buildPanel();
        break;
    }
    default: break;
    }
}

void ModelWorkspace::addHole(int face, const QVector3D &p) {
    MF *f = cur();
    const ModelFace &k = m_model.faces()[size_t(face)];
    if (k.kind != ModelFace::Plane) return note(tr8("Düz bir yüzeye tıkla."), true);
    if (k.ref.key.startsWith(QStringLiteral("f%1:").arg(m_edit))) return note(tr8("Bu yüzeyi bu adımın kendisi oluşturdu."), true);
    QJsonArray a = f->p[QStringLiteral("pts")].toArray();
    const QJsonObject old = f->p[QStringLiteral("face")].toObject();
    if (!a.isEmpty() && ModelRef::fromJson(old).key != k.ref.key) return note((f->type == MF::Hole ? tr8("Bir adımdaki delikler aynı yüzeyde olur. Başka yüzey için yeni Delik ekle.") : tr8("Bir adımdaki elemanlar aynı yüzeyde olur. Başka yüzey için yeni Kalıp elemanı ekle.")), true);
    if (a.isEmpty()) f->p[QStringLiteral("face")] = k.ref.toJson();
    Frame fr;
    if (!m_model.frame(*f, fr)) return;
    QPointF q = fr.to2d({p.x(), p.y(), p.z()});
    // Yapışmadıysa 1 mm'ye yuvarlanır; tam ölçü kutuya yazılır
    auto rnd = [](double v) { return std::abs(v * 1000 - std::round(v * 1000)) < 0.02 ? std::round(v * 1000) / 1000 : v; };
    bool snapped = false;
    for (const ModelEdge &e : m_model.edges())
        if (e.kind == ModelEdge::Circle && (e.center.q() - p).length() < 1e-3f) snapped = true;
    q = snapped ? QPointF(rnd(q.x()), rnd(q.y())) : QPointF(std::round(q.x()), std::round(q.y()));
    a.append(QJsonArray{q.x(), q.y()});
    f->p[QStringLiteral("pts")] = a;
    rebuildSoon();
    buildPanel();
}

// ============================================================================================
// Ayar penceresi: parçalar
// ============================================================================================
void ModelWorkspace::clearPanel() {
    m_height = nullptr;
    m_dimEdits.clear();
    auto *w = new QWidget;
    w->setObjectName(QStringLiteral("modelForm"));
    m_form = new QVBoxLayout(w);
    m_form->setContentsMargins(15, 10, 15, 6);
    m_form->setSpacing(6);
    m_scroll->setWidget(w);  // eskisini siler
    m_scroll->viewport()->setAutoFillBackground(false);
}

void ModelWorkspace::setParam(const char *key, const QJsonValue &v, bool again) {
    MF *f = cur();
    if (!f) return;
    f->p[QLatin1String(key)] = v;
    updateArrow();
    rebuildSoon();
    if (again) QTimer::singleShot(0, this, &ModelWorkspace::buildPanel);
}

QLabel *ModelWorkspace::section(const QString &t) {
    auto *l = new QLabel(t);
    l->setObjectName(QStringLiteral("modelSection"));
    l->setIndent(0);
    l->setMargin(0);
    m_form->addWidget(l);
    return l;
}

QWidget *ModelWorkspace::row(const QString &label, QWidget *field, const QString &tip) {
    auto *w = new QWidget;
    auto *h = new QHBoxLayout(w);
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(8);
    auto *l = new QLabel(label);
    l->setObjectName(QStringLiteral("modelLabel"));
    if (!tip.isEmpty()) {
        l->setToolTip(tip);
        field->setToolTip(tip);
    }
    h->addWidget(l, 1);
    h->addWidget(field);
    m_form->addWidget(w);
    return w;
}

QLineEdit *ModelWorkspace::number(const QString &label, double v, const QString &unit, std::function<void(double)> set, const QString &tip) {
    auto *e = new NumEdit(v, unit, std::move(set));
    row(label, e, tip);
    return e;
}
QLineEdit *ModelWorkspace::param(const QString &label, const char *key, double def, const QString &unit, const QString &tip) {
    return number(label, cur()->num(key, def), unit, [this, key](double v) { setParam(key, v); }, tip);
}

void ModelWorkspace::toggle(const QString &label, bool on, std::function<void(bool)> set, const QString &tip) {
    auto *c = new QCheckBox;
    c->setChecked(on);
    makeSwitch(c);
    connect(c, &QCheckBox::toggled, this, [set](bool b) { set(b); });
    row(label, c, tip);
}

void ModelWorkspace::combo(const QString &label, const QStringList &items, int at, std::function<void(int)> set, const QString &tip) {
    auto *c = new QComboBox;
    c->addItems(items);
    c->setCurrentIndex(at);
    c->setFixedSize(label.isEmpty() ? 282 : 150, 30);
    c->setFocusPolicy(Qt::StrongFocus);
    connect(c, qOverload<int>(&QComboBox::activated), this, [set](int i) { set(i); });
    if (label.isEmpty()) m_form->addWidget(c);
    else row(label, c, tip);
}

void ModelWorkspace::segments(const QStringList &items, int at, std::function<void(int)> set) {
    auto *w = new QFrame;
    w->setObjectName(QStringLiteral("modelSegBox"));
    auto *h = new QHBoxLayout(w);
    h->setContentsMargins(3, 3, 3, 3);
    h->setSpacing(2);
    auto *g = new QButtonGroup(w);
    for (int i = 0; i < items.size(); ++i) {
        auto *b = new QPushButton(items[i]);
        b->setObjectName(QStringLiteral("modelSeg"));
        b->setCheckable(true);
        b->setChecked(i == at);
        b->setFocusPolicy(Qt::NoFocus);
        g->addButton(b, i);
        h->addWidget(b, 1);
    }
    connect(g, &QButtonGroup::idClicked, this, [set](int i) { set(i); });
    m_form->addWidget(w);
}

void ModelWorkspace::note(const QString &t, bool warn) {
    const RibbonColors &c = currentTheme().ribbon;
    m_noteBox->parentWidget()->setVisible(!t.isEmpty());
    m_note->setText(t);
    m_noteIcon->setPixmap(art::line(warn ? QStringLiteral("triangle-alert") : QStringLiteral("info"), warn ? c.warn : c.text).pixmap(QSize(18, 18), devicePixelRatioF()));
    placePanel();
}

QPushButton *ModelWorkspace::button(const QString &t, const QString &icon, std::function<void()> fn) {
    auto *b = new QPushButton(art::line(icon), QStringLiteral(" ") + t);
    b->setMinimumHeight(32);
    b->setFocusPolicy(Qt::NoFocus);
    connect(b, &QPushButton::clicked, this, [fn] { fn(); });
    m_form->addWidget(b);
    return b;
}

void ModelWorkspace::placePanel() {
    if (!m_panel || !m_view || !m_card) return;
    m_card->adjustSize();
    m_card->move(14, m_view->height() - m_card->height() - 14);
    placeShell();
}

// ============================================================================================
// Ayar penceresi: içerik
// ============================================================================================
void ModelWorkspace::buildPanel() {
    MF *f = cur();
    if (!f) return placeShell();
    const int scroll = m_scroll->verticalScrollBar()->value();
    clearPanel();
    m_title->setText(f->name);
    const bool sk = f->type == MF::SketchF;
    m_ok->setText(sk ? tr8("Çizimi bitir") : tr8("Tamam"));
    m_ok->setEnabled(!m_choosing);
    note(QString());
    if (sk) sketchPanel();
    else {
        const QStringList ops{tr8("Ekle"), tr8("Çıkar"), tr8("Yeni gövde")};
        auto opSeg = [&] {
            segments(ops, f->integer("op"), [this](int i) { setParam("op", i, true); });
        };
        switch (f->type) {
        case MF::Extrude: extrudePanel(*f); break;
        case MF::Revolve: {
            opSeg();
            section(tr8("Bölge"));
            sketchCombo("sketch", tr8("Çizim"));
            section(tr8("Döndürme"));
            QStringList l{tr8("Yatay eksen (X)"), tr8("Düşey eksen (Y)")};
            std::vector<int> ids{-1, -2};
            if (const MF *s = m_model.find(f->integer("sketch")))
                for (const auto &e : s->sketch.ents)
                    if (!Sketch::reserved(e.first) && e.second.type == SkEntity::Line) {
                        ids.push_back(e.first);
                        l << (e.second.construction ? tr8("Yardımcı çizgi, ") : tr8("Çizgi, ")) + num(s->sketch.length(e.first), 1);
                    }
            int at = 0;
            const int ax = f->integer("axis");
            for (size_t i = 0; i < ids.size(); ++i)
                if (ids[i] == ax) at = int(i);
            if (!ax)
                for (size_t i = 2; i < ids.size() && at < 2; ++i)
                    if (l[int(i)].startsWith(tr8("Yard"))) at = int(i);
            combo(tr8("Eksen"), l, at, [this, ids](int i) { setParam("axis", ids[size_t(i)]); }, tr8("Çizimdeki yardımcı çizgi eksen olarak kendiliğinden seçilir"));
            param(tr8("Açı"), "angle", 360, QStringLiteral("°"));
            toggle(tr8("Ters yön"), f->flag("rev"), [this](bool b) { setParam("rev", b); });
            break;
        }
        case MF::Sweep:
            opSeg();
            section(tr8("Çizimler"));
            sketchCombo("sketch", tr8("Kesit"));
            sketchCombo("path", tr8("Yol"));
            break;
        case MF::RefPlane: refPlanePanel(*f); break;
        case MF::Helix: helixPanel(*f); break;
        case MF::Wrap: wrapPanel(*f); break;
        case MF::Rib:
            section(tr8("Çizgi"));
            sketchCombo("sketch", tr8("Çizim"));
            section(tr8("Kaburga"));
            param(tr8("Kalınlık"), "t", 5, tr8("mm"));
            combo(tr8("Kalınlık yönü"), {tr8("İki yana eşit"), tr8("Bir yana"), tr8("Öbür yana")}, f->integer("side"), [this](int i) { setParam("side", i); });
            toggle(tr8("Ters yön"), f->flag("rev"), [this](bool b) { setParam("rev", b); }, tr8("Çizginin öbür tarafını doldurur"));
            break;
        case MF::Loft: {
            opSeg();
            section(tr8("Çizimler (sırayla)"));
            const QJsonArray a = f->p[QStringLiteral("sketches")].toArray();
            for (int s : sketchesBefore(f->id)) {
                bool on = false;
                for (const auto &v : a) on = on || v.toInt() == s;
                toggle(m_model.find(s)->name, on, [this, s](bool b) {
                    QJsonArray a = cur()->p[QStringLiteral("sketches")].toArray();
                    if (b) a.append(s);
                    else
                        for (int i = a.size() - 1; i >= 0; --i)
                            if (a[i].toInt() == s) a.removeAt(i);
                    setParam("sketches", a);
                });
            }
            section(tr8("Seçenek"));
            toggle(tr8("Düz geçiş"), f->flag("ruled"), [this](bool b) { setParam("ruled", b); }, tr8("Kesitler arası düz çizgiyle; kapalıyken yumuşak"));
            break;
        }
        case MF::Hole: holePanel(*f); break;
        case MF::Fillet:
        case MF::Chamfer: edgePanel(*f); break;
        case MF::Shell:
            section(tr8("Et kalınlığı"));
            param(tr8("Kalınlık"), "t", 3, tr8("mm"));
            toggle(tr8("Dışa doğru"), f->flag("out"), [this](bool b) { setParam("out", b); }, tr8("Şimdiki dış yüzey iç yüzey olur"));
            section(tr8("Açık kalan yüzeyler"));
            refList("faces", true);
            break;
        case MF::Draft:
            section(tr8("Eğim"));
            param(tr8("Açı"), "angle", 1, QStringLiteral("°"));
            param(tr8("Başladığı Z"), "z", 0, tr8("mm"), tr8("Bu yükseklikte ölçü değişmez, buradan sonra duvar yatar"));
            toggle(tr8("Ters yön"), f->flag("rev"), [this](bool b) { setParam("rev", b); });
            section(tr8("Duvarlar"));
            refList("faces", true);
            button(tr8("Bütün dik duvarlar"), QStringLiteral("list-checks"), [this] {
                MF *f = cur();
                // Adımın kendisi olmadan: duvarların eğimsiz hali
                const auto keep = f->refs("faces");
                f->setRefs("faces", {});
                rebuild();
                std::vector<ModelRef> r;
                for (const auto &x : m_model.faces())
                    if ((x.kind == ModelFace::Plane || x.kind == ModelFace::Cylinder) && std::abs(std::abs(x.normal.z) - (x.kind == ModelFace::Plane ? 0 : 1)) < 1e-6) r.push_back(x.ref);
                f->setRefs("faces", r.empty() ? keep : r);
                rebuild();
                buildPanel();
            });
            break;
        case MF::Pattern:
        case MF::Mirror: patternPanel(*f); break;
        case MF::Combine:
            segments({tr8("Birleştir"), tr8("Çıkar"), tr8("Ortak")}, f->integer("op"), [this](int i) { setParam("op", i, true); });
            break;
        case MF::Transform:
            section(tr8("Taşı"));
            param(QStringLiteral("X"), "dx", 0, tr8("mm"));
            param(QStringLiteral("Y"), "dy", 0, tr8("mm"));
            param(QStringLiteral("Z"), "dz", 0, tr8("mm"));
            section(tr8("Döndür"));
            param(tr8("X etrafında"), "rx", 0, QStringLiteral("°"));
            param(tr8("Y etrafında"), "ry", 0, QStringLiteral("°"));
            param(tr8("Z etrafında"), "rz", 0, QStringLiteral("°"));
            section(tr8("Ölçek"));
            param(tr8("Ölçek"), "scale", 100, QStringLiteral("%"), tr8("Çekme payı: %0,5 çekme için 100,5 yaz"));
            break;
        case MF::Block: {
            opSeg();
            section(tr8("Ölçü"));
            param(tr8("En (X)"), "w", 100, tr8("mm"));
            param(tr8("Boy (Y)"), "d", 60, tr8("mm"));
            param(tr8("Yükseklik (Z)"), "h", 30, tr8("mm"));
            section(tr8("Yeri"));
            const std::vector<int> ref{4, 0, 2, 6, 8};
            const int at = int(std::find(ref.begin(), ref.end(), f->integer("ref", 4)) - ref.begin());
            combo(tr8("Tutma yeri"), {tr8("Ortası"), tr8("Sol ön köşe"), tr8("Sağ ön köşe"), tr8("Sol arka köşe"), tr8("Sağ arka köşe")}, std::min(at, 4), [this, ref](int i) { setParam("ref", ref[size_t(i)]); });
            param(QStringLiteral("X"), "x", 0, tr8("mm"));
            param(QStringLiteral("Y"), "y", 0, tr8("mm"));
            param(tr8("Alt Z"), "z", 0, tr8("mm"));
            break;
        }
        case MF::Cylinder:
            opSeg();
            section(tr8("Ölçü"));
            param(tr8("Çap"), "dia", 50, tr8("mm"));
            param(tr8("Boy"), "h", 40, tr8("mm"));
            combo(tr8("Ekseni"), {QStringLiteral("X"), QStringLiteral("Y"), QStringLiteral("Z")}, f->integer("axis", 2), [this](int i) { setParam("axis", i); });
            section(tr8("Yeri"));
            param(QStringLiteral("X"), "x", 0, tr8("mm"));
            param(QStringLiteral("Y"), "y", 0, tr8("mm"));
            param(QStringLiteral("Z"), "z", 0, tr8("mm"));
            break;
        case MF::Mold: {
            const int o = f->integer("out");
            const bool sl = f->flag("slide");
            QStringList seg{tr8("Açık"), tr8("Üst"), tr8("Alt"), tr8("Kapalı")};
            if (sl) seg << tr8("Yan");
            segments(seg, o, [this](int i) { setParam("out", i, true); });
            section(tr8("Parça"));
            param(tr8("Çekme payı"), "shrink", 0, QStringLiteral("%"), tr8("Parça bu kadar büyütülür: ABS için 0,5, PP için 1,5 gibi"));
            param(tr8("Bölme yüzeyi Z"), "z", 0, tr8("mm"), tr8("Üst ve alt bloğun birleştiği yükseklik (parçanın kendi ölçüsünde)"));
            button(tr8("En geniş yerden böl"), QStringLiteral("split"), [this] {
                m_model.upTo = m_model.indexOf(m_edit) - 1;  // kalıptan önceki parça
                m_model.rebuild();
                const double z = m_model.suggestedSplit();
                setParam("z", z);
                rebuild();
                buildPanel();
            });
            section(tr8("Blok payı"));
            param(tr8("Yanlar X"), "mx", 30, tr8("mm"), tr8("Parçanın sağında ve solunda kalan et"));
            param(tr8("Yanlar Y"), "my", 30, tr8("mm"));
            param(tr8("Üst et"), "up", 30, tr8("mm"), tr8("Parçanın en üstünden bloğun üstüne"));
            param(tr8("Alt et"), "dn", 30, tr8("mm"), tr8("Parçanın en altından bloğun altına"));
            section(tr8("Yan maça"));
            toggle(tr8("Yan maça çıkar"), sl, [this](bool b) {
                if (!b && cur()->integer("out") == 4) cur()->p[QStringLiteral("out")] = 0;
                setParam("slide", b, true);
            }, tr8("Yandan delik ya da cep gibi düz çıkmayan yerler için sürgü ayrılır; yönü kendiliğinden bulunur"));
            if (sl) {
                param(tr8("Kenar payı"), "slm", 5, tr8("mm"), tr8("Sürgü yüzü, delikten ya da cepten bu kadar taşar"));
                param(tr8("Yan yüz açısı"), "sla", 5, QStringLiteral("°"), tr8("Sürgü dışa doğru bu açıyla genişler, açılırken sürtmez"));
                toggle(tr8("Bölme yüzeyine otursun"), f->flag("slp", true), [this](bool b) { setParam("slp", b); }, tr8("Sürgü alt bloğun üstünde kayar. Kapalıyken yalnız ters açılı yerin çevresi ayrılır"));
            }
            if (o == 0) {
                section(tr8("Görünüm"));
                param(tr8("Açıklık"), "gap", 60, tr8("mm"), tr8("Üst blok bu kadar yukarıda gösterilir"));
            }
            if (o == 1 || o == 4) {
                section(tr8("İşleme"));
                toggle(o == 1 ? tr8("Gözü yukarı çevir") : tr8("Yüzü yukarı çevir"), f->flag("flip"), [this](bool b) { setParam("flip", b); }, o == 1 ? tr8("Üst blok ters döner, bölme yüzeyi üste bakar; frezede böyle işlenir") : tr8("Sürgülerin parçaya bakan yüzü üste gelir, yan yana dizilir; frezede böyle işlenir"));
            }
            break;
        }
        case MF::Import: opSeg(); break;
        case MF::Standard: standardPanel(*f); break;
        case MF::Gear: gearPanel(*f); break;
        case MF::Electrode: {
            segments({tr8("Parçada"), tr8("İşlemeye hazır")}, f->integer("out"), [this](int i) { setParam("out", i, true); });
            section(tr8("Kıvılcım boşluğu (tek yönde)"));
            const int w = f->integer("which");
            combo(tr8("Elektrot"), {tr8("Finiş"), tr8("Kaba"), tr8("Finiş + kaba")}, w, [this](int i) { setParam("which", i, true); });
            if (w != 1) param(tr8("Finiş boşluğu"), "fin", 0.1, tr8("mm"), tr8("Elektrot her yandan bu kadar küçük olur. Tezgahında kullandığın değeri yaz"));
            if (w != 0) param(tr8("Kaba boşluğu"), "rough", 0.25, tr8("mm"), tr8("Elektrot her yandan bu kadar küçük olur. Tezgahında kullandığın değeri yaz"));
            section(tr8("Gövde"));
            param(tr8("Uzatma"), "ext", 5, tr8("mm"), tr8("Cebin ağzından tabana kadar; kıvılcımın pisliği buradan çıkar"));
            param(tr8("Yana taşma"), "side", 0, tr8("mm"), tr8("Cebin yanı açıksa elektrot dışarı bu kadar taşar"));
            toggle(tr8("Taban"), f->flag("base", true), [this](bool b) { setParam("base", b, true); }, tr8("Bağlama ve sıfırlama için düz blok; bir köşesi kesik"));
            if (f->flag("base", true)) {
                param(tr8("Taban payı"), "bm", 5, tr8("mm"), tr8("Elektrotun çevresinde kalan basamak"));
                param(tr8("Taban yüksekliği"), "bh", 15, tr8("mm"));
            }
            if (f->integer("out") == 1) break;
            section(tr8("İşlenecek yüzeyler"));
            toggle(tr8("Yalnız tıklanan yüzey"), m_oneFace, [this](bool b) { m_oneFace = b; }, tr8("Kapalıyken cebin bütün yüzeyleri birlikte seçilir"));
            refList("faces", true);
            break;
        }
        case MF::RemoveFaces:
            section(tr8("Kapatılacak yüzeyler"));
            refList("faces", true);
            break;
        default: break;
        }
    }
    m_form->addStretch(1);
    refreshNote();
    placePanel();
    QTimer::singleShot(0, this, [this, scroll] {
        placePanel();
        m_scroll->verticalScrollBar()->setValue(scroll);
    });
}

void ModelWorkspace::sketchCombo(const char *key, const QString &label) {
    QStringList l;
    auto ids = sketchesBefore(m_edit);
    if (qstrcmp(key, "path") == 0)  // helis de yol olur
        for (const auto &x : m_model.features) {
            if (x.id == m_edit) break;
            if (x.type == MF::Helix) ids.push_back(x.id);
        }
    int at = -1;
    for (size_t i = 0; i < ids.size(); ++i) {
        l << m_model.find(ids[i])->name;
        if (ids[i] == cur()->integer(key)) at = int(i);
    }
    combo(label, l, at, [this, ids, key](int i) {
        MF *f = cur();
        if (i < 0 || i >= int(ids.size())) return;
        f->p[QLatin1String(key)] = ids[size_t(i)];
        if (qstrcmp(key, "sketch") == 0) {
            f->p[QStringLiteral("regions")] = QJsonArray();
            const auto rg = m_model.regions(m_model.find(ids[size_t(i)])->sketch);
            if (!rg.empty() && f->type != MF::Wrap && f->type != MF::Rib) f->p[QStringLiteral("regions")] = QJsonArray{rg[0].toJson()};
        }
        rebuild();
        refreshRegions();
        updateArrow();
        QTimer::singleShot(0, this, &ModelWorkspace::buildPanel);
    });
}

void ModelWorkspace::refList(const char *key, bool face) {
    const auto r = cur()->refs(key);
    // Kabukta / silmede yüzey artık yok: adı seçildiği andaki bilgiden
    for (size_t i = 0; i < r.size(); ++i) {
        auto *b = new QPushButton(art::line(QStringLiteral("x")), QString());
        b->setObjectName(QStringLiteral("modelMini"));
        b->setFixedSize(26, 26);
        b->setFocusPolicy(Qt::NoFocus);
        connect(b, &QPushButton::clicked, this, [this, key, i] {
            auto r = cur()->refs(key);
            if (i < r.size()) r.erase(r.begin() + long(i));
            cur()->setRefs(key, r);
            rebuildSoon();
            QTimer::singleShot(0, this, &ModelWorkspace::buildPanel);
        });
        const QString t = face ? faceText(r[i]) : edgeText(r[i]);
        row(QStringLiteral("%1. %2").arg(i + 1).arg(t), b, tr8("Listeden çıkar"));
        if (i == 11 && r.size() > 13) {
            m_form->addWidget(new QLabel(tr8("ve %1 yüzey daha").arg(r.size() - 12)));
            break;
        }
    }
    if (r.size() > 1) button(tr8("Seçimi temizle"), QStringLiteral("eraser"), [this, key] {
        cur()->setRefs(key, {});
        rebuildSoon();
        QTimer::singleShot(0, this, &ModelWorkspace::buildPanel);
    });
}

void ModelWorkspace::baseCombo(const QString &label) {
    const MF *f = cur();
    QStringList l{tr8("Üst düzlem"), tr8("Ön düzlem"), tr8("Yan düzlem")};
    std::vector<int> code{0, 1, 2};
    int at = f->integer("plane");
    for (int id : planesBefore(m_edit)) {
        if (id == f->integer("pf")) at = int(code.size());
        code.push_back(100 + id);
        l << m_model.find(id)->name;
    }
    if (f->p.contains(QStringLiteral("face"))) {
        at = int(code.size());
        code.push_back(-1);
        l << faceText(ModelRef::fromJson(f->p[QStringLiteral("face")].toObject()));
    }
    combo(label, l, at, [this, code](int i) {
        if (i < 0 || i >= int(code.size()) || code[size_t(i)] < 0) return;
        if (setBase(code[size_t(i)])) QTimer::singleShot(0, this, &ModelWorkspace::buildPanel);
    }, tr8("Modelde düz bir yüzeye ya da düzleme tıklayarak da seçilir"));
}

void ModelWorkspace::refPlanePanel(MF &f) {
    const int kind = f.integer("kind");
    segments({tr8("Paralel"), tr8("Açılı"), tr8("Üç nokta")}, kind, [this](int i) {
        setParam("kind", i, true);
        if (i == 1) setParam("offset", 0);
        refreshPick();
    });
    if (kind == 2) {
        section(tr8("Noktalar"));
        const QJsonArray a = f.p[QStringLiteral("pts3")].toArray();
        const char *ax[] = {"X", "Y", "Z"};
        for (int i = 0; i < a.size(); ++i)
            for (int k = 0; k < 3; ++k)
                number(tr8("%1. nokta %2").arg(i + 1).arg(tr8(ax[k])), a[i].toArray()[k].toDouble(), tr8("mm"), [this, i, k](double v) {
                    QJsonArray a = cur()->p[QStringLiteral("pts3")].toArray(), q = a[i].toArray();
                    q[k] = v;
                    a[i] = q;
                    setParam("pts3", a);
                });
        if (!a.isEmpty()) button(tr8("Noktaları temizle"), QStringLiteral("eraser"), [this] { setParam("pts3", QJsonArray(), true); });
    } else {
        section(tr8("Temel"));
        baseCombo(tr8("Düzlem"));
        if (kind == 0) param(tr8("Uzaklık"), "offset", 0, tr8("mm"));
        else {
            const QJsonObject e = f.p[QStringLiteral("edge")].toObject();
            QStringList l{tr8("Düzlemin X ekseni"), tr8("Düzlemin Y ekseni")};
            if (!e.isEmpty()) l << edgeText(ModelRef::fromJson(e));
            combo(tr8("Çevresinde"), l, !e.isEmpty() ? 2 : f.integer("hinge", 1) - 1, [this](int i) {
                if (i > 1) return;
                cur()->p.remove(QStringLiteral("edge"));
                setParam("hinge", i + 1, true);
            }, tr8("Modelde düz bir kenara tıklayarak da seçilir"));
            param(tr8("Açı"), "angle", 45, QStringLiteral("°"));
        }
    }
    toggle(tr8("Yüzünü ters çevir"), f.flag("rev"), [this](bool b) { setParam("rev", b); }, tr8("Çizimin öne bakan yüzü değişir"));
}

void ModelWorkspace::helixPanel(MF &f) {
    section(tr8("Yeri"));
    QStringList l{tr8("Ölçüyle")};
    std::vector<int> ids{0};
    int at = 0;
    for (int s : sketchesBefore(m_edit)) {
        const auto &en = m_model.find(s)->sketch.ents;
        if (std::none_of(en.begin(), en.end(), [](const auto &e) { return !Sketch::reserved(e.first) && e.second.type == SkEntity::Circle; })) continue;
        if (s == f.integer("sketch")) at = int(ids.size());
        ids.push_back(s);
        l << m_model.find(s)->name;
    }
    combo(tr8("Daire"), l, at, [this, ids](int i) {
        setParam("sketch", ids[size_t(std::max(0, i))], true);
        refreshPick();
    }, tr8("Çizimdeki dairenin çevresinde ya da ölçü yazarak"));
    if (!at) {
        baseCombo(tr8("Düzlem"));
        param(tr8("Çap"), "dia", 20, tr8("mm"));
        param(tr8("Merkez X"), "cx", 0, tr8("mm"));
        param(tr8("Merkez Y"), "cy", 0, tr8("mm"));
    }
    section(tr8("Helis"));
    param(tr8("Adım"), "pitch", 5, tr8("mm"), tr8("Bir turda ilerleme"));
    param(tr8("Tur sayısı"), "turns", 5, QString());
    number(tr8("Boy"), f.num("pitch", 5) * f.num("turns", 5), tr8("mm"), [this](double v) {
        const double p = cur()->num("pitch", 5);
        if (v > 0 && p > 0) setParam("turns", v / p, true);
    }, tr8("Yazınca tur sayısı buna göre değişir"));
    param(tr8("Başlangıç açısı"), "a0", 0, QStringLiteral("°"));
    param(tr8("Koniklik"), "taper", 0, QStringLiteral("°"), tr8("Artı: yukarı doğru genişler"));
    toggle(tr8("Sol sarım"), f.flag("left"), [this](bool b) { setParam("left", b); });
    toggle(tr8("Ters yön"), f.flag("rev"), [this](bool b) { setParam("rev", b); });
    section(tr8("Yay"));
    const bool wire = f.num("wire") > 0;
    toggle(tr8("Yay teli yap"), wire, [this](bool b) {
        const double w = std::max(0.1, std::round(cur()->num("pitch", 5) * 4) / 10);
        setParam("wire", b ? w : 0.0, true);
    }, tr8("Kapalıyken yalnız eğri: Süpür komutunda yol olarak seçilir"));
    if (wire) {
        param(tr8("Tel çapı"), "wire", 2, tr8("mm"));
        segments({tr8("Ekle"), tr8("Çıkar"), tr8("Yeni gövde")}, f.integer("op"), [this](int i) { setParam("op", i, true); });
    }
}

void ModelWorkspace::wrapPanel(MF &f) {
    const bool cut = f.integer("op") == MF::Cut;
    segments({tr8("Kabartma"), tr8("Oyma")}, cut ? 1 : 0, [this](int i) { setParam("op", i, true); });
    section(tr8("Sarılacak şekil"));
    sketchCombo("sketch", tr8("Çizim"));
    section(tr8("Silindir"));
    const QJsonObject k = f.p[QStringLiteral("face")].toObject();
    auto *l = new QLabel(k.isEmpty() ? tr8("Modelde silindir yüzeye tıkla") : faceText(ModelRef::fromJson(k)));
    l->setObjectName(QStringLiteral("modelLabel"));
    m_form->addWidget(l);
    section(tr8("Ölçü"));
    param(cut ? tr8("Derinlik") : tr8("Yükseklik"), "t", 1, tr8("mm"));
    toggle(tr8("Arka yüze"), f.flag("rev"), [this](bool b) { setParam("rev", b); }, tr8("Silindirin öbür tarafına sarar"));
}

void ModelWorkspace::extrudePanel(MF &f) {
    segments({tr8("Ekle"), tr8("Çıkar"), tr8("Yeni gövde")}, f.integer("op"), [this](int i) { setParam("op", i, true); });
    section(tr8("Bölge"));
    sketchCombo("sketch", tr8("Çizim"));
    const MF *s = m_model.find(f.integer("sketch"));
    const int total = s ? int(m_model.regions(s->sketch).size()) : 0;
    const int n = std::max(total ? 1 : 0, int(f.p[QStringLiteral("regions")].toArray().size()));
    combo(tr8("Seçili bölge"), {tr8("%1 / %2 bölge").arg(n).arg(total), tr8("Hepsini seç"), tr8("Yalnız dıştaki")}, 0, [this](int i) {
        MF *f = cur();
        const MF *s = m_model.find(f->integer("sketch"));
        if (!s || !i) return;
        QJsonArray a;
        for (const auto &r : m_model.regions(s->sketch)) {
            a.append(r.toJson());
            if (i == 2) break;
        }
        f->p[QStringLiteral("regions")] = a;
        refreshRegions();
        rebuildSoon();
        QTimer::singleShot(0, this, &ModelWorkspace::buildPanel);
    }, tr8("Bölgeleri ekranda tıklayarak da seçip bırakabilirsin"));
    const bool cut = f.integer("op") == MF::Cut;
    section(cut ? tr8("Derinlik") : tr8("Yükseklik"));
    const int end = f.integer("end");
    combo(tr8("Bitiş"), {tr8("Ölçüye kadar"), tr8("Boydan boya"), tr8("Yüzeye kadar")}, end, [this](int i) {
        m_pickTo = i == 2;
        setParam("end", i, true);
        refreshPick();
    });
    if (end == 0) m_height = param(cut ? tr8("Derinlik") : tr8("Yükseklik"), "h", 10, tr8("mm"));
    if (end == 2)
        button(f.p.contains(QStringLiteral("to")) && !m_pickTo ? faceText(ModelRef::fromJson(f.p[QStringLiteral("to")].toObject())) : tr8("Bitiş yüzeyine tıkla"), QStringLiteral("mouse-pointer-click"), [this] {
            m_pickTo = true;
            refreshPick();
            refreshNote();
        });
    param(tr8("Eğim açısı"), "draft", 0, QStringLiteral("°"), tr8("Artı: uca doğru daralır (kalıptan çıkma yönü)"));
    if (end != 2) {
        toggle(tr8("Ters yön"), f.flag("rev"), [this](bool b) { setParam("rev", b); });
        toggle(tr8("İki yöne birden"), f.flag("both"), [this](bool b) { setParam("both", b); });
    }
    param(tr8("Başlangıç kayması"), "start", 0, tr8("mm"), tr8("Çizim düzleminden bu kadar ötede başlar"));
}

void ModelWorkspace::holePanel(MF &f) {
    section(tr8("Delik"));
    // Cıvata: anma ölçüsüne göre delik, fatura ve havşa kendiliğinden gelir
    QStringList l{tr8("Elle ölçü")};
    int at = 0;
    const QString bolt = f.p[QStringLiteral("bolt")].toString();
    for (const BoltSize &b : boltSizes()) {
        if (bolt.section(QLatin1Char(' '), 0, 0) == QLatin1String(b.name)) at = int(l.size());
        l << QLatin1String(b.name);
    }
    auto applyBolt = [this](int i, int use) {
        MF *f = cur();
        if (i <= 0) {
            f->p.remove(QStringLiteral("bolt"));
        } else {
            const BoltSize &b = boltSizes()[size_t(i - 1)];
            static const char *un[] = {" imbus", " havşa başlı", " boşluk deliği", " diş altı"};
            f->p[QStringLiteral("bolt")] = QLatin1String(b.name) + tr8(un[use]);
            f->p[QStringLiteral("use")] = use;
            f->p[QStringLiteral("dia")] = use == 3 ? b.tap : b.clear;
            f->p[QStringLiteral("kind")] = use == 0 ? 1 : use == 1 && b.csDia > 0 ? 2 : 0;
            f->p[QStringLiteral("cbDia")] = b.cbDia;
            f->p[QStringLiteral("cbDepth")] = b.cbDepth;
            if (b.csDia > 0) f->p[QStringLiteral("csDia")] = b.csDia;
            f->p[QStringLiteral("csAngle")] = 90;
            f->p[QStringLiteral("through")] = use != 3;
            if (use == 3) f->p[QStringLiteral("depth")] = std::round(b.d * 2.5);
        }
        rebuildSoon();
        QTimer::singleShot(0, this, &ModelWorkspace::buildPanel);
    };
    const int use = f.integer("use");
    combo(tr8("Cıvata"), l, at, [applyBolt, use](int i) { applyBolt(i, use); });
    if (at > 0) combo(tr8("Kullanım"), {tr8("İmbus başı gömülü"), tr8("Havşa başlı"), tr8("Boşluk deliği"), tr8("Diş altı matkap")}, use, [applyBolt, at](int i) { applyBolt(at, i); });
    const int kind = f.integer("kind");
    if (!at) combo(tr8("Biçim"), {tr8("Düz"), tr8("Faturalı"), tr8("Havşalı")}, kind, [this](int i) { setParam("kind", i, true); });
    param(tr8("Delik çapı"), "dia", 10, tr8("mm"));
    if (kind == 1) {
        param(tr8("Fatura çapı"), "cbDia", 18, tr8("mm"));
        param(tr8("Fatura derinliği"), "cbDepth", 9, tr8("mm"));
    } else if (kind == 2) {
        param(tr8("Havşa çapı"), "csDia", 18, tr8("mm"));
        param(tr8("Havşa açısı"), "csAngle", 90, QStringLiteral("°"));
    }
    toggle(tr8("Boydan boya"), f.flag("through"), [this](bool b) { setParam("through", b, true); });
    if (!f.flag("through")) {
        param(tr8("Derinlik"), "depth", 20, tr8("mm"), tr8("Silindirik kısmın derinliği; matkap ucu bunun altında kalır"));
        param(tr8("Uç açısı"), "tip", 118, QStringLiteral("°"), tr8("Matkap ucu 118 ya da 140; düz dip için 180"));
    }
    pointList(f, true);
}

void ModelWorkspace::pointList(const MF &f, bool sketchCenters) {
    section(tr8("Yerleri"));
    const QJsonArray a = f.p[QStringLiteral("pts")].toArray();
    for (int i = 0; i < a.size() && i < 40; ++i) {
        auto *w = new QWidget;
        auto *h = new QHBoxLayout(w);
        h->setContentsMargins(0, 0, 0, 0);
        h->setSpacing(5);
        h->addWidget(new QLabel(QStringLiteral("%1.").arg(i + 1)));
        for (int k = 0; k < 2; ++k) {
            auto *e = new NumEdit(a[i].toArray()[k].toDouble(), k ? QStringLiteral("Y") : QStringLiteral("X"), [this, i, k](double v) {
                QJsonArray a = cur()->p[QStringLiteral("pts")].toArray();
                QJsonArray q = a[i].toArray();
                q[k] = v;
                a[i] = q;
                setParam("pts", a);
            });
            e->setFixedWidth(106);
            h->addWidget(e);
        }
        auto *b = new QPushButton(art::line(QStringLiteral("x")), QString());
        b->setObjectName(QStringLiteral("modelMini"));
        b->setFixedSize(26, 26);
        connect(b, &QPushButton::clicked, this, [this, i] {
            QJsonArray a = cur()->p[QStringLiteral("pts")].toArray();
            a.removeAt(i);
            setParam("pts", a, true);
        });
        h->addWidget(b);
        m_form->addWidget(w);
    }
    if (!a.isEmpty()) {
        button(f.type == MF::Hole ? tr8("Yanına bir delik daha") : tr8("Yanına bir tane daha"), QStringLiteral("plus"), [this] {
            QJsonArray a = cur()->p[QStringLiteral("pts")].toArray();
            const QJsonArray q = a.last().toArray();
            a.append(QJsonArray{q[0].toDouble() + 20, q[1]});
            setParam("pts", a, true);
        });
        button(tr8("Simetrik dört köşe yap"), QStringLiteral("copy"), [this] {
            // İlk deliğin X ve Y'si aynalanır (sıfıra göre)
            const QJsonArray q = cur()->p[QStringLiteral("pts")].toArray().first().toArray();
            const double x = std::abs(q[0].toDouble()), y = std::abs(q[1].toDouble());
            QJsonArray a;
            for (int sx : {-1, 1})
                for (int sy : {-1, 1})
                    if ((x > 1e-9 || sx > 0) && (y > 1e-9 || sy > 0)) a.append(QJsonArray{sx * x, sy * y});
            setParam("pts", a, true);
        });
    }
    if (!sketchCenters) return;
    // Çizimdeki noktalar ve dairelerin merkezleri
    std::vector<int> sk;
    for (int s : sketchesBefore(f.id)) {
        for (const auto &e : m_model.find(s)->sketch.ents)
            if (e.second.type == SkEntity::Circle) {
                sk.push_back(s);
                break;
            }
    }
    if (!sk.empty()) button(tr8("%1 dairelerinin merkezleri").arg(m_model.find(sk.back())->name), QStringLiteral("circle-dot"), [this, id = sk.back()] {
        MF *f = cur();
        const MF *s = m_model.find(id);
        Frame fs, fh;
        if (!f->p.contains(QStringLiteral("face")) && f->p[QStringLiteral("pts")].toArray().isEmpty()) {
            // Yüzey seçilmediyse çizimin düzlemi
            f->p[QStringLiteral("plane")] = s->integer("plane");
            f->p[QStringLiteral("offset")] = s->num("offset");
            if (s->p.contains(QStringLiteral("face"))) f->p[QStringLiteral("face")] = s->p[QStringLiteral("face")];
        }
        if (!m_model.frame(*s, fs) || !m_model.frame(*f, fh)) return;
        QJsonArray a;
        std::set<int> seen;
        for (const auto &e : s->sketch.ents)
            if (e.second.type == SkEntity::Circle && !e.second.construction && seen.insert(e.second.p[0]).second) {
                const QPointF q = fh.to2d(fs.at(s->sketch.at(e.second.p[0])));
                a.append(QJsonArray{q.x(), q.y()});
            }
        setParam("pts", a, true);
    });
}

void ModelWorkspace::standardPanel(MF &f) {
    using namespace moldparts;
    const Kind kind = Kind(std::clamp(f.integer("kind"), 0, int(KindCount) - 1));
    segments({tr8("Delik + eleman"), tr8("Yalnız delik"), tr8("Eleman")}, f.integer("what"), [this](int i) { setParam("what", i); });
    section(tr8("Eleman"));
    QStringList l;
    for (int k = 0; k < KindCount; ++k) l << kindName(Kind(k));
    const auto swap = [this](Kind k, int i) {  // yeni ölçü, yerler aynı
        MF *f = cur();
        const QJsonObject n = standardDefaults(k, i), old = f->p;
        f->p = n;
        for (const char *q : {"pts", "face", "plane", "offset", "what"})
            if (old.contains(QLatin1String(q))) f->p[QLatin1String(q)] = old[QLatin1String(q)];
        if (Kind(old[QStringLiteral("kind")].toInt()) == k)
            for (const char *q : {"plate", "len", "seal", "play", "away"})
                if (old.contains(QLatin1String(q))) f->p[QLatin1String(q)] = old[QLatin1String(q)];
        rebuildSoon();
        QTimer::singleShot(0, this, &ModelWorkspace::buildPanel);
    };
    combo(tr8("Tür"), l, kind, [swap](int i) { swap(Kind(i), i == Pillar || i == Bush ? 2 : 4); });
    const auto &sz = sizes(kind);
    l.clear();
    int at = 0;
    for (size_t i = 0; i < sz.size(); ++i) {
        l << sz[i].name;
        if (sz[i].name == f.p[QStringLiteral("size")].toString()) at = int(i);
    }
    combo(tr8("Ölçü"), l, at, [swap, kind](int i) { swap(kind, i); }, standard(kind));
    if (kind == Pillar || kind == Bush) {
        param(kind == Pillar ? tr8("Kayan çap") : tr8("İç çap"), "d", 20, tr8("mm"));
        param(tr8("Oturan çap"), "fit", 28, tr8("mm"), tr8("Plakadaki yatak çapı (H7)"));
    }
    if (kind != Bolt && kind != Dowel) {
        param(tr8("Baş çapı"), "head", 32, tr8("mm"));
        param(tr8("Baş yüksekliği"), "headH", 6, tr8("mm"));
    }
    section(tr8("Boy"));
    if (kind == Pillar || kind == Bush) param(tr8("Plaka kalınlığı"), "plate", 40, tr8("mm"), tr8("Elemanın oturduğu plaka; yatak bu kadar derin açılır"));
    if (kind == Pillar) param(tr8("Plakadan çıkan boy"), "len", 60, tr8("mm"));
    if (kind == Bolt) {
        param(tr8("Üst plaka"), "plate", 30, tr8("mm"), tr8("Buraya kadar boşluk deliği, altında diş altı matkap deliği açılır"));
        param(tr8("Cıvata boyu"), "len", 40, tr8("mm"), tr8("Başın altından ölçülür"));
    }
    if (kind == Dowel) param(tr8("Pim boyu"), "len", 40, tr8("mm"));
    if (kind == Ejector) {
        param(tr8("H7 delik boyu"), "seal", 20, tr8("mm"), tr8("Kalıp yüzeyinden bu kadarı tam çapında, gerisi boşluklu"));
        param(tr8("Arkadaki boşluk"), "play", 0.5, tr8("mm"), tr8("Deliğin geri kalanı pimden bu kadar büyük (çapta)"));
        param(tr8("Başın uzaklığı"), "away", 0, tr8("mm"), tr8("İtici plakası bloktan bu kadar aşağıda; pim boyu buna göre uzar"));
    }
    pointList(f, true);
}

void ModelWorkspace::gearPanel(MF &f) {
    segments({tr8("Ekle"), tr8("Çıkar"), tr8("Yeni gövde")}, f.integer("op"), [this](int i) {
        cur()->p[QStringLiteral("inner")] = i == 1;  // kesilen dişli iç dişlidir
        setParam("op", i, true);
    });
    const bool inner = f.flag("inner");
    section(inner ? tr8("İç dişli") : tr8("Dişli"));
    param(tr8("Modül"), "mod", 2, tr8("mm"));
    number(tr8("Diş sayısı"), f.integer("teeth", 24), tr8("adet"), [this](double v) { setParam("teeth", int(std::lround(v))); });
    param(tr8("Kavrama açısı"), "pa", 20, QStringLiteral("°"));
    param(tr8("Profil kaydırma"), "shift", 0, QStringLiteral("×m"), tr8("x katsayısı; 17 dişten azında 0,3 - 0,5 verince diş dibi oyulmaz"));
    param(tr8("Diş boşluğu"), "play", 0, tr8("mm"), tr8("Bölüm dairesinde dişin incelmesi. Eşiyle boşluk ikisine paylaştırılır"));
    section(tr8("Gövde"));
    param(tr8("Genişlik"), "width", 20, tr8("mm"));
    if (!inner) {
        param(tr8("Delik çapı"), "bore", 0, tr8("mm"), tr8("0: deliksiz"));
        if (f.num("bore") > 0) toggle(tr8("Kama kanalı"), f.flag("key"), [this](bool b) { setParam("key", b); }, tr8("DIN 6885: genişlik ve derinlik delik çapına göre gelir"));
    }
    section(tr8("Yeri"));
    combo(tr8("Ekseni"), {QStringLiteral("X"), QStringLiteral("Y"), QStringLiteral("Z")}, f.integer("axis", 2), [this](int i) { setParam("axis", i); });
    param(QStringLiteral("X"), "x", 0, tr8("mm"));
    param(QStringLiteral("Y"), "y", 0, tr8("mm"));
    param(QStringLiteral("Z"), "z", 0, tr8("mm"));
    param(tr8("Döndür"), "phase", 0, QStringLiteral("°"), tr8("Eşiyle dişleri denk getirmek için"));
    button(tr8("Tel Erozyon için DXF kaydet"), QStringLiteral("save"), [this] { saveGearDxf(); });
}

void ModelWorkspace::saveGearDxf() {
    const MF *f = cur();
    if (!f || f->type != MF::Gear) return;
    const gear::Spec s = gearSpec(*f);
    const gear::Outline o = gear::outline(s);
    if (!o.error.isEmpty()) return note(o.error, true);
    QSettings st;
    QString p = QFileDialog::getSaveFileName(this, tr8("Dişliyi DXF kaydet"), st.value(QStringLiteral("model/dir")).toString() + tr8("/disli-m%1-z%2.dxf").arg(num(s.module)).arg(s.teeth), QStringLiteral("DXF (*.dxf)"));
    if (p.isEmpty()) return;
    if (QFileInfo(p).suffix().isEmpty()) p += QStringLiteral(".dxf");
    st.setValue(QStringLiteral("model/dir"), QFileInfo(p).absolutePath());
    const double bore = s.inner ? 0 : f->num("bore");
    const lathe::KeySize k = bore > 0 && f->flag("key") ? lathe::keyForBore(bore) : lathe::KeySize();
    QString err;
    if (!gear::writeDxf(p, o, f->num("phase"), bore, k.width, k.depth, &err)) QMessageBox::warning(this, tr8("DXF kaydedilemedi"), err);
    else emit message(tr8("DXF kaydedildi: %1. FurCam Tel'de aç.").arg(QFileInfo(p).fileName()));
}

void ModelWorkspace::edgePanel(MF &f) {
    const bool fil = f.type == MF::Fillet;
    section(tr8("Kenarlar"));
    const QJsonArray a = f.p[QStringLiteral("items")].toArray();
    if (a.size() > 1)
        number(tr8("Hepsine aynı"), a[0].toObject()[QStringLiteral("r")].toDouble(), tr8("mm"), [this, fil](double v) {
            QJsonArray a = cur()->p[QStringLiteral("items")].toArray();
            for (int i = 0; i < a.size(); ++i) {
                QJsonObject o = a[i].toObject();
                o[QStringLiteral("r")] = v;
                a[i] = o;
            }
            (fil ? m_lastR : m_lastC) = v;
            setParam("items", a);
            for (QLineEdit *e : m_scroll->widget()->findChildren<QLineEdit *>())
                if (e->property("item").isValid()) static_cast<NumEdit *>(e)->show(v);
        });
    // Kenarın adı, adım uygulanmadan önceki parçadan: seçildiği andaki bilgi saklanır
    for (int i = 0; i < a.size(); ++i) {
        const QJsonObject o = a[i].toObject();
        auto *w = new QWidget;
        auto *h = new QHBoxLayout(w);
        h->setContentsMargins(0, 0, 0, 0);
        h->setSpacing(4);
        const ModelRef r = ModelRef::fromJson(o[QStringLiteral("edge")].toObject());
        QString t = o[QStringLiteral("t")].toString();
        if (t.isEmpty()) {
            t = edgeText(r);
            QJsonArray b = cur()->p[QStringLiteral("items")].toArray();
            QJsonObject q = o;
            q[QStringLiteral("t")] = t;
            b[i] = q;
            cur()->p[QStringLiteral("items")] = b;
        }
        h->addWidget(new QLabel(QStringLiteral("%1. %2").arg(i + 1).arg(t)), 1);
        auto *e = new NumEdit(o[QStringLiteral("r")].toDouble(), tr8("mm"), [this, i, fil](double v) {
            QJsonArray a = cur()->p[QStringLiteral("items")].toArray();
            QJsonObject o = a[i].toObject();
            o[QStringLiteral("r")] = v;
            a[i] = o;
            (fil ? m_lastR : m_lastC) = v;
            setParam("items", a);
        });
        e->setProperty("item", true);
        e->setFixedWidth(96);
        h->addWidget(e);
        auto *b = new QPushButton(art::line(QStringLiteral("x")), QString());
        b->setObjectName(QStringLiteral("modelMini"));
        b->setFixedSize(24, 26);
        connect(b, &QPushButton::clicked, this, [this, i] {
            QJsonArray a = cur()->p[QStringLiteral("items")].toArray();
            a.removeAt(i);
            setParam("items", a, true);
        });
        h->addWidget(b);
        m_form->addWidget(w);
    }
    if (a.isEmpty()) number(fil ? tr8("Radüs") : tr8("Pah"), fil ? m_lastR : m_lastC, tr8("mm"), [this, fil](double v) { (fil ? m_lastR : m_lastC) = v; }, tr8("Seçilecek kenarlara verilecek değer"));
    section(tr8("Seçenek"));
    toggle(tr8("Aynı ölçüdekileri de seç"), m_sameSize, [this](bool b) { m_sameSize = b; }, tr8("Tıkladığın kenarla aynı boy ve çaptaki bütün kenarlar birlikte seçilir"));
}

void ModelWorkspace::patternPanel(MF &f) {
    const bool mir = f.type == MF::Mirror;
    if (!mir) segments({tr8("Sıra"), tr8("Daire")}, f.flag("round") ? 1 : 0, [this](int i) { setParam("round", i == 1, true); });
    section(mir ? tr8("Aynalanacak") : tr8("Çoğaltılacak"));
    QStringList l;
    std::vector<int> ids;
    l << tr8("Bütün parça");
    ids.push_back(0);
    for (const auto &x : m_model.features) {
        if (x.id == f.id) break;
        if (x.type == MF::Extrude || x.type == MF::Revolve || x.type == MF::Hole || x.type == MF::Sweep || x.type == MF::Loft || x.type == MF::Block || x.type == MF::Cylinder || x.type == MF::Pattern || x.type == MF::Mirror || x.type == MF::Import || x.type == MF::Standard || x.type == MF::Gear || x.type == MF::Rib || x.type == MF::Wrap || (x.type == MF::Helix && x.num("wire") > 0)) {
            l << x.name;
            ids.push_back(x.id);
        }
    }
    const int at = int(std::find(ids.begin(), ids.end(), f.integer("src")) - ids.begin());
    combo(tr8("Adım"), l, at < int(ids.size()) ? at : 0, [this, ids](int i) { setParam("src", ids[size_t(i)], true); });
    auto count = [&](const QString &t, const char *k, int def) {
        number(t, f.integer(k, def), tr8("adet"), [this, k](double v) { setParam(k, int(std::lround(v))); });
    };
    if (mir) {
        section(tr8("Ayna"));
        combo(tr8("Ayna düzlemi"), {tr8("Sağ / sol (X)"), tr8("Ön / arka (Y)"), tr8("Üst / alt (Z)")}, f.integer("plane"), [this](int i) { setParam("plane", i); });
        param(tr8("Konumu"), "offset", 0, tr8("mm"), tr8("Ayna düzleminin X, Y ya da Z değeri"));
        if (f.integer("src") == 0) toggle(tr8("Aslı da kalsın"), f.flag("keep", true), [this](bool b) { setParam("keep", b); }, tr8("Kapalıyken parçanın kendisi ters çevrilir (sağ / sol eş parça)"));
    } else if (f.flag("round")) {
        section(tr8("Daire boyunca"));
        count(tr8("Adet (aslı dahil)"), "n", 4);
        param(tr8("Toplam açı"), "angle", 360, QStringLiteral("°"));
        combo(tr8("Eksen"), {QStringLiteral("X"), QStringLiteral("Y"), QStringLiteral("Z")}, f.integer("axis", 2), [this](int i) { setParam("axis", i, true); });
        const int ax = f.integer("axis", 2);
        if (ax != 0) param(tr8("Merkez X"), "cx", 0, tr8("mm"));
        if (ax != 1) param(tr8("Merkez Y"), "cy", 0, tr8("mm"));
        if (ax != 2) param(tr8("Merkez Z"), "cz", 0, tr8("mm"));
    } else {
        section(tr8("X yönünde"));
        count(tr8("Adet"), "nx", 2);
        param(tr8("Aralık"), "dx", 30, tr8("mm"));
        section(tr8("Y yönünde"));
        count(tr8("Adet"), "ny", 1);
        param(tr8("Aralık"), "dy", 30, tr8("mm"));
        section(tr8("Z yönünde"));
        count(tr8("Adet"), "nz", 1);
        param(tr8("Aralık"), "dz", 30, tr8("mm"));
    }
}

void ModelWorkspace::sketchPanel() {
    MF &f = *cur();
    // ---- Düzlem ----
    section(tr8("Çizim düzlemi"));
    {
        auto *w = new QWidget;
        auto *h = new QHBoxLayout(w);
        h->setContentsMargins(0, 0, 0, 0);
        h->setSpacing(6);
        const bool face = f.p.contains(QStringLiteral("face"));
        const int at = m_choosing ? -1 : face ? 3 : f.integer("pf") ? 4 : f.integer("plane");
        const char *n[] = {"Üst", "Ön", "Yan", "Yüzey"};
        for (int i = 0; i < 4; ++i) {
            auto *b = new QPushButton(tr8(n[i]));
            b->setObjectName(QStringLiteral("modelPlane"));
            b->setCheckable(true);
            b->setChecked(i == at);
            b->setFocusPolicy(Qt::NoFocus);
            connect(b, &QPushButton::clicked, this, [this, i] { QTimer::singleShot(0, this, [this, i] { setPlane(i); }); });
            h->addWidget(b, 1);
        }
        m_form->addWidget(w);
    }
    if (const auto pl = planesBefore(f.id); !pl.empty()) {
        QStringList l{tr8("Ana düzlem ya da yüzey")};
        int at = 0;
        for (int id : pl) {
            if (id == f.integer("pf") && !f.p.contains(QStringLiteral("face"))) at = int(l.size());
            l << m_model.find(id)->name;
        }
        combo(tr8("Düzlem adımı"), l, at, [this, pl](int i) {
            const int p = i > 0 ? 100 + pl[size_t(i - 1)] : 0;
            QTimer::singleShot(0, this, [this, p] { setPlane(p); });
        });
    }
    if (m_choosing) return;
    number(tr8("Düzlem kayması"), f.num("offset"), tr8("mm"), [this](double v) {
        MF *f = cur();
        f->p[QStringLiteral("offset")] = v;
        m_model.rebuild();
        m_view->refreshModel();
        commit(tr8("Düzlem kayması"));
    }, tr8("Düzlemi bu kadar öteler (Geçiş için farklı yükseklikteki çizimler)"));

    // ---- Aracın ayarları ----
    ModelView::Options &o = m_view->opt;
    auto live = [this] { m_view->optionsChanged(); };
    switch (m_view->tool()) {
    case ModelView::Rect:
        section(tr8("Dikdörtgen"));
        toggle(tr8("Ortadan çiz"), o.rectCenter, [this, live](bool b) { m_view->opt.rectCenter = b; live(); });
        break;
    case ModelView::Polygon:
        section(tr8("Çokgen"));
        number(tr8("Köşe sayısı"), o.sides, QString(), [this, live](double v) { m_view->opt.sides = std::clamp(int(v), 3, 60); live(); });
        break;
    case ModelView::Text: {
        section(tr8("Yazı"));
        auto *e = new QLineEdit(o.text);
        e->setMinimumHeight(30);
        connect(e, &QLineEdit::textChanged, this, [this, live](const QString &t) { m_view->opt.text = t; live(); });
        m_form->addWidget(e);
        number(tr8("Yükseklik"), o.textH, tr8("mm"), [this, live](double v) { m_view->opt.textH = std::max(0.1, v); live(); });
        number(tr8("Açı"), o.textA, QStringLiteral("°"), [this, live](double v) { m_view->opt.textA = v; live(); });
        break;
    }
    case ModelView::Fillet:
        section(tr8("Köşe R"));
        number(tr8("Yarıçap"), o.fillet, tr8("mm"), [this, live](double v) { m_view->opt.fillet = v; live(); });
        break;
    case ModelView::Chamfer:
        section(tr8("Köşe pah"));
        number(tr8("Pah"), o.chamfer, tr8("mm"), [this, live](double v) { m_view->opt.chamfer = v; live(); });
        break;
    case ModelView::Pattern:
        section(tr8("Çoğalt"));
        segments({tr8("Sıra"), tr8("Daire")}, o.round ? 1 : 0, [this, live](int i) {
            m_view->opt.round = i == 1;
            live();
            QTimer::singleShot(0, this, &ModelWorkspace::buildPanel);
        });
        if (o.round) {
            number(tr8("Adet (aslı dahil)"), o.n, QString(), [this, live](double v) { m_view->opt.n = int(v); live(); });
            number(tr8("Toplam açı"), o.angle, QStringLiteral("°"), [this, live](double v) { m_view->opt.angle = v; live(); });
        } else {
            number(tr8("X adedi"), o.nx, QString(), [this, live](double v) { m_view->opt.nx = std::max(1, int(v)); live(); });
            number(tr8("X aralığı"), o.dx, tr8("mm"), [this, live](double v) { m_view->opt.dx = v; live(); });
            number(tr8("Y adedi"), o.ny, QString(), [this, live](double v) { m_view->opt.ny = std::max(1, int(v)); live(); });
            number(tr8("Y aralığı"), o.dy, tr8("mm"), [this, live](double v) { m_view->opt.dy = v; live(); });
        }
        button(tr8("Uygula"), QStringLiteral("onay"), [this] { m_view->applyPanelTool(); });
        break;
    case ModelView::Move:
        section(tr8("Taşı"));
        number(QStringLiteral("X"), o.mx, tr8("mm"), [this](double v) { m_view->opt.mx = v; });
        number(QStringLiteral("Y"), o.my, tr8("mm"), [this](double v) { m_view->opt.my = v; });
        number(tr8("Döndür"), o.rot, QStringLiteral("°"), [this](double v) { m_view->opt.rot = v; });
        number(tr8("Ölçek"), o.scale, QStringLiteral("%"), [this](double v) { m_view->opt.scale = v; });
        button(tr8("Uygula"), QStringLiteral("onay"), [this] { m_view->applyPanelTool(); });
        break;
    default: break;
    }

    // ---- Ölçüler ----
    const Sketch &s = f.sketch;
    int nd = 0;
    for (const auto &c : s.cons) nd += c.isDimension();
    if (nd) {
        section(tr8("Ölçüler"));
        for (const auto &c : s.cons) {
            if (!c.isDimension()) continue;
            const int id = c.id;
            auto *w = new QWidget;
            auto *h = new QHBoxLayout(w);
            h->setContentsMargins(0, 0, 0, 0);
            auto *n = new QLineEdit(c.name.isEmpty() ? (c.type == SkConstraint::Offset ? tr8("Ofset") : c.type == SkConstraint::Radius ? tr8("Köşe R") : tr8("Ölçü")) : c.name);
            n->setObjectName(QStringLiteral("modelName"));
            n->setToolTip(tr8("Adını değiştirmek için yaz"));
            connect(n, &QLineEdit::editingFinished, this, [this, id, n] {
                Sketch *s = m_view->sketch();
                SkConstraint *c = s ? s->constraint(id) : nullptr;
                if (!c || !n->isModified() || c->name == n->text()) return;
                c->name = n->text();
                n->setModified(false);
                commit(tr8("Ölçü adı"));
            });
            h->addWidget(n, 1);
            auto *e = new NumEdit(c.value, c.type == SkConstraint::Angle ? QStringLiteral("°") : QString(), [this, id](double v) {
                Sketch *s = m_view->sketch();
                QString why;
                if (!s) return;
                if (!s->setDimension(id, v, &why)) return note(why, true);
                m_view->sketchReset();
                // Yazarken panel yeniden kurulmaz (imleç kaybolmasın); öteki kutular tazelenir
                for (auto &d : m_dimEdits)
                    if (d.first != id)
                        if (const SkConstraint *k = s->constraint(d.first)) static_cast<NumEdit *>(d.second)->show(k->value);
                commit(tr8("Ölçü değişti"));
                refreshNote();
            });
            e->setFixedWidth(96);
            h->addWidget(e);
            m_dimEdits[id] = e;
            m_form->addWidget(w);
        }
    }

    // ---- Çizerken ----
    section(tr8("Çizerken"));
    auto save = [](const char *k, bool b) { QSettings().setValue(QStringLiteral("model/") + QLatin1String(k), b); };
    toggle(tr8("Noktaya yapış"), o.snapPoint, [this, save](bool b) { m_view->opt.snapPoint = b; save("snapPoint", b); });
    toggle(tr8("Teğet / dik yakala"), o.snapDir, [this, save](bool b) { m_view->opt.snapDir = b; save("snapDir", b); }, tr8("Yatay, düşey, teğet ve dik yönleri yakalar"));
    toggle(tr8("Izgaraya yapış"), o.snapGrid, [this, save](bool b) { m_view->opt.snapGrid = b; save("snapGrid", b); });
    toggle(tr8("Bağ işaretleri"), o.badges, [this, save](bool b) { m_view->opt.badges = b; save("badges", b); m_view->update(); });
}

// Bütün ölçüler tek listede: çizimlerin ölçüleri ve adımların ana değerleri. Komut açıkken yalnız gösterilir
void ModelWorkspace::refreshDims() {
    const int scroll = m_dimPage->verticalScrollBar()->value();
    auto *w = new QWidget;
    w->setObjectName(QStringLiteral("modelForm"));
    QVBoxLayout *keep = m_form;
    m_form = new QVBoxLayout(w);
    m_form->setContentsMargins(15, 10, 15, 10);
    m_form->setSpacing(6);
    const bool lock = m_edit != 0;
    int n = 0;
    auto field = [&](const QString &label, double v, const QString &unit, std::function<void(double)> set) {
        QLineEdit *e = number(label, v, unit, std::move(set));
        e->setReadOnly(lock);
        ++n;
    };
    struct K { const char *key, *label, *unit; double def; };
    static const std::map<int, std::vector<K>> keys = {
        {MF::Extrude, {{"h", "Yükseklik", "mm", 10}, {"draft", "Eğim açısı", "°", 0}}}, {MF::Revolve, {{"angle", "Açı", "°", 360}}}, {MF::Hole, {{"dia", "Çap", "mm", 10}, {"depth", "Derinlik", "mm", 20}}},
        {MF::Shell, {{"t", "Et kalınlığı", "mm", 3}}}, {MF::Draft, {{"angle", "Açı", "°", 1}}}, {MF::Block, {{"w", "En (X)", "mm", 100}, {"d", "Boy (Y)", "mm", 60}, {"h", "Yükseklik (Z)", "mm", 30}}},
        {MF::Cylinder, {{"dia", "Çap", "mm", 50}, {"h", "Boy", "mm", 40}}},
        {MF::RefPlane, {{"offset", "Uzaklık", "mm", 0}, {"angle", "Açı", "°", 45}}}, {MF::Helix, {{"dia", "Çap", "mm", 20}, {"pitch", "Adım", "mm", 5}, {"turns", "Tur sayısı", "", 5}, {"wire", "Tel çapı", "mm", 0}}},
        {MF::Rib, {{"t", "Kalınlık", "mm", 5}}}, {MF::Wrap, {{"t", "Derinlik", "mm", 1}}}};
    for (const auto &f : m_model.features) {
        const int id = f.id;
        if (f.type == MF::SketchF) {
            bool head = false;
            for (const auto &c : f.sketch.cons) {
                if (!c.isDimension()) continue;
                if (!head) section(f.name);
                head = true;
                field(c.name.isEmpty() ? tr8("Ölçü") : c.name, c.value, c.type == SkConstraint::Angle ? QStringLiteral("°") : tr8("mm"), [this, id, cid = c.id](double v) {
                    MF *f = m_model.find(id);
                    QString why;
                    if (!f || m_edit) return;
                    if (!f->sketch.setDimension(cid, v, &why)) return emit message(why);
                    rebuildSoon();
                    commit(tr8("Ölçü değişti"));
                });
            }
            continue;
        }
        const auto it = keys.find(f.type);
        if (it == keys.end()) continue;
        bool head = false;
        for (const K &k : it->second) {
            if (f.type == MF::Extrude && k.key == QByteArray("h") && f.integer("end") != 0) continue;
            if (f.type == MF::Extrude && k.key == QByteArray("draft") && f.num("draft") == 0) continue;
            if (f.type == MF::Hole && k.key == QByteArray("depth") && f.flag("through")) continue;
            if (f.type == MF::RefPlane && f.integer("kind") != (k.key == QByteArray("angle") ? 1 : 0)) continue;
            if (f.type == MF::Helix && ((k.key == QByteArray("dia") && f.integer("sketch")) || (k.key == QByteArray("wire") && f.num("wire") <= 0))) continue;
            if (!head) section(f.name);
            head = true;
            const bool deep = f.type == MF::Extrude && k.key == QByteArray("h") && f.integer("op") == MF::Cut;
            field(deep ? tr8("Derinlik") : tr8(k.label), f.num(k.key, k.def), tr8(k.unit), [this, id, key = tr8(k.key)](double v) {
                MF *f = m_model.find(id);
                if (!f || m_edit) return;
                f->p[key] = v;
                rebuildSoon();
                commit(tr8("%1 değişti").arg(f->name));
            });
        }
    }
    if (!n) section(tr8("Henüz ölçü yok"));
    else if (lock) section(tr8("Değiştirmek için önce açık komutu bitir"));
    m_form->addStretch(1);
    m_form = keep;
    m_dimPage->setWidget(w);
    m_dimPage->viewport()->setAutoFillBackground(false);
    m_dimPage->verticalScrollBar()->setValue(scroll);
}

void ModelWorkspace::refreshNote() {
    const MF *f = cur();
    if (!f) return;
    if (m_choosing) return note(tr8("Çizeceğin yüzeye ya da düzleme tıkla. Düzlemi yukarıdan da seçebilirsin."));
    if (f->type == MF::SketchF) {
        const Sketch *s = m_view->sketch();
        if (!s) return;
        if (s->empty()) return note(tr8("Üstten bir araç seç ve çiz. Çizerken sayı yazıp Enter'a basınca ölçü kendiliğinden konur."));
        if (m_view->openEnds()) return note(tr8("%1 açık uç var (kırmızı halka). Bölge oluşması için uçlar birleşmeli.").arg(m_view->openEnds()), true);
        const int fr = s->freedom();
        QString t = fr ? tr8("Çizim tam ölçülü değil: %1 ölçü ya da bağ eksik (mavi çizgiler). \"Ölçü\"ye bas, çizgiye tıkla.").arg(fr) : tr8("Çizim tam ölçülü.");
        const double r = m_view->smallestInner();
        if (!fr && r > 0) t += tr8(" En küçük yay R%1: iç köşedeyse en fazla Ø%2 takım girer.").arg(num(r, 2), num(2 * r, 2));
        return note(t);
    }
    const auto e = m_model.errors.find(f->id);
    if (e != m_model.errors.end() && !m_timer->isActive()) {
        // Henüz seçim yapılmadıysa hata değil, ne yapılacağı yazılır
        const bool empty = ((f->type == MF::Fillet || f->type == MF::Chamfer) && f->p[QStringLiteral("items")].toArray().isEmpty()) || ((f->type == MF::Hole || f->type == MF::Standard) && f->p[QStringLiteral("pts")].toArray().isEmpty()) ||
                           ((f->type == MF::Shell || f->type == MF::Draft || f->type == MF::RemoveFaces || f->type == MF::Electrode) && f->refs("faces").empty()) || m_pickTo ||
                           (f->type == MF::Wrap && !f->p.contains(QStringLiteral("face"))) || (f->type == MF::RefPlane && f->integer("kind") == 2 && f->p[QStringLiteral("pts3")].toArray().size() < 3);
        if (!empty) return note(e->second, true);
    }
    if (const auto w = m_model.notes.find(f->id); w != m_model.notes.end()) return note(w->second, true);
    if (const auto w = m_model.infos.find(f->id); w != m_model.infos.end()) return note(w->second);
    switch (f->type) {
    case MF::Extrude:
        if (m_pickTo) return note(tr8("Bitiş yüzeyine tıkla."));
        if (f->integer("end") == 0) return note(tr8("Turuncu oku fareyle çekerek de ölçüyü verebilirsin. Bölge seçmek için çizime tıkla."));
        return note(tr8("Bölge seçmek ya da bırakmak için çizime tıkla."));
    case MF::Hole: return note(f->p[QStringLiteral("pts")].toArray().isEmpty() ? tr8("Parçada delik açılacak yüzeye tıkla. Daire merkezine ve köşelere yapışır.") : tr8("Başka delik için yüzeye yine tıkla. Tam yerini X, Y kutularına yaz."));
    case MF::Fillet: {
        const QJsonArray a = f->p[QStringLiteral("items")].toArray();
        if (a.isEmpty()) return note(tr8("Modelde kenarlara tıkla. Teğet devam eden kenarlar kendiliğinden alınır."));
        double r = 1e300;
        for (const auto &v : a) r = std::min(r, v.toObject()[QStringLiteral("r")].toDouble());
        return note(tr8("En küçük radüs R%1: iç köşedeyse son paso için en fazla Ø%2 küre takım gerekir.").arg(num(r, 2), num(2 * r, 2)));
    }
    case MF::Chamfer: return note(tr8("Modelde kenarlara tıkla. 45° pah açılır."));
    case MF::RefPlane: {
        const int k = f->integer("kind");
        return note(k == 0 ? tr8("Düz bir yüzeye ya da düzleme tıkla, uzaklığı yaz.") : k == 1 ? tr8("Önce düz bir yüzeye, sonra döneceği kenara tıkla.") : tr8("Köşelere ya da daire merkezlerine tıkla: %1 / 3 nokta. Noktalar sonradan parçayla birlikte kaymaz.").arg(f->p[QStringLiteral("pts3")].toArray().size()));
    }
    case MF::Helix: return note(f->num("wire") > 0 ? tr8("Tel çapı adımdan küçük olmalı.") : tr8("Eğriyi Süpür komutunda Yol olarak seç. Kesiti eğrinin başladığı yere çiz."));
    case MF::Rib: return note(tr8("Çizgi duvarlara tam değmese de olur, kendiliğinden uzar. Boş tarafı doldurmuyorsa Ters yön'ü aç."));
    case MF::Wrap: return note(f->p.contains(QStringLiteral("face")) ? tr8("Çizimdeki genişlik silindirin çevresinde aynı kalır.") : tr8("Sarılacak silindir yüzeye tıkla."));
    case MF::Shell: return note(tr8("Açık kalacak yüzeylere tıkla; içi verilen et kalınlığı kalacak kadar boşalır."));
    case MF::Draft: return note(tr8("Eğim verilecek dik duvarlara tıkla."));
    case MF::RemoveFaces: return note(tr8("Kapatılacak deliğin, cebin ya da radüsün içine tıkla; bütün yüzeyleri birlikte seçilir."));
    case MF::Combine: return note(tr8("\"Çıkar\": son eklenen gövde ötekilerden çıkarılır (kalıp gözü açmak için)."));
    case MF::Electrode: return note(tr8("Erozyonla işlenecek cebin içine tıkla; bütün yüzeyleri birlikte seçilir."));
    case MF::Standard: return note(tr8("Elemanın oturacağı yüzeye tıkla. İtici için bloğun alt yüzeyine, kolon ve burç için plakanın arkasına."));
    case MF::Mold: return note(tr8("Parçanın içinde kalan boşluk maça olur, delikler iç yüzeyde kapanır. Frezeye aktarmak için Üst ya da Alt seç."));
    case MF::Transform: return note(tr8("Çekme payı için ölçeğe 100,5 gibi yaz. Ölçek sıfır noktasına göre uygulanır."));
    case MF::Sweep: return note(tr8("Kesit kapalı bir şekil, yol uç uca bağlı çizgiler olmalı; yol kesitin üstünden başlamalı."));
    case MF::Loft: return note(tr8("Farklı yükseklikteki çizimleri aç; sıraları açma sırasıdır."));
    case MF::Revolve: return note(tr8("Eksen bölgenin kenarında ya da dışında olmalı."));
    default: return note(QString());
    }
}

void ModelWorkspace::refreshCard() {
    const RibbonColors &c = currentTheme().ribbon;
    auto dim = [&](const QString &t) { return QStringLiteral("<span style='color:%1'>%2</span>").arg(c.dim.name(), t.toHtmlEscaped()); };
    QString t;
    bool btn = false;
    if (isSketching()) {
        const QPointF q = m_view->cursor();
        t = QStringLiteral("X&nbsp;<b>%1</b> &nbsp;&nbsp; Y&nbsp;<b>%2</b> &nbsp;&nbsp; ").arg(q.x(), 0, 'f', 3).arg(q.y(), 0, 'f', 3) + dim(m_view->prompt());
    } else if (m_choosing) t = dim(tr8("Çizeceğin düzleme ya da yüzeye tıkla"));
    else {
        const auto &sel = m_view->selection;
        const Bounds b = m_model.exactBounds();
        if (m_edit == 0 && !sel.empty()) {
            QStringList l;
            for (size_t i = 0; i < sel.size() && i < 2; ++i) l << (sel[i].face ? faceText(sel[i].ref) : edgeText(sel[i].ref)).toHtmlEscaped();
            t = QStringLiteral("<b>") + l.join(QStringLiteral("</b> – <b>")) + QStringLiteral("</b>");
            if (sel.size() == 1 && sel[0].face) t += dim(tr8("   alan %1 mm²").arg(num(sel[0].ref.size, 1)));
            if (sel.size() == 1 && sel[0].face)
                if (const QString a = draftText(m_model.faceIndex(sel[0].ref)); !a.isEmpty()) t += QStringLiteral(" &nbsp; <b>%1</b>").arg(a);
            if (sel.size() == 2) {
                const double d = m_model.distance(sel[0].ref, sel[0].face, sel[1].ref, sel[1].face);
                if (d >= 0) t += QStringLiteral(" &nbsp; ") + dim(tr8("aralık")) + QStringLiteral(" <b>%1 mm</b>").arg(num(d));
            }
            if (sel.size() > 2) t = tr8("<b>%1 seçim</b>").arg(sel.size());
            if (sel.size() == 1) t += QStringLiteral(" &nbsp; ") + dim(tr8("Ctrl ile ikinciyi seç: aralarını ölç"));
        } else if (b.valid) {
            const QVector3D s = b.size();
            t = QStringLiteral("<b style='font-size:16px'>%1 × %2 × %3 mm</b> &nbsp; ").arg(num(s.x(), 2), num(s.y(), 2), num(s.z(), 2)) + dim(tr8("%1 kg %2").arg(num(m_model.volume() * m_model.density() * 1e-6, 2), m_model.material.isEmpty() ? tr8("çelik") : m_model.material)) +
                (m_model.bodyCount() > 1 ? QStringLiteral(" &nbsp; ") + dim(tr8("%1 gövde").arg(m_model.bodyCount())) : QString());
            btn = true;
        } else t = dim(tr8("Yeni çizimle başla ya da Blok ekle"));
    }
    m_cardText->setText(t);
    m_transfer->setVisible(btn);
    placePanel();
}

// ============================================================================================
// Dosya
// ============================================================================================
void ModelWorkspace::importDialog() {
    const QString p = QFileDialog::getOpenFileName(this, tr8("Çizim ya da parça al"), QSettings().value(QStringLiteral("model/dir")).toString(), tr8("Çizim ve parça (*.dxf *.dwg *.step *.stp);;DXF / DWG (*.dxf *.dwg);;STEP (*.step *.stp)"));
    if (p.isEmpty()) return;
    QSettings().setValue(QStringLiteral("model/dir"), QFileInfo(p).absolutePath());
    importFile(p);
}

bool ModelWorkspace::importFile(const QString &path) {
    const QString suf = QFileInfo(path).suffix().toLower();
    QString err;
    if (suf == QLatin1String("dxf") || suf == QLatin1String("dwg")) {
        QString p = path;
        if (suf == QLatin1String("dwg") && !dwg::toDxf(path, p, &err)) {
            QMessageBox::warning(this, tr8("DWG açılamadı"), err);
            return false;
        }
        Sketch in;
        if (!sketchFromDxf(p, in, &err)) {
            QMessageBox::warning(this, tr8("DXF açılamadı"), err);
            return false;
        }
        if (isSketching() && m_view->sketch()->empty()) {
            *m_view->sketch() = in;
            m_view->sketchReset();
            commit(tr8("DXF alındı"));
            buildPanel();
            m_view->fitModel();
            return true;
        }
        if (m_edit && !accept()) return false;
        m_before = m_model.toJson();
        m_beforePos = m_pos;
        MF f;
        f.name = QFileInfo(path).completeBaseName();
        f.sketch = in;
        const int id = m_model.add(f);
        commit(tr8("DXF alındı"));
        m_isNew = false;
        beginSketchEdit(id);
        return true;
    }
    if (m_edit && !accept()) return false;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        QMessageBox::warning(this, tr8("STEP açılamadı"), path);
        return false;
    }
    MF m;
    m.type = MF::Import;
    m.name = QFileInfo(path).completeBaseName();
    m.p = {{QStringLiteral("file"), QFileInfo(path).fileName()}, {QStringLiteral("step"), QString::fromLatin1(qCompress(f.readAll(), 6).toBase64())}, {QStringLiteral("op"), m_model.hasSolid() ? int(MF::NewBody) : int(MF::Add)}};
    const QJsonObject before = m_model.toJson();
    const int id = m_model.add(m);
    rebuild(true);
    if (m_model.errors.count(id)) {
        QMessageBox::warning(this, tr8("STEP alınamadı"), m_model.errors[id]);
        m_model.fromJson(before);
        rebuild();
        return false;
    }
    commit(tr8("STEP alındı"));
    refreshTree();
    return true;
}

void ModelWorkspace::editCurrentPart() {
    if (!currentPart) return;
    const QByteArray d = currentPart();
    if (d.isEmpty()) return;
    MF m;
    m.type = MF::Import;
    m.name = tr8("Açık parça");
    m.p = {{QStringLiteral("file"), m_fileName}, {QStringLiteral("step"), QString::fromLatin1(qCompress(d, 6).toBase64())}, {QStringLiteral("op"), int(MF::Add)}};
    const QJsonObject before = m_model.toJson();
    const int id = m_model.add(m);
    rebuild(true);
    if (m_model.errors.count(id)) {
        const QString e = m_model.errors[id];
        m_model.fromJson(before);
        rebuild();
        QMessageBox::warning(this, tr8("Parça alınamadı"), e);
        return;
    }
    commit(tr8("Açık parça alındı"));
    refreshTree();
}

void ModelWorkspace::saveStepDialog() {
    if (m_edit && !accept()) return;
    rollToEnd();
    const QString base = m_fileName.isEmpty() ? tr8("model") : QFileInfo(m_fileName).completeBaseName();
    QString p = QFileDialog::getSaveFileName(this, tr8("STEP kaydet"), QSettings().value(QStringLiteral("model/dir")).toString() + QLatin1Char('/') + base + QStringLiteral(".step"), QStringLiteral("STEP (*.step *.stp)"));
    if (p.isEmpty()) return;
    if (QFileInfo(p).suffix().isEmpty()) p += QStringLiteral(".step");
    QString err;
    if (!m_model.saveStep(p, &err)) QMessageBox::warning(this, tr8("STEP kaydedilemedi"), err);
    else emit message(tr8("STEP kaydedildi: %1").arg(QFileInfo(p).fileName()));
}

// ============================================================================================
// Olaylar
// ============================================================================================
bool ModelWorkspace::eventFilter(QObject *o, QEvent *e) {
    if (o == m_view && (e->type() == QEvent::Resize || e->type() == QEvent::Show)) QTimer::singleShot(0, this, [this] {
        placePanel();
        if (m_checkPanel) m_checkPanel->move(m_view->width() - m_checkPanel->width() - 16, 14);
    });
    return QWidget::eventFilter(o, e);
}

void ModelWorkspace::keyPressEvent(QKeyEvent *e) {
    if (e->key() == Qt::Key_S && !(e->modifiers() & (Qt::ControlModifier | Qt::AltModifier))) return showShortcuts(QCursor::pos());
    if (e->key() == Qt::Key_Escape) {
        if (m_edit) return cancel();
        hideContext();
        m_mark = 0;
        m_view->planeSel = -1;
        m_view->setAccentFeature(0);
        m_view->selection.clear();
        refreshTree();
        m_view->refreshColors();
        return refreshCard();
    }
    if ((e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) && m_edit) {
        accept();
        return;
    }
    QWidget::keyPressEvent(e);
}

// ============================================================================================
// Tanıtım parçası ve sınama: hepsi fare / klavye yolundan geçer
// ============================================================================================
// Eğimli duvarlı, içi boş kapak: tavanında yuva ve delikler, içinde vida göbekleri, bir yanında kablo deliği (ters açı)
void ModelWorkspace::buildCover() {
    load({});
    const auto add = [&](MF::Type t, const std::vector<std::pair<const char *, double>> &p) {
        MF f;
        f.type = t;
        for (const auto &k : p) f.p[tr8(k.first)] = k.second;
        return m_model.add(f);
    };
    const auto draftWalls = [&](double angle, const char *what, double half) {
        m_model.rebuild();
        std::vector<ModelRef> r;
        for (const auto &f : m_model.faces())
            if (f.kind == ModelFace::Plane && std::abs(f.normal.z) < 1e-6 && (std::abs(f.center.x) > half) == (qstrcmp(what, "x") == 0)) r.push_back(f.ref);
        const int id = add(MF::Draft, {{"angle", angle}, {"z", 0}});
        m_model.find(id)->setRefs("faces", r);
    };
    const auto round = [&](double r, auto want) {
        m_model.rebuild();
        QJsonArray a;
        for (const auto &e : m_model.edges())
            if (want(e)) a.append(QJsonObject{{QStringLiteral("edge"), e.ref.toJson()}, {QStringLiteral("r"), r}});
        const int id = add(MF::Fillet, {});
        m_model.find(id)->p[QStringLiteral("items")] = a;
    };
    add(MF::Block, {{"w", 120}, {"d", 80}, {"h", 32}, {"ref", 4}});
    draftWalls(2, "x", 1);
    draftWalls(2, "y", 1);
    round(12, [](const ModelEdge &e) { return e.kind == ModelEdge::Line && std::abs(e.dir.z) > 0.9; });
    round(4, [](const ModelEdge &e) { return e.ref.p.z > 31.9; });
    m_model.rebuild();
    std::vector<ModelRef> open;
    for (const auto &f : m_model.faces())
        if (f.normal.z < -0.99) open.push_back(f.ref);
    m_model.find(add(MF::Shell, {{"t", 3}}))->setRefs("faces", open);
    for (double x : {-38.0, 38.0}) {
        add(MF::Cylinder, {{"dia", 12}, {"h", 26}, {"x", x}, {"y", 0}, {"z", 4}, {"axis", 2}, {"op", MF::Add}});
        add(MF::Cylinder, {{"dia", 5}, {"h", 40}, {"x", x}, {"y", 0}, {"z", 0}, {"axis", 2}, {"op", MF::Cut}});
    }
    add(MF::Cylinder, {{"dia", 30}, {"h", 10}, {"x", 0}, {"y", 0}, {"z", 27}, {"axis", 2}, {"op", MF::Cut}});
    add(MF::Cylinder, {{"dia", 9}, {"h", 30}, {"x", 45}, {"y", 18}, {"z", 14}, {"axis", 0}, {"op", MF::Cut}});
    rebuild(true);
    commit(tr8("Kapak"));
}

void ModelWorkspace::buildDemo(int stage) {
    if (stage >= 13 && stage <= 16) {  // 13 kaburga, 14 yüzeye sar, 15 yay, 16 açılı düzlem; pencere açık kalır
        load({});
        const auto put = [&](Command c, std::initializer_list<std::pair<const char *, double>> v) {
            start(c);
            for (const auto &k : v) cur()->p[tr8(k.first)] = k.second;
            rebuild();
            buildPanel();
        };
        const auto sketch = [&](int plane, auto draw) {
            m_view->planeSel = plane;
            newSketch();
            draw(m_model.find(m_edit)->sketch);
            m_view->sketchReset();
            accept();
        };
        if (stage == 15) put(CHelix, {{"dia", 30}, {"pitch", 7}, {"turns", 7}, {"wire", 3.5}});
        else {
            put(CBlock, {{"w", 130}, {"d", 80}, {"h", 14}});
            accept();
            put(CCylinder, {{"dia", 50}, {"h", 56}, {"x", -25}, {"z", 14}});
            accept();
            sketch(1, [](Sketch &k) { k.addLine({6, 56}, {44, 20}); });
            put(CRib, {{"t", 8}});
            if (stage > 13) {
                accept();
                sketch(1, [](Sketch &k) { k.addText(k.addPoint({-42, 38}), QStringLiteral("FURCAM"), 8); });
                put(CWrap, {{"t", 1.2}});
                for (const ModelFace &x : m_model.faces())
                    if (x.kind == ModelFace::Cylinder && std::abs(x.radius - 25) < 1e-6) cur()->p[QStringLiteral("face")] = x.ref.toJson();
                rebuild();
                buildPanel();
            }
            if (stage == 16) {
                accept();
                put(CRefPlane, {{"kind", 1}, {"angle", 40}});
                for (const ModelFace &x : m_model.faces())
                    if (x.kind == ModelFace::Plane && x.normal.z > 0.99 && std::abs(x.center.z - 14) < 1e-6) cur()->p[QStringLiteral("face")] = x.ref.toJson();
                for (const ModelEdge &x : m_model.edges())
                    if (x.kind == ModelEdge::Line && std::abs(x.ref.p.x - 65) < 1e-6 && std::abs(x.ref.p.z - 14) < 1e-6) cur()->p[QStringLiteral("edge")] = x.ref.toJson();
                rebuild();
                buildPanel();
            }
        }
        m_view->setView(Viewer::View::Iso);
        m_view->fitModel();
        return;
    }
    if (stage == 8) {  // sabit plaka: kolonlar, iticiler, cıvatalar
        load({});
        const auto put = [&](Command c, moldparts::Kind k, int size, double z, std::initializer_list<QPointF> at, std::initializer_list<std::pair<const char *, double>> more) {
            start(c);
            MF *f = cur();
            const int id = m_edit;
            f->p = standardDefaults(k, size);
            QJsonArray a;
            for (QPointF q : at) a.append(QJsonArray{q.x(), q.y()});
            f->p[QStringLiteral("pts")] = a;
            f->p[QStringLiteral("plane")] = 0;
            f->p[QStringLiteral("offset")] = z;
            for (const auto &x : more) f->p[tr8(x.first)] = x.second;
            rebuild();
            buildPanel();
            return id;
        };
        start(CBlock);
        for (const auto &k : {std::pair<const char *, double>{"w", 200}, {"d", 150}, {"h", 45}}) cur()->p[tr8(k.first)] = k.second;
        rebuild();
        accept();
        put(CStandard, moldparts::Bolt, 4, 45, {{-45, 60}, {45, 60}, {-45, -60}, {45, -60}}, {{"plate", 25}, {"len", 30}});
        accept();
        put(CStandard, moldparts::Dowel, 4, 45, {{0, 62}, {0, -62}}, {{"len", 30}});
        accept();
        put(CStandard, moldparts::Bush, 1, 45, {{-82, 0}, {82, 0}}, {{"plate", 45}});
        accept();
        put(CStandard, moldparts::Pillar, 2, 45, {{-80, 55}, {80, 55}, {-80, -55}, {80, -55}}, {{"plate", 45}, {"len", 5}});
        cur()->p[QStringLiteral("len")] = 60;
        rebuild();
        buildPanel();
        m_view->setView(Viewer::View::Iso);
        m_view->fitModel();
        return;
    }
    if (stage == 10) {  // içi köşeli derin cep ve kaburga: elektrotla işlenir
        load({});
        start(CBlock);
        for (const auto &k : {std::pair<const char *, double>{"w", 120}, {"d", 80}, {"h", 40}}) cur()->p[tr8(k.first)] = k.second;
        rebuild();
        accept();
        for (const auto &q : {std::array<double, 5>{50, 24, -4, 0, 20}, {4, 50, -4, 0, 14}}) {
            start(CBlock);
            for (const auto &k : {std::pair<const char *, double>{"w", q[0]}, {"d", q[1]}, {"h", 30}, {"x", q[2]}, {"y", q[3]}, {"z", q[4]}, {"op", MF::Cut}}) cur()->p[tr8(k.first)] = k.second;
            rebuild();
            accept();
        }
        start(CElectrode);
        for (size_t i = 0; i < m_model.faces().size(); ++i)
            if (const ModelFace &k = m_model.faces()[i]; k.kind == ModelFace::Plane && k.normal.z > 0.99 && std::abs(k.center.z - 14) < 1e-6) {
                onPicked(int(i), -1, k.center.q(), false);
                break;
            }
        if (const int o = qEnvironmentVariableIntValue("FURCAM_MOLDOUT")) cur()->p[QStringLiteral("out")] = o, cur()->p[QStringLiteral("which")] = 2;
        rebuild();
        buildPanel();
        m_view->setView(Viewer::View::Iso);
        m_view->fitModel();
        return;
    }
    if (stage == 9) {
        load({});
        start(CGear);
        for (const auto &k : {std::pair<const char *, QJsonValue>{"mod", 3}, {"teeth", 24}, {"width", 22}, {"bore", 25}, {"key", true}}) cur()->p[tr8(k.first)] = k.second;
        rebuild();
        buildPanel();
        m_view->setView(Viewer::View::Iso);
        m_view->fitModel();
        return;
    }
    if ((stage >= 4 && stage <= 6) || stage == 7) {
        buildCover();
        if (stage == 6) {  // pencerenin resmi: FURCAM_DRAWSHOT=dosya.png
            techdraw::Dialog d(m_model, tr8("Kapak"), QString(), this);
            d.setSection(1);
            d.show();
            QApplication::processEvents();
            if (const QString f = qEnvironmentVariable("FURCAM_DRAWSHOT"); !f.isEmpty()) {
                d.grab().save(f);
                techdraw::writePdf(d.sheet(), f + QStringLiteral(".pdf"), tr8("Kapak"));
            }
            return;
        }
        if (stage == 4) m_check->setChecked(true);
        else {
            start(CMold);
            setParam("shrink", 0.5);
            setParam("slide", stage == 7);
            if (const int o = qEnvironmentVariableIntValue("FURCAM_MOLDOUT")) {  // ekran görüntüsü: 4 yan maça
                setParam("out", o);
                setParam("flip", true);
            }
            rebuild();
            buildPanel();
        }
        m_view->setView(Viewer::View::Iso);
        m_view->fitModel();
        return;
    }
    load({});
    QApplication::processEvents();  // ekran boyutu kesinleşsin
    newSketch();
    ModelView *v = m_view;
    auto tool = [&](ModelView::Tool t) { m_toolActs[int(t)]->trigger(); };
    auto circle = [&](QPointF c, double d) {
        tool(ModelView::Circle);
        v->simClick(c);
        v->simMove(c + QPointF(d / 2 * 0.6, d / 2 * 0.8 + 3));
        v->simKeys(num(d) + QStringLiteral("\n"));
    };
    // Kol: iki göbek, dış yaylar, teğet yanaklar, orta cep
    circle({-50, 0}, 84);
    circle({70, 0}, 52);
    circle({-50, 0}, 64);
    circle({-50, 0}, 40);
    circle({70, 0}, 38);
    circle({70, 0}, 20);
    Sketch *s = v->sketch();
    auto big = [&](double d) {
        for (const auto &e : s->ents)
            if (e.second.type == SkEntity::Circle && std::abs(e.second.r * 2 - d) < 1e-6) return e.first;
        return -1;
    };
    // Yanaklar: çizip teğet bağla
    for (int sg : {1, -1}) {
        const double th = std::acos((42.0 - 26.0) / 120.0);
        const QPointF a(-50 + 42 * std::cos(th), sg * 42 * std::sin(th)), b(70 + 26 * std::cos(th), sg * 26 * std::sin(th));
        const int p = s->addPoint(a), q = s->addPoint(b), l = s->addLine(p, q);
        auto con = [&](SkConstraint::Type t, std::vector<int> P, std::vector<int> E) {
            SkConstraint c;
            c.type = t;
            c.p = std::move(P);
            c.e = std::move(E);
            s->addConstraint(c);
        };
        con(SkConstraint::PointOn, {p}, {big(84)});
        con(SkConstraint::PointOn, {q}, {big(52)});
        con(SkConstraint::Tangent, {}, {l, big(84)});
        con(SkConstraint::Tangent, {}, {l, big(52)});
    }
    s->solve();
    v->sketchReset();
    tool(ModelView::Trim);
    v->simClick({-8.5, 5});
    v->simClick({44.2, 4});
    v->fitModel();
    // Merkezler arası
    tool(ModelView::Dim);
    v->simClick({-50, 0});
    v->simClick({70, 0});
    v->simClick({10, -60});
    v->simKeys(QStringLiteral("120\n"));
    {   // Panelde anlamlı adlar
        const std::pair<double, const char *> nm[] = {{84, "Büyük dış Ø"}, {52, "Küçük dış Ø"}, {64, "Büyük göbek Ø"}, {40, "Büyük delik Ø"}, {38, "Küçük göbek Ø"}, {20, "Küçük delik Ø"}, {120, "Merkezler arası"}};
        for (auto &c : s->cons)
            for (const auto &k : nm)
                if (c.isDimension() && std::abs(c.value - k.first) < 1e-6) c.name = tr8(k.second);
    }
    v->fitModel();
    // Orta cep: dört çizgi
    tool(ModelView::Line);
    const QPointF pk[] = {{-2, -25.8}, {38, -20.3}, {38, 20.3}, {-2, 25.8}};
    for (QPointF q : pk) v->simClick(q);
    if (stage == 1) {
        v->simMove(pk[0] + QPointF(0.2, 0.3));
        return;
    }
    if (stage == 11 || stage == 12) {   // yarı / tam tanımlı çizim ve ölçü kutusu
        v->simClick(pk[0]);
        v->simKeys(QStringLiteral("\x1b\x1b"));
        m_fileName = QStringLiteral("Kol.fcam");
        auto c1 = [&](SkConstraint::Type t, std::vector<int> P, std::vector<int> E, double val = 0, QPointF lab = {}) {
            SkConstraint c; c.type = t; c.p = std::move(P); c.e = std::move(E); c.value = val; c.label = lab;
            QString why;
            if (!s->tryConstraint(c, &why)) qWarning("%s", qPrintable(why));
        };
        int cb = 0, cs = 0;
        for (const auto &e : s->ents) if (!Sketch::reserved(e.first) && e.second.type != SkEntity::Line) {
            const int q = e.second.p[0];
            (s->at(q).x() < 0 ? cb : cs) = q;
        }
        c1(SkConstraint::PointOn, {cb}, {Sketch::kAxisX});
        c1(SkConstraint::PointOn, {cs}, {Sketch::kAxisX});
        c1(SkConstraint::DistanceX, {cb, Sketch::kOrigin}, {}, 50, {-25, -56});
        tool(ModelView::Select);
        if (stage == 12) {
            std::vector<int> ln, pt;
            for (QPointF q : pk) for (const auto &x : s->pts) if (!Sketch::reserved(x.first) && std::hypot(x.second.q().x() - q.x(), x.second.q().y() - q.y()) < 0.5) { pt.push_back(x.first); break; }
            for (const auto &e : s->ents) if (e.second.type == SkEntity::Line && !Sketch::reserved(e.first) && s->length(e.first) > 30 && std::find(pt.begin(), pt.end(), e.second.p[0]) != pt.end()) ln.push_back(e.first);
            if (pt.size() == 4) {
                c1(SkConstraint::Symmetric, {pt[0], pt[3]}, {Sketch::kAxisX});
                c1(SkConstraint::Symmetric, {pt[1], pt[2]}, {Sketch::kAxisX});
                c1(SkConstraint::DistanceY, {pt[0], pt[3]}, {}, 51.6, {-9, 6});
                c1(SkConstraint::DistanceY, {pt[1], pt[2]}, {}, 40.6, {46, -4});
                c1(SkConstraint::DistanceX, {pt[0], pt[1]}, {}, 40, {18, 34});
                c1(SkConstraint::DistanceX, {pt[0], Sketch::kOrigin}, {}, 2, {-1, -36});
            }
        }
        s->solve();
        v->sketchReset();
        v->fitModel();
        buildPanel();
        refreshCard();
        if (stage == 11) for (const auto &c : s->cons) if (c.isDimension() && std::abs(c.value - 64) < 1e-6) { v->editDimension(c.id); break; }
        return;
    }
    v->simClick(pk[0]);
    v->simKeys(QStringLiteral("\x1b"));
    tool(ModelView::Fillet);
    for (QPointF q : pk) {
        v->simMove(q);
        v->simKeys(QStringLiteral("8\n"));
        v->simClick(q);
    }
    v->simKeys(QStringLiteral("\x1b"));
    accept();
    auto pick = [&](QPointF in) {
        const MF *f = cur();
        const auto rg = m_model.regions(m_model.find(f->integer("sketch"))->sketch);
        int best = -1;
        for (size_t i = 0; i < rg.size(); ++i)
            if (rg[i].contains(in)) best = int(i);
        if (best >= 0) emit m_view->regionClicked(best);
    };
    // Yükselt 1: bütün bölgeler, 20
    start(CExtrude);
    {
        QJsonArray a;
        for (const auto &r : m_model.regions(m_model.find(cur()->integer("sketch"))->sketch)) a.append(r.toJson());
        setParam("regions", a);
        rebuild();
    }
    accept();
    start(CExtrude);  // büyük göbek
    pick({5, 35});    // öndeğer dıştaki bölgeyi bırak
    cur()->p[QStringLiteral("regions")] = QJsonArray();
    pick({-50, 26});
    pick({-50, 5});
    setParam("h", 25);
    setParam("start", 20);
    rebuild();
    buildPanel();
    m_view->setView(Viewer::View::Iso);
    m_view->fitModel();
    if (stage == 2) return;
    accept();
    start(CExtrude);
    cur()->p[QStringLiteral("regions")] = QJsonArray();
    pick({70, 14});
    pick({70, 3});
    setParam("h", 12);
    setParam("start", 20);
    rebuild();
    accept();
    start(CCut);
    cur()->p[QStringLiteral("regions")] = QJsonArray();
    pick({18, 0});
    setParam("start", -20);
    setParam("h", 8);
    rebuild();
    accept();
    start(CCut);
    cur()->p[QStringLiteral("regions")] = QJsonArray();
    pick({-50, 5});
    pick({70, 3});
    setParam("end", 1);
    setParam("both", true);
    rebuild();
    accept();
    start(CFillet);
    const struct { double r, z, x, f; } ed[] = {{32, 20, -50, 5}, {19, 20, 70, 4}, {32, 45, -50, 2}, {19, 32, 70, 2}};
    for (const auto &k : ed) {
        m_lastR = k.f;
        for (size_t i = 0; i < m_model.edges().size(); ++i) {
            const ModelEdge &e = m_model.edges()[i];
            if (e.kind == ModelEdge::Circle && std::abs(e.radius - k.r) < 1e-4 && std::abs(e.center.z - k.z) < 1e-4 && std::abs(e.center.x - k.x) < 1e-4) {
                onPicked(-1, int(i), {}, false);
                rebuild();
                break;
            }
        }
    }
    buildPanel();
    m_view->setView(Viewer::View::Iso);
    m_view->fitModel();
}

bool ModelWorkspace::selfTest(QString *why) {
    auto bad = [&](const QString &t) {
        if (why) *why = t;
        return false;
    };
    if (!SolidModel::available()) return true;
    const QJsonObject keep = m_model.toJson();
    // Kapak: çıkma kontrolü, kalıp ve teknik resim
    buildDemo(4);
    if (!m_model.errors.empty()) return bad(tr8("kapak: ") + m_model.errors.begin()->second);
    if (m_checkPanel->isHidden() || m_checkFaces.size() != m_model.faces().size()) return bad(tr8("çıkma kontrolü çalışmadı"));
    m_check->setChecked(false);
    if (!m_checkPanel->isHidden()) return bad(tr8("çıkma kontrolü kapanmadı"));
    buildDemo(5);
    if (!accept() || m_model.bodyCount() != 2 || !m_model.errors.empty()) return bad(tr8("kalıp ayrılamadı"));
    undo();
    if (m_model.bodyCount() != 1) return bad(tr8("kalıp geri alınmadı"));
    buildDemo(7);
    if (!accept() || m_model.bodyCount() != 3 || !m_model.errors.empty() || !m_model.notes.empty()) return bad(tr8("yan maça: %1 gövde, %2").arg(m_model.bodyCount()).arg(m_model.notes.empty() ? QString() : m_model.notes.begin()->second));
    undo();
    start(CStandard);  // alt yüzeye tıklayarak itici
    cur()->p = standardDefaults(moldparts::Dowel, 0);
    cur()->p[QStringLiteral("pts")] = QJsonArray();
    for (size_t i = 0; i < m_model.faces().size(); ++i)
        if (const ModelFace &k = m_model.faces()[i]; k.kind == ModelFace::Plane && k.normal.z > 0.99 && k.area > 500) {
            onPicked(int(i), -1, k.center.q() + QVector3D(25, 22, 0), false);
            break;
        }
    cur()->p[QStringLiteral("len")] = 5;
    rebuild();
    if (!accept() || m_model.bodyCount() != 2) return bad(tr8("kalıp elemanı eklenmedi: %1 gövde %2").arg(m_model.bodyCount()).arg(m_model.errors.empty() ? QString() : m_model.errors.begin()->second));
    undo();
    buildDemo(8);
    if (!accept() || !m_model.errors.empty() || m_model.bodyCount() != 13) return bad(tr8("kalıp elemanları: %1 gövde").arg(m_model.bodyCount()));
    buildDemo(9);
    if (!accept() || !m_model.errors.empty() || m_model.bodyCount() != 1) return bad(tr8("dişli kurulamadı"));
    buildDemo(10);
    if (!accept() || !m_model.errors.empty() || !m_model.notes.empty() || m_model.bodyCount() != 2) return bad(tr8("elektrot: %1 gövde %2").arg(m_model.bodyCount()).arg(m_model.notes.empty() ? QString() : m_model.notes.begin()->second));
    buildCover();
    {
        techdraw::Dialog d(m_model, tr8("Kapak"), QString(), this);
        d.setSection(1);
        if (d.sheet().items.size() < 60 || !d.sheet().notes.isEmpty()) return bad(tr8("teknik resim: %1 çizgi, %2").arg(d.sheet().items.size()).arg(d.sheet().notes.join(QLatin1Char(' '))));
    }
    // Açık pencerede Ctrl+Z önce son değeri, değer kalmayınca pencereyi geri alır
    buildDemo(2);
    if (m_edit && !isSketching()) {
        const char *key = "h";
        const QJsonObject p0 = cur()->p;
        for (int i = 1; i <= 2; ++i) {
            m_panelAt = 0;
            setParam(key, 21.0 + i);
            rebuild();
        }
        undo();
        if (!m_edit || cur()->p.value(QLatin1String(key)).toDouble() != 22) return bad(tr8("pencerede geri al"));
        redo();
        if (!m_edit || cur()->p.value(QLatin1String(key)).toDouble() != 23) return bad(tr8("pencerede yinele"));
        undo();
        undo();
        if (!m_edit || cur()->p != p0) return bad(tr8("pencerede ilk değer"));
        for (int i = 0; i < 3 && m_edit; ++i) undo();
        if (m_edit) return bad(tr8("pencere kapanmadı"));
    } else return bad(tr8("yükseltme penceresi açılmadı"));
    buildDemo(3);
    if (!m_model.errors.empty()) return bad(tr8("kol: ") + m_model.errors.begin()->second);
    if (!accept()) return bad(tr8("radüs kabul edilmedi"));
    const double v = m_model.volume();
    const Bounds b = m_model.exactBounds();
    if (std::abs(b.size().x() - 188) > 0.01 || std::abs(b.size().y() - 84) > 0.05 || std::abs(b.size().z() - 45) > 0.01) return bad(tr8("kol ölçüsü %1 x %2 x %3").arg(b.size().x()).arg(b.size().y()).arg(b.size().z()));
    if (v < 150000 || v > 320000) return bad(tr8("kol hacmi %1").arg(v));
    // Merkez mesafesi 120 -> 150: bütün parça uymalı
    int sk = 0;
    for (const auto &f : m_model.features)
        if (f.type == MF::SketchF) sk = f.id;
    int dim = 0;
    for (const auto &c : m_model.find(sk)->sketch.cons)
        if (c.type >= SkConstraint::Distance && c.type <= SkConstraint::DistanceY && std::abs(c.value - 120) < 1e-6) dim = c.id;
    if (!dim) return bad(tr8("120 ölçüsü yok"));
    edit(sk, false);
    if (!m_view->sketch()->setDimension(dim, 150)) return bad(tr8("ölçü değişmedi"));
    m_view->sketchReset();
    commit(QStringLiteral("t"));
    accept();
    if (!m_model.errors.empty()) return bad(tr8("150'ye uzayınca: ") + m_model.errors.begin()->second);
    if (std::abs(m_model.exactBounds().size().x() - 218) > 0.05) return bad(tr8("uzayan kol %1").arg(m_model.mesh().bounds().size().x()));
    undo();
    if (std::abs(m_model.exactBounds().size().x() - 188) > 0.05) return bad(tr8("geri al"));
    redo();
    if (std::abs(m_model.exactBounds().size().x() - 218) > 0.05) return bad(tr8("yinele"));
    // Kaburga, yüzeye sar, yay, düzlem: kurulur, geri alınır, yinelenir; düzleme çizim açılır
    for (int k = 13; k <= 16; ++k) {
        const QJsonObject was = m_model.toJson();
        buildDemo(k);
        const auto err = [&] { return m_model.errors.empty() ? QString() : m_model.errors.begin()->second; };
        if (!accept() || !m_model.errors.empty() || m_model.bodyCount() != 1) return bad(tr8("yeni komut %1: %2 gövde %3").arg(k).arg(m_model.bodyCount()).arg(err()));
        const double v = m_model.volume();
        const size_t n = m_model.features.size();
        undo();
        if (m_model.features.size() != n - 1 || (k < 16 && std::abs(m_model.volume() - v) < 1)) return bad(tr8("yeni komut %1: geri al").arg(k));
        redo();
        if (m_model.features.size() != n || std::abs(m_model.volume() - v) > 1e-3) return bad(tr8("yeni komut %1: yinele").arg(k));
        if (k == 16) {
            const int pl = m_model.features.back().id;
            m_mark = pl;
            newSketch();
            if (!isSketching() || cur()->integer("pf") != pl || std::abs(std::abs(m_view->frame().n.z) - std::cos(40 * M_PI / 180)) > 1e-6) return bad(tr8("düzleme çizim"));
            cancel();
        }
        load(was);
    }
    // Geri alma çubuğu, malzeme ve ölçü listesi: hepsi geri alınıp yinelenir
    {
        const int all = int(m_model.features.size());
        const double full = m_model.volume();
        rollTo(2);
        if (m_model.roll != 2 || std::abs(m_model.volume() - full) < 1) return bad(tr8("geri sarma"));
        SolidModel back;
        if (!back.fromJson(m_model.toJson()) || back.roll != 2) return bad(tr8("geri sarma kaydı"));
        undo();
        if (m_model.roll >= 0 || std::abs(m_model.volume() - full) > 1) return bad(tr8("geri sarmayı geri al"));
        redo();
        if (m_model.roll != 2) return bad(tr8("geri sarmayı yinele"));
        start(CBlock);
        if (!accept() || m_model.features[2].type != MF::Block || m_model.roll != 3) return bad(tr8("çubuğun üstüne ekleme"));
        undo();
        rollToEnd();
        if (m_model.roll >= 0 || int(m_model.features.size()) != all || std::abs(m_model.volume() - full) > 1) return bad(tr8("sona alma"));
        setTab(2);
        if (m_dimPage->findChildren<QLineEdit *>().size() < 10) return bad(tr8("ölçü listesi"));
        setTab(0);
    }
    // Pencereler: hepsi açılıp Vazgeç ile iz bırakmadan kapanır
    {   // Kaburga ve Yüzeye sar boşta duran çizim ister
        m_view->planeSel = 1;
        newSketch();
        m_model.find(m_edit)->sketch.addLine({0, 60}, {20, 40});
        m_view->sketchReset();
        accept();
        m_view->planeSel = 1;
        newSketch();
        m_model.find(m_edit)->sketch.addCircle(m_model.find(m_edit)->sketch.addPoint({0, 10}), 4);
        m_view->sketchReset();
        accept();
        load(m_model.toJson());
    }
    const QJsonObject doc = m_model.toJson();
    for (int c = 0; c < CSketch; ++c) {
        start(Command(c));
        if (!m_edit) return bad(tr8("%1 penceresi açılmadı").arg(m_cmdActs[c]->text()));
        if (m_panel->isHidden()) return bad(tr8("%1 paneli yok").arg(m_cmdActs[c]->text()));
        cancel();
        QJsonObject a = m_model.toJson(), d = doc;
        a.remove(QStringLiteral("next"));
        d.remove(QStringLiteral("next"));
        if (a != d) return bad(tr8("%1: vazgeç iz bıraktı").arg(m_cmdActs[c]->text()));
    }
    load(keep);
    return true;
}

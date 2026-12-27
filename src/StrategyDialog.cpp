#include "StrategyDialog.h"
#include "DialogUndo.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSplitter>
#include <QTabWidget>
#include <QTableWidget>
#include <QTreeWidget>
#include <QVBoxLayout>

using namespace strat;

namespace {

const std::vector<Feature::Type> kMillTypes = {Feature::Pocket, Feature::OpenPocket, Feature::OuterContour, Feature::Island, Feature::Cavity};
const std::vector<OpType> kMillOps = {OpType::Pocket2D,      OpType::Contour2D,      OpType::ZLevelRough, OpType::AdaptiveRough, OpType::RestRough,
                                      OpType::ZConstFinish,  OpType::ParallelFinish, OpType::FloorFinish, OpType::Scallop};

QTableWidget *makeTable(const QStringList &headers) {
    auto *t = new QTableWidget(0, headers.size());
    t->setHorizontalHeaderLabels(headers);
    t->verticalHeader()->setVisible(false);
    t->setSelectionBehavior(QAbstractItemView::SelectRows);
    t->setSelectionMode(QAbstractItemView::SingleSelection);
    t->horizontalHeader()->setStretchLastSection(false);
    return t;
}

void setCheck(QTableWidget *t, int r, int c, bool on) {
    auto *it = new QTableWidgetItem;
    it->setFlags(Qt::ItemIsUserCheckable | Qt::ItemIsEnabled | Qt::ItemIsSelectable);
    it->setCheckState(on ? Qt::Checked : Qt::Unchecked);
    t->setItem(r, c, it);
}
bool getCheck(QTableWidget *t, int r, int c) { return t->item(r, c) && t->item(r, c)->checkState() == Qt::Checked; }

void setText(QTableWidget *t, int r, int c, const QString &s) { t->setItem(r, c, new QTableWidgetItem(s)); }
QString getText(QTableWidget *t, int r, int c) { return t->item(r, c) ? t->item(r, c)->text() : QString(); }

QComboBox *setCombo(QTableWidget *t, int r, int c, const QStringList &items, int cur) {
    auto *cb = new QComboBox;
    cb->addItems(items);
    cb->setCurrentIndex(std::max(0, cur));
    t->setCellWidget(r, c, cb);
    return cb;
}
int getCombo(QTableWidget *t, int r, int c) {
    auto *cb = qobject_cast<QComboBox *>(t->cellWidget(r, c));
    return cb ? cb->currentIndex() : 0;
}

void setSpin(QTableWidget *t, int r, int c, double v, double lo, double hi, int dec, const QString &suffix = {}) {
    auto *sb = new QDoubleSpinBox;
    sb->setRange(lo, hi);
    sb->setDecimals(dec);
    sb->setSingleStep(dec >= 2 ? 0.05 : 0.5);
    sb->setValue(v);
    sb->setSuffix(suffix);
    sb->setFrame(false);
    t->setCellWidget(r, c, sb);
}
double getSpin(QTableWidget *t, int r, int c) {
    auto *sb = qobject_cast<QDoubleSpinBox *>(t->cellWidget(r, c));
    return sb ? sb->value() : 0.0;
}

QStringList holeKindNames() {
    QStringList l;
    for (int k = 0; k <= int(HoleKind::Helical); ++k) l << holeKindName(HoleKind(k));
    return l;
}
QStringList diaModeNames() {
    QStringList l;
    for (int k = 0; k <= int(DiaMode::TapDrill); ++k) l << diaModeName(DiaMode(k));
    return l;
}
QStringList millKindNames() {
    QStringList l;
    for (int k = 0; k <= int(MillKind::Floor); ++k) l << millKindName(MillKind(k));
    return l;
}
QStringList millTypeNames() {
    QStringList l;
    for (Feature::Type t : kMillTypes) l << featureTypeName(t);
    return l;
}
QStringList millOpNames() {
    QStringList l;
    const QStringList all = opTypeNames();
    for (OpType o : kMillOps) l << all.value(int(o));
    return l;
}

QPushButton *smallButton(const QString &text, QWidget *parent) {
    auto *b = new QPushButton(text, parent);
    b->setAutoDefault(false);
    return b;
}

} // namespace

StrategyDialog::StrategyDialog(const RuleSet &rules, Planner planner, QWidget *parent)
    : QDialog(parent), m_rules(rules), m_planner(std::move(planner)) {
    setWindowTitle(QStringLiteral("Strateji Yöneticisi"));
    resize(980, 640);
    auto *lay = new QVBoxLayout(this);
    auto *intro = new QLabel(QStringLiteral(
        "Bulunan unsurlar bu kurallarla otomatik programlanır. Delikte ilk uyan kural kullanılır; takımlar takım deposundan seçilir. "
        "Takım katsayısı: takım çapı = unsurun en dar genişliği × katsayı (uyan en büyük takım)."));
    intro->setWordWrap(true);
    lay->addWidget(intro);
    m_tabs = new QTabWidget(this);
    lay->addWidget(m_tabs, 1);

    // ---- Delik kuralları ----
    {
        auto *w = new QWidget;
        auto *v = new QVBoxLayout(w);
        auto *sp = new QSplitter(Qt::Vertical, w);
        auto *top = new QWidget;
        auto *tv = new QVBoxLayout(top);
        tv->setContentsMargins(0, 0, 0, 0);
        tv->addWidget(new QLabel(QStringLiteral("<b>Kurallar</b> (yukarıdan aşağı denenir)")));
        m_holeRules = makeTable({QStringLiteral("Açık"), QStringLiteral("Kural"), QStringLiteral("En küçük Ø"), QStringLiteral("En büyük Ø"),
                                 QStringLiteral("Delik tipi")});
        m_holeRules->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
        for (int c : {2, 3}) m_holeRules->setColumnWidth(c, 118);
        m_holeRules->setColumnWidth(4, 110);
        tv->addWidget(m_holeRules);
        auto *hb = new QHBoxLayout;
        auto *add = smallButton(QStringLiteral("+ Kural"), this), *del = smallButton(QStringLiteral("- Kural"), this);
        auto *up = smallButton(QStringLiteral("Yukarı"), this), *down = smallButton(QStringLiteral("Aşağı"), this);
        for (auto *b : {add, del, up, down}) hb->addWidget(b);
        hb->addStretch();
        tv->addLayout(hb);
        sp->addWidget(top);
        auto *bot = new QWidget;
        auto *bv = new QVBoxLayout(bot);
        bv->setContentsMargins(0, 0, 0, 0);
        bv->addWidget(new QLabel(QStringLiteral("<b>Seçili kuralın adımları</b> (sırayla)")));
        m_holeSteps = makeTable({QStringLiteral("Açık"), QStringLiteral("Adım"), QStringLiteral("Takım çapı"), QStringLiteral("Değer")});
        m_holeSteps->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
        bv->addWidget(m_holeSteps);
        auto *sb = new QHBoxLayout;
        auto *sadd = smallButton(QStringLiteral("+ Adım"), this), *sdel = smallButton(QStringLiteral("- Adım"), this);
        sb->addWidget(sadd);
        sb->addWidget(sdel);
        auto *hint = new QLabel(QStringLiteral("Değer: Punta = derinlik (0 otomatik), Delik çapı + değer = eklenecek (ör. -0,2), Sabit = çap, Pah = genişlik."));
        hint->setStyleSheet(QStringLiteral("color: gray"));
        sb->addWidget(hint, 1);
        bv->addLayout(sb);
        sp->addWidget(bot);
        v->addWidget(sp);
        m_tabs->addTab(w, QStringLiteral("Delik kuralları"));

        connect(m_holeRules, &QTableWidget::currentCellChanged, this, [this](int r) {
            readHoleSteps();
            m_holeCur = r;
            fillHoleSteps();
        });
        connect(add, &QPushButton::clicked, this, [this] {
            readAll();
            HoleRule h;
            h.name = QStringLiteral("Yeni kural");
            h.steps = {HoleStep{HoleKind::Spot}, HoleStep{HoleKind::Drill}};
            m_rules.holes.insert(m_rules.holes.begin(), h);
            m_holeCur = 0;
            fillHoleRules();
        });
        connect(del, &QPushButton::clicked, this, [this] {
            readAll();
            if (m_holeCur < 0 || m_holeCur >= int(m_rules.holes.size())) return;
            m_rules.holes.erase(m_rules.holes.begin() + m_holeCur);
            m_holeCur = std::min(m_holeCur, int(m_rules.holes.size()) - 1);
            fillHoleRules();
        });
        auto move = [this](int d) {
            readAll();
            const int a = m_holeCur, b = m_holeCur + d;
            if (a < 0 || b < 0 || b >= int(m_rules.holes.size())) return;
            std::swap(m_rules.holes[size_t(a)], m_rules.holes[size_t(b)]);
            m_holeCur = b;
            fillHoleRules();
        };
        connect(up, &QPushButton::clicked, this, [move] { move(-1); });
        connect(down, &QPushButton::clicked, this, [move] { move(1); });
        connect(sadd, &QPushButton::clicked, this, [this] {
            readAll();
            if (m_holeCur < 0 || m_holeCur >= int(m_rules.holes.size())) return;
            m_rules.holes[size_t(m_holeCur)].steps.push_back(HoleStep{HoleKind::Chamfer});
            fillHoleSteps();
        });
        connect(sdel, &QPushButton::clicked, this, [this] {
            readAll();
            if (m_holeCur < 0 || m_holeCur >= int(m_rules.holes.size())) return;
            auto &st = m_rules.holes[size_t(m_holeCur)].steps;
            const int r = m_holeSteps->currentRow();
            if (r >= 0 && r < int(st.size())) st.erase(st.begin() + r);
            fillHoleSteps();
        });
    }

    // ---- Freze kuralları ----
    {
        auto *w = new QWidget;
        auto *v = new QVBoxLayout(w);
        auto *sp = new QSplitter(Qt::Vertical, w);
        auto *top = new QWidget;
        auto *tv = new QVBoxLayout(top);
        tv->setContentsMargins(0, 0, 0, 0);
        tv->addWidget(new QLabel(QStringLiteral("<b>Kurallar</b> (unsur tipine göre)")));
        m_millRules = makeTable({QStringLiteral("Açık"), QStringLiteral("Kural"), QStringLiteral("Unsur tipi")});
        m_millRules->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
        tv->addWidget(m_millRules);
        auto *hb = new QHBoxLayout;
        auto *add = smallButton(QStringLiteral("+ Kural"), this), *del = smallButton(QStringLiteral("- Kural"), this);
        hb->addWidget(add);
        hb->addWidget(del);
        hb->addStretch();
        tv->addLayout(hb);
        sp->addWidget(top);
        auto *bot = new QWidget;
        auto *bv = new QVBoxLayout(bot);
        bv->setContentsMargins(0, 0, 0, 0);
        bv->addWidget(new QLabel(QStringLiteral("<b>Seçili kuralın adımları</b>")));
        m_millSteps = makeTable({QStringLiteral("Açık"), QStringLiteral("Adım"), QStringLiteral("İşlem"), QStringLiteral("Takım katsayısı"),
                                 QStringLiteral("XY pay"), QStringLiteral("Z pay"), QStringLiteral("Yan paso"), QStringLiteral("Paso")});
        m_millSteps->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
        bv->addWidget(m_millSteps);
        auto *sb = new QHBoxLayout;
        auto *sadd = smallButton(QStringLiteral("+ Adım"), this), *sdel = smallButton(QStringLiteral("- Adım"), this);
        sb->addWidget(sadd);
        sb->addWidget(sdel);
        auto *hint = new QLabel(QStringLiteral("Paso 0: takım çapının yarısı. Dış konturda katsayı 0,6 = Ø20 takım."));
        hint->setStyleSheet(QStringLiteral("color: gray"));
        sb->addWidget(hint, 1);
        bv->addLayout(sb);
        sp->addWidget(bot);
        v->addWidget(sp);
        m_tabs->addTab(w, QStringLiteral("Freze kuralları"));

        connect(m_millRules, &QTableWidget::currentCellChanged, this, [this](int r) {
            readMillSteps();
            m_millCur = r;
            fillMillSteps();
        });
        connect(add, &QPushButton::clicked, this, [this] {
            readAll();
            MillRule m;
            m.name = QStringLiteral("Yeni kural");
            m.steps = {MillStep{}};
            m_rules.mills.insert(m_rules.mills.begin(), m);
            m_millCur = 0;
            fillMillRules();
        });
        connect(del, &QPushButton::clicked, this, [this] {
            readAll();
            if (m_millCur < 0 || m_millCur >= int(m_rules.mills.size())) return;
            m_rules.mills.erase(m_rules.mills.begin() + m_millCur);
            m_millCur = std::min(m_millCur, int(m_rules.mills.size()) - 1);
            fillMillRules();
        });
        connect(sadd, &QPushButton::clicked, this, [this] {
            readAll();
            if (m_millCur < 0 || m_millCur >= int(m_rules.mills.size())) return;
            MillStep s;
            s.kind = MillKind::Finish;
            s.toolFactor = 0.4;
            s.xyAllow = s.zAllow = 0;
            s.stepDown = 0;
            m_rules.mills[size_t(m_millCur)].steps.push_back(s);
            fillMillSteps();
        });
        connect(sdel, &QPushButton::clicked, this, [this] {
            readAll();
            if (m_millCur < 0 || m_millCur >= int(m_rules.mills.size())) return;
            auto &st = m_rules.mills[size_t(m_millCur)].steps;
            const int r = m_millSteps->currentRow();
            if (r >= 0 && r < int(st.size())) st.erase(st.begin() + r);
            fillMillSteps();
        });
    }

    // ---- Seçenekler ----
    {
        auto *w = new QWidget;
        auto *v = new QVBoxLayout(w);
        auto spin = [](double lo, double hi, int dec, const QString &suf) {
            auto *s = new QDoubleSpinBox;
            s->setRange(lo, hi);
            s->setDecimals(dec);
            s->setSuffix(suf);
            return s;
        };
        auto *gh = new QGroupBox(QStringLiteral("Delik"));
        auto *fh = new QFormLayout(gh);
        m_spotAlways = new QCheckBox(QStringLiteral("Her deliğe punta"));
        fh->addRow(m_spotAlways);
        fh->addRow(QStringLiteral("Punta yapılmayacak çap (altı)"), m_spotMin = spin(0, 50, 2, QStringLiteral(" mm")));
        fh->addRow(QStringLiteral("Gagalı delme (derinlik / çap >)"), m_peckLD = spin(0.5, 50, 1, {}));
        fh->addRow(QStringLiteral("Matkap çapı toleransı"), m_drillTol = spin(0, 1, 3, QStringLiteral(" mm")));
        m_helical = new QCheckBox(QStringLiteral("Uygun matkap yoksa parmak freze ile helisel"));
        fh->addRow(m_helical);
        m_chamferHoles = new QCheckBox(QStringLiteral("Delik ağızlarına pah"));
        fh->addRow(m_chamferHoles);
        fh->addRow(QStringLiteral("Delik pahı"), m_holeChamfer = spin(0, 10, 2, QStringLiteral(" mm")));
        v->addWidget(gh);
        auto *gm = new QGroupBox(QStringLiteral("Freze"));
        auto *fm = new QFormLayout(gm);
        m_faceTop = new QCheckBox(QStringLiteral("Kütük üstü yüksekse önce yüzey frezele"));
        fm->addRow(m_faceTop);
        m_chamferEdges = new QCheckBox(QStringLiteral("Cep ve dış kontur kenarlarına pah"));
        fm->addRow(m_chamferEdges);
        fm->addRow(QStringLiteral("Kenar pahı"), m_edgeChamfer = spin(0, 10, 2, QStringLiteral(" mm")));
        v->addWidget(gm);
        auto *go = new QGroupBox(QStringLiteral("Sıra"));
        auto *fo = new QFormLayout(go);
        m_orderByTool = new QCheckBox(QStringLiteral("Aynı aşamada takım numarasına göre sırala (takım değişimi azalır)"));
        fo->addRow(m_orderByTool);
        auto *ord = new QLabel(QStringLiteral("Aşamalar: yüzey → kaba → bitirme → punta → delik → rayba/bara → kılavuz → pah"));
        ord->setStyleSheet(QStringLiteral("color: gray"));
        fo->addRow(ord);
        v->addWidget(go);
        v->addStretch();
        m_tabs->addTab(w, QStringLiteral("Seçenekler"));
    }

    // ---- Önizleme ----
    {
        auto *w = new QWidget;
        auto *v = new QVBoxLayout(w);
        m_planInfo = new QLabel;
        m_planInfo->setWordWrap(true);
        v->addWidget(m_planInfo);
        m_plan = new QTreeWidget;
        m_plan->setHeaderLabels({QStringLiteral("Sıra"), QStringLiteral("İşlem"), QStringLiteral("Takım"), QStringLiteral("Unsur")});
        m_plan->setRootIsDecorated(false);
        m_plan->header()->setSectionResizeMode(1, QHeaderView::Stretch);
        v->addWidget(m_plan, 1);
        auto *pb = smallButton(QStringLiteral("Önizlemeyi Yenile"), this);
        connect(pb, &QPushButton::clicked, this, &StrategyDialog::preview);
        v->addWidget(pb, 0, Qt::AlignLeft);
        m_tabs->addTab(w, QStringLiteral("Önizleme"));
        connect(m_tabs, &QTabWidget::currentChanged, this, [this](int i) {
            if (i == 3) preview();
        });
    }

    // ---- Alt düğmeler ----
    auto *bb = new QHBoxLayout;
    auto *defs = smallButton(QStringLiteral("Varsayılanlar"), this);
    auto *load = smallButton(QStringLiteral("Yükle…"), this);
    auto *save = smallButton(QStringLiteral("Dışa Aktar…"), this);
    bb->addWidget(defs);
    bb->addWidget(load);
    bb->addWidget(save);
    bb->addStretch();
    auto *box = new QDialogButtonBox;
    QPushButton *run = box->addButton(QStringLiteral("Programla"), QDialogButtonBox::AcceptRole);
    run->setToolTip(QStringLiteral("Kuralları kaydet ve unsurları programla"));
    QPushButton *keep = box->addButton(QStringLiteral("Kaydet ve Kapat"), QDialogButtonBox::ApplyRole);
    box->addButton(QStringLiteral("Vazgeç"), QDialogButtonBox::RejectRole);
    bb->addWidget(box);
    lay->addLayout(bb);
    connect(box, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(keep, &QPushButton::clicked, this, [this] { done(2); });
    connect(defs, &QPushButton::clicked, this, [this] {
        m_rules = RuleSet::defaults();
        m_holeCur = m_millCur = 0;
        fillHoleRules();
        fillMillRules();
        fillOptions();
    });
    connect(load, &QPushButton::clicked, this, &StrategyDialog::loadFile);
    connect(save, &QPushButton::clicked, this, &StrategyDialog::saveFile);

    m_holeCur = m_rules.holes.empty() ? -1 : 0;
    m_millCur = m_rules.mills.empty() ? -1 : 0;
    fillHoleRules();
    fillMillRules();
    fillOptions();
    for (QTableWidget *t : {m_holeRules, m_holeSteps, m_millRules, m_millSteps}) t->setProperty("fcKept", true);
    dialogundo::keep(this, &m_rules, [this] { return m_rules.toJson(); }, [this] {
        m_holeCur = std::min(std::max(m_holeCur, 0), int(m_rules.holes.size()) - 1);
        m_millCur = std::min(std::max(m_millCur, 0), int(m_rules.mills.size()) - 1);
        fillHoleRules();
        fillMillRules();
        fillOptions();
    }, [this] { readAll(); });
}

void StrategyDialog::showTab(int i) { m_tabs->setCurrentIndex(i); }

void StrategyDialog::fillHoleRules() {
    const int cur = m_holeCur;
    QSignalBlocker b(m_holeRules);
    m_holeRules->setRowCount(int(m_rules.holes.size()));
    for (int r = 0; r < int(m_rules.holes.size()); ++r) {
        const HoleRule &h = m_rules.holes[size_t(r)];
        setCheck(m_holeRules, r, 0, h.enabled);
        setText(m_holeRules, r, 1, h.name);
        setSpin(m_holeRules, r, 2, h.dMin, 0, 500, 2, QStringLiteral(" mm"));
        setSpin(m_holeRules, r, 3, h.dMax, 0, 500, 2, QStringLiteral(" mm"));
        setCombo(m_holeRules, r, 4, {QStringLiteral("Hepsi"), QStringLiteral("Boydan boya"), QStringLiteral("Kör")}, h.depthMode);
    }
    m_holeRules->resizeColumnToContents(0);
    m_holeCur = cur;
    if (cur >= 0) m_holeRules->setCurrentCell(cur, 1);
    fillHoleSteps();
}

void StrategyDialog::fillHoleSteps() {
    QSignalBlocker b(m_holeSteps);
    m_holeSteps->setRowCount(0);
    if (m_holeCur < 0 || m_holeCur >= int(m_rules.holes.size())) return;
    const auto &st = m_rules.holes[size_t(m_holeCur)].steps;
    m_holeSteps->setRowCount(int(st.size()));
    for (int r = 0; r < int(st.size()); ++r) {
        setCheck(m_holeSteps, r, 0, st[size_t(r)].enabled);
        setCombo(m_holeSteps, r, 1, holeKindNames(), int(st[size_t(r)].kind));
        setCombo(m_holeSteps, r, 2, diaModeNames(), int(st[size_t(r)].diaMode));
        setSpin(m_holeSteps, r, 3, st[size_t(r)].value, -50, 500, 2);
    }
    m_holeSteps->resizeColumnToContents(0);
    m_holeSteps->setColumnWidth(1, 150);
    m_holeSteps->setColumnWidth(3, 110);
}

void StrategyDialog::readHoleSteps() {
    if (m_holeCur < 0 || m_holeCur >= int(m_rules.holes.size())) return;
    auto &st = m_rules.holes[size_t(m_holeCur)].steps;
    if (m_holeSteps->rowCount() != int(st.size())) return;
    for (int r = 0; r < int(st.size()); ++r) {
        st[size_t(r)].enabled = getCheck(m_holeSteps, r, 0);
        st[size_t(r)].kind = HoleKind(getCombo(m_holeSteps, r, 1));
        st[size_t(r)].diaMode = DiaMode(getCombo(m_holeSteps, r, 2));
        st[size_t(r)].value = getSpin(m_holeSteps, r, 3);
    }
}

void StrategyDialog::readHoleRules() {
    if (m_holeRules->rowCount() != int(m_rules.holes.size())) return;
    for (int r = 0; r < int(m_rules.holes.size()); ++r) {
        HoleRule &h = m_rules.holes[size_t(r)];
        h.enabled = getCheck(m_holeRules, r, 0);
        h.name = getText(m_holeRules, r, 1);
        h.dMin = getSpin(m_holeRules, r, 2);
        h.dMax = getSpin(m_holeRules, r, 3);
        h.depthMode = getCombo(m_holeRules, r, 4);
    }
}

void StrategyDialog::fillMillRules() {
    const int cur = m_millCur;
    QSignalBlocker b(m_millRules);
    m_millRules->setRowCount(int(m_rules.mills.size()));
    for (int r = 0; r < int(m_rules.mills.size()); ++r) {
        const MillRule &m = m_rules.mills[size_t(r)];
        setCheck(m_millRules, r, 0, m.enabled);
        setText(m_millRules, r, 1, m.name);
        const auto it = std::find(kMillTypes.begin(), kMillTypes.end(), m.type);
        setCombo(m_millRules, r, 2, millTypeNames(), it == kMillTypes.end() ? 0 : int(it - kMillTypes.begin()));
    }
    m_millRules->resizeColumnToContents(0);
    m_millRules->setColumnWidth(2, 200);
    m_millCur = cur;
    if (cur >= 0) m_millRules->setCurrentCell(cur, 1);
    fillMillSteps();
}

void StrategyDialog::fillMillSteps() {
    QSignalBlocker b(m_millSteps);
    m_millSteps->setRowCount(0);
    if (m_millCur < 0 || m_millCur >= int(m_rules.mills.size())) return;
    const auto &st = m_rules.mills[size_t(m_millCur)].steps;
    m_millSteps->setRowCount(int(st.size()));
    for (int r = 0; r < int(st.size()); ++r) {
        const MillStep &s = st[size_t(r)];
        setCheck(m_millSteps, r, 0, s.enabled);
        setCombo(m_millSteps, r, 1, millKindNames(), int(s.kind));
        const auto it = std::find(kMillOps.begin(), kMillOps.end(), s.op);
        setCombo(m_millSteps, r, 2, millOpNames(), it == kMillOps.end() ? 0 : int(it - kMillOps.begin()));
        setSpin(m_millSteps, r, 3, s.toolFactor, 0.05, 1.0, 2);
        setSpin(m_millSteps, r, 4, s.xyAllow, -5, 10, 2, QStringLiteral(" mm"));
        setSpin(m_millSteps, r, 5, s.zAllow, -5, 10, 2, QStringLiteral(" mm"));
        setSpin(m_millSteps, r, 6, s.stepOverPct, 1, 100, 0, QStringLiteral(" %"));
        setSpin(m_millSteps, r, 7, s.stepDown, 0, 100, 2, QStringLiteral(" mm"));
    }
    m_millSteps->resizeColumnToContents(0);
    m_millSteps->setColumnWidth(1, 120);
    for (int c = 3; c <= 7; ++c) m_millSteps->setColumnWidth(c, 100);
}

void StrategyDialog::readMillSteps() {
    if (m_millCur < 0 || m_millCur >= int(m_rules.mills.size())) return;
    auto &st = m_rules.mills[size_t(m_millCur)].steps;
    if (m_millSteps->rowCount() != int(st.size())) return;
    for (int r = 0; r < int(st.size()); ++r) {
        MillStep &s = st[size_t(r)];
        s.enabled = getCheck(m_millSteps, r, 0);
        s.kind = MillKind(getCombo(m_millSteps, r, 1));
        s.op = kMillOps[size_t(std::clamp(getCombo(m_millSteps, r, 2), 0, int(kMillOps.size()) - 1))];
        s.toolFactor = getSpin(m_millSteps, r, 3);
        s.xyAllow = getSpin(m_millSteps, r, 4);
        s.zAllow = getSpin(m_millSteps, r, 5);
        s.stepOverPct = getSpin(m_millSteps, r, 6);
        s.stepDown = getSpin(m_millSteps, r, 7);
    }
}

void StrategyDialog::readMillRules() {
    if (m_millRules->rowCount() != int(m_rules.mills.size())) return;
    for (int r = 0; r < int(m_rules.mills.size()); ++r) {
        MillRule &m = m_rules.mills[size_t(r)];
        m.enabled = getCheck(m_millRules, r, 0);
        m.name = getText(m_millRules, r, 1);
        m.type = kMillTypes[size_t(std::clamp(getCombo(m_millRules, r, 2), 0, int(kMillTypes.size()) - 1))];
    }
}

void StrategyDialog::fillOptions() {
    const Options &o = m_rules.opt;
    m_spotAlways->setChecked(o.spotAlways);
    m_spotMin->setValue(o.spotMinDia);
    m_peckLD->setValue(o.peckLD);
    m_drillTol->setValue(o.drillTol);
    m_helical->setChecked(o.helicalIfNoDrill);
    m_chamferHoles->setChecked(o.chamferHoles);
    m_holeChamfer->setValue(o.holeChamfer);
    m_faceTop->setChecked(o.faceTop);
    m_chamferEdges->setChecked(o.chamferEdges);
    m_edgeChamfer->setValue(o.edgeChamfer);
    m_orderByTool->setChecked(o.orderByTool);
}

void StrategyDialog::readOptions() {
    Options &o = m_rules.opt;
    o.spotAlways = m_spotAlways->isChecked();
    o.spotMinDia = m_spotMin->value();
    o.peckLD = m_peckLD->value();
    o.drillTol = m_drillTol->value();
    o.helicalIfNoDrill = m_helical->isChecked();
    o.chamferHoles = m_chamferHoles->isChecked();
    o.holeChamfer = m_holeChamfer->value();
    o.faceTop = m_faceTop->isChecked();
    o.chamferEdges = m_chamferEdges->isChecked();
    o.edgeChamfer = m_edgeChamfer->value();
    o.orderByTool = m_orderByTool->isChecked();
}

void StrategyDialog::readAll() {
    readHoleRules();
    readHoleSteps();
    readMillRules();
    readMillSteps();
    readOptions();
}

RuleSet StrategyDialog::rules() {
    readAll();
    return m_rules;
}

void StrategyDialog::preview() {
    readAll();
    m_plan->clear();
    if (!m_planner) return;
    const Plan p = m_planner(m_rules);
    int n = 0;
    for (const PlannedOp &op : p.ops) {
        auto *it = new QTreeWidgetItem(m_plan);
        it->setText(0, QString::number(++n));
        it->setText(1, op.name);
        it->setText(2, op.toolText.isEmpty() ? QStringLiteral("T%1").arg(op.toolNumber) : op.toolText);
        it->setText(3, op.features.empty() ? QStringLiteral("kütük üstü") : QString::number(op.features.size()));
    }
    m_plan->resizeColumnToContents(0);
    m_plan->resizeColumnToContents(2);
    QString info = QStringLiteral("<b>%1 işlem</b> oluşturulacak.").arg(p.ops.size());
    if (!p.missing.isEmpty())
        info += QStringLiteral("<br><span style='color:#c0392b'>Takım deposunda eksik: %1</span>").arg(p.missing.join(QStringLiteral(", ")));
    if (!p.notes.isEmpty()) info += QStringLiteral("<br><span style='color:gray'>%1</span>").arg(p.notes.join(QStringLiteral("<br>")));
    m_planInfo->setText(info);
}

void StrategyDialog::loadFile() {
    const QString fn = QFileDialog::getOpenFileName(this, QStringLiteral("Strateji kurallarını yükle"), {}, QStringLiteral("FurCam strateji (*.json)"));
    if (fn.isEmpty()) return;
    QFile f(fn);
    QString err;
    RuleSet r;
    if (!f.open(QIODevice::ReadOnly) || !r.fromJson(f.readAll(), &err)) {
        QMessageBox::warning(this, windowTitle(), QStringLiteral("Dosya okunamadı. %1").arg(err));
        return;
    }
    m_rules = r;
    m_holeCur = m_rules.holes.empty() ? -1 : 0;
    m_millCur = m_rules.mills.empty() ? -1 : 0;
    fillHoleRules();
    fillMillRules();
    fillOptions();
}

void StrategyDialog::saveFile() {
    readAll();
    const QString fn = QFileDialog::getSaveFileName(this, QStringLiteral("Strateji kurallarını dışa aktar"), QStringLiteral("strateji.json"),
                                                    QStringLiteral("FurCam strateji (*.json)"));
    if (fn.isEmpty()) return;
    QFile f(fn);
    if (!f.open(QIODevice::WriteOnly) || f.write(m_rules.toJson()) < 0)
        QMessageBox::warning(this, windowTitle(), QStringLiteral("Dosya yazılamadı."));
}

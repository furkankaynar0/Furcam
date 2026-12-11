#include "EcDialog.h"
#include "OpPictures.h"
#include "ToolLibraryDialog.h"
#include "ToolPictures.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFrame>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QRadioButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTabWidget>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace {
QLabel *rlabel(const QString &t) {
    auto *l = new QLabel(t);
    l->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    l->setWordWrap(true);
    return l;
}
}  // namespace

EcDialog::EcDialog(const Operation &op, const MachiningContext &ctx, MaterialGroup material, int maxRpm, QWidget *parent)
    : OpDialogBase(parent), m_op(op), m_ctx(ctx), m_material(material), m_maxRpm(maxRpm) {
    setWindowTitle(op.typeName());
    m_tabs = new QTabWidget;
}

EcDialog::Form EcDialog::newForm() {
    Form f;
    f.w = new QWidget;
    f.g = new QGridLayout(f.w);
    f.g->setHorizontalSpacing(8);
    f.g->setVerticalSpacing(6);
    f.g->setColumnStretch(1, 1);
    f.g->setColumnStretch(3, 1);
    f.g->setColumnMinimumWidth(1, 150);
    f.g->setColumnMinimumWidth(3, 150);
    return f;
}

void EcDialog::field(Form &f, int col, const QString &label, QWidget *w) {
    if (!label.isEmpty()) {
        QLabel *l = rlabel(label);
        l->setBuddy(w);
        f.g->addWidget(l, f.row, col * 2, Qt::AlignRight | Qt::AlignVCenter);
    }
    f.g->addWidget(w, f.row, col * 2 + 1);
}

void EcDialog::section(Form &f, const QString &title) {
    auto *w = new QWidget;
    auto *h = new QHBoxLayout(w);
    h->setContentsMargins(0, 8, 0, 0);
    auto *line0 = new QFrame;
    line0->setFrameShape(QFrame::HLine);
    line0->setFixedWidth(12);
    auto *t = new QLabel(title);
    auto *line = new QFrame;
    line->setFrameShape(QFrame::HLine);
    h->addWidget(line0);
    h->addWidget(t);
    h->addWidget(line, 1);
    f.g->addWidget(w, f.row++, 0, 1, 4);
}

QButtonGroup *EcDialog::radios(Form &f, int col, const QString &label, const QStringList &items, int current, int span) {
    auto *w = new QWidget;
    auto *v = new QVBoxLayout(w);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(2);
    auto *grp = new QButtonGroup(w);
    for (int k = 0; k < items.size(); ++k) {
        auto *r = new QRadioButton(items[k]);
        grp->addButton(r, k);
        v->addWidget(r);
    }
    if (auto *b = grp->button(std::clamp(current, 0, int(items.size()) - 1))) b->setChecked(true);
    QLabel *l = rlabel(label);
    f.g->addWidget(l, f.row, col * 2, Qt::AlignRight | Qt::AlignTop);
    f.g->addWidget(w, f.row, col * 2 + 1, span, 1);
    connect(grp, &QButtonGroup::idClicked, this, &EcDialog::refresh);
    return grp;
}

QCheckBox *EcDialog::check(Form &f, int col, const QString &label, bool on) {
    auto *c = new QCheckBox;
    c->setChecked(on);
    field(f, col, label, c);
    connect(c, &QCheckBox::toggled, this, &EcDialog::refresh);
    return c;
}

QDoubleSpinBox *EcDialog::num(double v, double lo, double hi, int dec, const QString &special) {
    auto *s = new QDoubleSpinBox;
    s->setRange(lo, hi);
    s->setDecimals(dec);
    s->setValue(v);
    s->setAccelerated(true);
    s->setMinimumWidth(110);
    if (!special.isEmpty()) s->setSpecialValueText(special);
    connect(s, &QDoubleSpinBox::valueChanged, this, &EcDialog::refresh);
    return s;
}

QComboBox *EcDialog::combo(const QStringList &items, int current) {
    auto *c = new QComboBox;
    c->addItems(items);
    c->setCurrentIndex(std::clamp(current, 0, int(items.size()) - 1));
    connect(c, &QComboBox::currentIndexChanged, this, &EcDialog::refresh);
    return c;
}

QComboBox *EcDialog::techCombo() {
    auto *c = new QComboBox;
    c->addItems({QStringLiteral("Yok"), QStringLiteral("Malzemeye göre")});
    c->setToolTip(QStringLiteral("Malzemeye göre: seçili takım ve malzemeden devir / ilerleme önerilir."));
    connect(c, &QComboBox::activated, this, [this, c](int i) {
        for (QComboBox *o : m_techs)
            if (o != c) {
                const QSignalBlocker b(o);
                o->setCurrentIndex(i);
            }
        if (i == 1) suggest();
    });
    m_techs << c;
    return c;
}

void EcDialog::feedSection(Form &f) {
    const OpParams &p = m_op.p;
    section(f, QStringLiteral("İlerleme"));
    m_feed = num(p.feed, 1, 30000, 0);
    m_plunge = num(p.plungeFeed, 1, 30000, 0);
    field(f, 0, QStringLiteral("İlerleme (mm/dk)"), m_feed);
    field(f, 1, QStringLiteral("Dalma İlerlemesi (mm/dk)"), m_plunge);
    next(f);
    m_rpm = new QSpinBox;
    m_rpm->setRange(50, std::max(50, m_maxRpm));
    m_rpm->setValue(std::min(p.rpm, std::max(50, m_maxRpm)));
    m_rpm->setToolTip(QStringLiteral("En yüksek devir: %1 dev/dk (makine ayarı).").arg(m_maxRpm));
    field(f, 0, QStringLiteral("Devir (RPM)"), m_rpm);
    field(f, 1, QStringLiteral("Teknoloji"), techCombo());
    next(f);
}

QLabel *EcDialog::addTab(const QString &name, Form &f, int picRows) {
    auto *pic = new QLabel;
    pic->setFixedSize(230, 165);
    pic->setAlignment(Qt::AlignCenter);
    pic->setStyleSheet(QStringLiteral("QLabel{background:white;border:1px solid #c8c8c8;}"));
    auto *help = new QPushButton(QStringLiteral("?"));
    help->setFixedSize(28, 28);
    help->setToolTip(QStringLiteral("Bu sekmedeki ayarların açıklaması"));
    help->setStyleSheet(QStringLiteral("QPushButton{border-radius:14px;background:#1f5fa8;color:white;font-weight:bold;font-size:15px;}"));
    connect(help, &QPushButton::clicked, this, &EcDialog::showHelp);
    auto *box = new QWidget;
    auto *h = new QHBoxLayout(box);
    h->setContentsMargins(0, 0, 0, 0);
    h->addStretch();
    h->addWidget(help, 0, Qt::AlignTop);
    h->addWidget(pic, 0, Qt::AlignTop);
    f.g->addWidget(box, 0, 2, picRows, 2, Qt::AlignRight | Qt::AlignTop);
    f.g->setRowStretch(f.row, 1);
    auto *w = new QWidget;
    auto *v = new QVBoxLayout(w);
    v->addWidget(f.w);
    v->addStretch();
    auto *sc = new QScrollArea;
    sc->setWidget(w);
    sc->setWidgetResizable(true);
    sc->setFrameShape(QFrame::NoFrame);
    m_tabs->addTab(sc, name);
    return pic;
}

void EcDialog::finish(bool profileList, const QString &profileTitle) {
    const OpParams &p = m_op.p;
    // ---- Takım sayfası ----
    auto *toolPage = new QWidget;
    {
        auto *g = new QGridLayout(toolPage);
        m_tool = new QComboBox;
        m_tool->setIconSize(QSize(20, 20));
        fillToolCombo(p.toolNumber);
        auto *libBtn = new QPushButton(QStringLiteral("Kütüphane…"));
        libBtn->setToolTip(QStringLiteral("Takım deposunu aç: takım seç, yeni takım oluştur veya düzenle."));
        connect(libBtn, &QPushButton::clicked, this, &EcDialog::openLibrary);
        g->addWidget(rlabel(QStringLiteral("Takım")), 0, 0);
        g->addWidget(m_tool, 0, 1);
        g->addWidget(libBtn, 0, 2);
        m_toolInfo = new QLabel;
        m_toolInfo->setWordWrap(true);
        g->addWidget(m_toolInfo, 1, 0, 1, 3);
        auto *sug = new QPushButton(QStringLiteral("Malzemeye göre devir / ilerleme öner"));
        connect(sug, &QPushButton::clicked, this, &EcDialog::suggest);
        g->addWidget(sug, 2, 0, 1, 3);
        m_coolant = new QCheckBox(QStringLiteral("Soğutma sıvısı (M08)"));
        m_coolant->setChecked(p.coolant);
        g->addWidget(m_coolant, 3, 0, 1, 3);
        g->setRowStretch(4, 1);
        g->setColumnStretch(1, 1);
        connect(m_tool, &QComboBox::currentIndexChanged, this, &EcDialog::updateToolInfo);
        connect(m_tool, &QComboBox::currentIndexChanged, this, &EcDialog::suggest);
    }
    // ---- Sınır sayfası ----
    auto *bndPage = new QWidget;
    {
        auto *l = new QVBoxLayout(bndPage);
        if (profileList) {
            auto *grp = new QGroupBox(profileTitle);
            auto *gl = new QVBoxLayout(grp);
            m_geom = new QListWidget;
            if (m_ctx.drawing)
                for (int i = 0; i < static_cast<int>(m_ctx.drawing->items.size()); ++i) {
                    const Polyline2D &pl = m_ctx.drawing->items[static_cast<size_t>(i)];
                    if (!pl.closed && !m_openCurves) continue;
                    auto *it = new QListWidgetItem(QStringLiteral("%1. %2").arg(i + 1).arg(pl.describe()), m_geom);
                    it->setData(Qt::UserRole, i);
                    it->setFlags(it->flags() | Qt::ItemIsUserCheckable);
                    const bool on = std::find(p.geometry.begin(), p.geometry.end(), i) != p.geometry.end();
                    it->setCheckState(on ? Qt::Checked : Qt::Unchecked);
                }
            if (m_geom->count() == 0) gl->addWidget(new QLabel(m_openCurves ? QStringLiteral("Çizim yok. Önce Dosya > DXF içe aktar ile çizim açın.") : QStringLiteral("Kapalı çizim yok. Önce Dosya > DXF içe aktar ile çizim açın.")));
            gl->addWidget(m_geom);
            auto *all = new QPushButton(QStringLiteral("Tümünü seç"));
            connect(all, &QPushButton::clicked, this, [this] {
                for (int i = 0; i < m_geom->count(); ++i) m_geom->item(i)->setCheckState(Qt::Checked);
            });
            gl->addWidget(all);
            l->addWidget(grp);
        } else {
            l->addWidget(new QLabel(QStringLiteral("Bu işlem tüm parçada çalışır.")));
        }
        l->addStretch();
    }
    // ---- Bilgi ----
    auto *infoPage = new QWidget;
    {
        auto *il = new QVBoxLayout(infoPage);
        QString s = QStringLiteral("<b>%1</b><br>").arg(m_op.typeName().toHtmlEscaped());
        if (!m_op.path.empty())
            s += QStringLiteral("Son hesap: %1 hareket, kesme yolu %2 mm, hızlı %3 mm<br>")
                     .arg(m_op.path.moves.size())
                     .arg(m_op.path.feedLength(), 0, 'f', 0)
                     .arg(m_op.path.rapidLength(), 0, 'f', 0);
        else
            s += QStringLiteral("Henüz hesaplanmadı.<br>");
        if (!m_op.warnings.isEmpty()) {
            s += QStringLiteral("<br><b>Uyarılar</b><ul>");
            for (const QString &w : m_op.warnings) s += QStringLiteral("<li>%1</li>").arg(w.toHtmlEscaped());
            s += QStringLiteral("</ul>");
        }
        auto *l = new QLabel(s);
        l->setWordWrap(true);
        l->setAlignment(Qt::AlignTop | Qt::AlignLeft);
        il->addWidget(l);
        il->addStretch();
    }
    m_stack = new QStackedWidget;
    m_stack->addWidget(m_tabs);
    m_stack->addWidget(toolPage);
    m_stack->addWidget(bndPage);
    m_stack->addWidget(infoPage);

    // ---- Şerit ----
    auto *strip = new QWidget;
    strip->setObjectName(QStringLiteral("fcStrip"));
    strip->setStyleSheet(QStringLiteral("#fcStrip{background:#000;}"
                                        "QToolButton{background:#2a2a2a;border:none;margin:0 1px 0 0;}"
                                        "QToolButton:hover{background:#3d3d3d;}"
                                        "QToolButton:checked{background:#d4a90c;border-bottom:3px solid white;}"));
    auto *sl = new QHBoxLayout(strip);
    sl->setContentsMargins(0, 0, 0, 0);
    sl->setSpacing(0);
    m_pages = new QButtonGroup(this);
    const struct {
        oppic::Strip s;
        const char *tip;
    } defs[] = {{oppic::Strip::Operation, "İşlem parametreleri"},
                {oppic::Strip::Tool, "Takım"},
                {oppic::Strip::Boundary, "Sınır / profil"},
                {oppic::Strip::Info, "Bilgi ve uyarılar"}};
    for (int k = 0; k < 4; ++k) {
        auto *b = new QToolButton;
        b->setCheckable(true);
        b->setIcon(oppic::stripIcon(defs[k].s, 30));
        b->setIconSize(QSize(30, 30));
        b->setFixedSize(64, 44);
        b->setToolTip(QString::fromUtf8(defs[k].tip));
        m_pages->addButton(b, k);
        sl->addWidget(b);
    }
    sl->addStretch();
    m_pages->button(0)->setChecked(true);
    connect(m_pages, &QButtonGroup::idClicked, m_stack, &QStackedWidget::setCurrentIndex);

    // ---- Alt çubuk ----
    auto *bottom = new QWidget;
    bottom->setObjectName(QStringLiteral("fcBottom"));
    bottom->setStyleSheet(QStringLiteral("#fcBottom{background:#000;}"
                                         "QPushButton#ok{background:#0a63d8;color:white;border:1px solid white;min-width:110px;min-height:28px;}"
                                         "QPushButton#cancel{background:#000;color:white;border:1px solid white;min-width:110px;min-height:28px;}"));
    auto *bl = new QHBoxLayout(bottom);
    bl->setContentsMargins(10, 6, 10, 6);
    auto *helpB = new QPushButton(QStringLiteral("?"));
    helpB->setFixedSize(28, 28);
    helpB->setStyleSheet(QStringLiteral("QPushButton{border-radius:14px;background:#1f5fa8;color:white;font-weight:bold;font-size:15px;border:1px solid white;}"));
    connect(helpB, &QPushButton::clicked, this, &EcDialog::showHelp);
    auto *okB = new QPushButton(QStringLiteral("TAMAM"));
    okB->setObjectName(QStringLiteral("ok"));
    okB->setToolTip(QStringLiteral("Ayarları kaydet ve takım yolunu hesapla"));
    okB->setDefault(true);
    auto *cancelB = new QPushButton(QStringLiteral("İptal"));
    cancelB->setObjectName(QStringLiteral("cancel"));
    connect(okB, &QPushButton::clicked, this, &QDialog::accept);
    connect(cancelB, &QPushButton::clicked, this, &QDialog::reject);
    bl->addWidget(helpB);
    bl->addStretch();
    bl->addWidget(okB);
    bl->addWidget(cancelB);

    auto *lay = new QVBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(0);
    lay->addWidget(strip);
    auto *mid = new QWidget;
    auto *ml = new QVBoxLayout(mid);
    ml->setContentsMargins(8, 6, 8, 6);
    ml->addWidget(m_stack);
    lay->addWidget(mid, 1);
    lay->addWidget(bottom);
    resize(720, 700);
    updateToolInfo();
    if (m_op.name.isEmpty()) suggest();
}

void EcDialog::fillToolCombo(int selectNumber) {
    const QSignalBlocker b(m_tool);
    m_tool->clear();
    int sel = 0;
    if (m_ctx.tools) {
        std::vector<const Tool *> list;
        for (const Tool &tl : m_ctx.tools->tools) list.push_back(&tl);
        std::sort(list.begin(), list.end(), [](const Tool *a, const Tool *c) { return a->number < c->number; });
        for (const Tool *tl : list) {
            if (tl->number == selectNumber) sel = m_tool->count();
            m_tool->addItem(toolTypeIcon(tl->type, 20), QStringLiteral("T%1  %2").arg(tl->number).arg(tl->name), tl->number);
        }
    }
    m_tool->setCurrentIndex(sel);
}

void EcDialog::updateToolInfo() {
    if (!m_ctx.tools || !m_toolInfo) return;
    const int num = m_tool->currentData().toInt();
    for (const Tool &tl : m_ctx.tools->tools)
        if (tl.number == num)
            m_toolInfo->setText(QStringLiteral("%1\nÇap %2 mm, köşe R%3, kesme boyu %4 mm, taşma %5 mm, %6 ağız")
                                    .arg(toolTypeName(tl.type))
                                    .arg(tl.diameter)
                                    .arg(tl.cornerRadius)
                                    .arg(tl.fluteLength)
                                    .arg(tl.stickout)
                                    .arg(tl.flutes));
}

void EcDialog::openLibrary() {
    if (!m_ctx.tools) return;
    const int cur = m_tool->currentData().toInt();
    ToolCategory cat = ToolCategory::Milling;
    if (const Tool *t = m_ctx.tools->find(cur)) cat = t->category();
    ToolLibraryDialog dlg(*m_ctx.tools, this, ToolLibraryDialog::Mode::Select, cat, cur);
    dlg.setMachine(m_material, m_maxRpm, 24);
    if (!m_editLib) dlg.setReadOnly(true);
    const bool ok = dlg.exec() == QDialog::Accepted;
    if (m_editLib && dlg.modified()) {
        *m_editLib = dlg.library();
        m_ctx.tools = m_editLib;
        m_libChanged = true;
        fillToolCombo(cur);
    }
    if (ok && dlg.selectedNumber() > 0) {
        const int i = m_tool->findData(dlg.selectedNumber());
        if (i >= 0) m_tool->setCurrentIndex(i);
    }
    updateToolInfo();
    suggest();
}

void EcDialog::suggest() {
    if (!m_ctx.tools || !m_tool || !m_feed) return;
    const int num = m_tool->currentData().toInt();
    for (const Tool &tl : m_ctx.tools->tools)
        if (tl.number == num) {
            const CuttingData c = suggestCutting(tl, m_material, m_maxRpm);
            m_rpm->setValue(std::min(c.rpm, m_maxRpm));
            m_feed->setValue(std::round(c.feed));
            m_plunge->setValue(c.plungeFeed);
            return;
        }
}

void EcDialog::showHelp() {
    QString text;
    const int page = m_stack ? m_stack->currentIndex() : 0;
    if (page == 0) text = helpText(m_tabs->currentIndex());
    else if (page == 1) text = QStringLiteral("<b>Takım</b><br>İşlemin takımı. Devir ve ilerleme Genel sekmesindedir; öner düğmesi malzemeye göre doldurur.");
    else if (page == 2) text = QStringLiteral("<b>Sınır</b><br>Kütük tipi Profil iken işlenecek alan buradaki seçili kapalı çizimlerdir.");
    else text = QStringLiteral("<b>Bilgi</b><br>Son hesabın özeti ve uyarıları.");
    QMessageBox::information(this, QStringLiteral("Yardım"), text);
}

int EcDialog::pageCount() const { return m_stack->count(); }
int EcDialog::tabCount() const { return m_tabs->count(); }
void EcDialog::showPage(int page, int tab) {
    if (page >= 0 && page < m_stack->count()) {
        m_stack->setCurrentIndex(page);
        m_pages->button(page)->setChecked(true);
    }
    if (tab >= 0 && tab < m_tabs->count()) m_tabs->setCurrentIndex(tab);
}

Operation EcDialog::result() const {
    Operation op = m_op;
    if (op.name.isEmpty()) op.name = op.typeName();
    OpParams &p = op.p;
    p.toolNumber = m_tool->currentData().toInt();
    if (m_feed) p.feed = m_feed->value();
    if (m_plunge) p.plungeFeed = m_plunge->value();
    if (m_rpm) p.rpm = m_rpm->value();
    p.coolant = m_coolant->isChecked();
    if (m_geom) {
        p.geometry.clear();
        for (int i = 0; i < m_geom->count(); ++i)
            if (m_geom->item(i)->checkState() == Qt::Checked) p.geometry.push_back(m_geom->item(i)->data(Qt::UserRole).toInt());
    }
    applyParams(p);
    op.dirty = true;
    return op;
}

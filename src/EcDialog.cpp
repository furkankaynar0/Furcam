#include "EcDialog.h"
#include "OpPictures.h"
#include "ToolLibraryDialog.h"
#include "ToolPictures.h"
#include "Snap.h"
#include "Viewer.h"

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
    // ---- Sınır sayfası: çizim listesi, tanınan unsurlar, giriş / çıkış noktası ve 3B seçici ----
    auto *bndPage = new QWidget;
    {
        auto *row = new QHBoxLayout(bndPage);
        row->setContentsMargins(0, 0, 0, 0);
        auto *leftW = new QWidget;
        auto *l = new QVBoxLayout(leftW);
        l->setContentsMargins(0, 0, 0, 0);
        leftW->setMinimumWidth(300);
        leftW->setMaximumWidth(380);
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
            if (m_geom->count() == 0) {
                gl->addWidget(new QLabel(m_openCurves ? QStringLiteral("Çizim yok (DOSYA > DXF İçe Aktar).") : QStringLiteral("Kapalı çizim yok (DOSYA > DXF İçe Aktar).")));
                m_geom->setMaximumHeight(60);
            }
            gl->addWidget(m_geom);
            auto *all = new QPushButton(QStringLiteral("Tümünü seç"));
            connect(all, &QPushButton::clicked, this, [this] {
                for (int i = 0; i < m_geom->count(); ++i) m_geom->item(i)->setCheckState(Qt::Checked);
            });
            gl->addWidget(all);
            l->addWidget(grp);
        }
        // Tanınan unsurlar (UNSURLAR > Unsur Bul ile bulunanlar): işaretlenen unsurlarda çalışır
        {
            auto *grp = new QGroupBox(QStringLiteral("Unsurlar (modelde tanınan)"));
            auto *gl = new QVBoxLayout(grp);
            m_featList = new QListWidget;
            m_featOrig = p.features;
            if (m_ctx.features)
                for (int i = 0; i < static_cast<int>(m_ctx.features->size()); ++i) {
                    const Feature &f = (*m_ctx.features)[static_cast<size_t>(i)];
                    auto *it = new QListWidgetItem(QStringLiteral("%1. %2").arg(i + 1).arg(f.describe()), m_featList);
                    it->setData(Qt::UserRole, i);
                    it->setFlags(it->flags() | Qt::ItemIsUserCheckable);
                    const bool on = std::find(p.features.begin(), p.features.end(), i) != p.features.end();
                    it->setCheckState(on ? Qt::Checked : Qt::Unchecked);
                }
            if (m_featList->count() == 0)
                gl->addWidget(new QLabel(QStringLiteral("Unsur yok: model açın, UNSURLAR > Unsur Bul.")));
            gl->addWidget(m_featList, 1);
            auto *hb = new QHBoxLayout;
            auto *all = new QPushButton(QStringLiteral("Tümü"));
            auto *none = new QPushButton(QStringLiteral("Hiçbiri"));
            connect(all, &QPushButton::clicked, this, [this] {
                for (int i = 0; i < m_featList->count(); ++i) m_featList->item(i)->setCheckState(Qt::Checked);
            });
            connect(none, &QPushButton::clicked, this, [this] {
                for (int i = 0; i < m_featList->count(); ++i) m_featList->item(i)->setCheckState(Qt::Unchecked);
            });
            hb->addWidget(all);
            hb->addWidget(none);
            gl->addLayout(hb);
            auto *tip = new QLabel(QStringLiteral("Hiçbiri işaretli değilse işlem kendi model tipine göre çalışır. Sağdaki görünümde parçaya tıklayarak da seçebilirsiniz."));
            tip->setWordWrap(true);
            tip->setStyleSheet(QStringLiteral("color:palette(mid);"));
            gl->addWidget(tip);
            connect(m_featList, &QListWidget::itemChanged, this, [this] { refreshPicker(); });
            l->addWidget(grp, 1);
        }
        // Giriş / çıkış noktası (pencerenin kendi alanları yoksa)
        if (!m_ownEntry || !m_ownExit) {
            auto *grp = new QGroupBox(m_ownEntry ? QStringLiteral("Çıkış Noktası") : QStringLiteral("Giriş / Çıkış Noktası"));
            auto *g = new QGridLayout(grp);
            auto mk = [&](double v) {
                auto *sb = new QDoubleSpinBox;
                sb->setRange(-10000, 10000);
                sb->setDecimals(3);
                sb->setValue(v);
                connect(sb, &QDoubleSpinBox::valueChanged, this, [this] { refreshPicker(); });
                return sb;
            };
            int r = 0;
            if (!m_ownEntry) {
                m_cEntryOn = new QCheckBox(QStringLiteral("Giriş noktası"));
                m_cEntryOn->setToolTip(QStringLiteral("İşlem bu noktaya en yakın yerden başlar (takım önce bu noktanın üstüne gider)."));
                m_cEntryOn->setChecked(p.entryMode == 1 || !p.autoStart);
                m_cEntryX = mk(p.entryMode == 1 ? p.entryX : p.startX);
                m_cEntryY = mk(p.entryMode == 1 ? p.entryY : p.startY);
                g->addWidget(m_cEntryOn, r, 0, 1, 2);
                g->addWidget(pickButton(m_cEntryX, m_cEntryY, QStringLiteral("giriş noktasını"), QColor(40, 200, 70), [this] { m_cEntryOn->setChecked(true); }), r++, 2);
                g->addWidget(new QLabel(QStringLiteral("X")), r, 0);
                g->addWidget(m_cEntryX, r++, 1, 1, 2);
                g->addWidget(new QLabel(QStringLiteral("Y")), r, 0);
                g->addWidget(m_cEntryY, r++, 1, 1, 2);
                connect(m_cEntryOn, &QCheckBox::toggled, this, [this] { refreshPicker(); });
            }
            if (!m_ownExit) {
                m_cExitOn = new QCheckBox(QStringLiteral("Çıkış noktası"));
                m_cExitOn->setToolTip(QStringLiteral("İşlem bitince takım emniyet yüksekliğinde bu noktaya gider."));
                m_cExitOn->setChecked(p.exitMode == 1);
                m_cExitX = mk(p.exitX);
                m_cExitY = mk(p.exitY);
                g->addWidget(m_cExitOn, r, 0, 1, 2);
                g->addWidget(pickButton(m_cExitX, m_cExitY, QStringLiteral("çıkış noktasını"), QColor(230, 60, 60), [this] { m_cExitOn->setChecked(true); }), r++, 2);
                g->addWidget(new QLabel(QStringLiteral("X")), r, 0);
                g->addWidget(m_cExitX, r++, 1, 1, 2);
                g->addWidget(new QLabel(QStringLiteral("Y")), r, 0);
                g->addWidget(m_cExitY, r++, 1, 1, 2);
                connect(m_cExitOn, &QCheckBox::toggled, this, [this] { refreshPicker(); });
            }
            g->setColumnStretch(1, 1);
            l->addWidget(grp);
        }
        row->addWidget(leftW);
        // 3B seçici
        m_picker = new Viewer;
        m_picker->setMinimumSize(360, 360);
        connect(m_picker, &Viewer::pointPicked, this, &EcDialog::onPicked);
        row->addWidget(m_picker, 1);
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
    connect(m_pages, &QButtonGroup::idClicked, this, [this](int id) {
        if (id != 2) m_activeTarget = -1;  // başka sayfaya geçildi: nokta seçimi iptal
        m_stack->setCurrentIndex(id);
        if (id == 2) buildPicker();
    });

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
        if (page == 2) buildPicker();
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
    std::vector<int> feats;
    if (m_featList)
        for (int i = 0; i < m_featList->count(); ++i)
            if (m_featList->item(i)->checkState() == Qt::Checked) feats.push_back(m_featList->item(i)->data(Qt::UserRole).toInt());
    const bool featChanged = feats != m_featOrig;
    if (m_featList) p.features = feats;
    applyParams(p);
    if (m_featList && featChanged) {
        p.features = feats;
        if (!feats.empty()) {
            p.selectedOnly = true;  // Paralel / Sabit aralıklı / Z sabit: yalnız seçilen unsurlar
            if (op.type == OpType::Drilling || op.type == OpType::GunDrill || op.type == OpType::ThreadMill) p.modelType = 0;
        }
    }
    if (m_cEntryOn) {
        const bool on = m_cEntryOn->isChecked();
        p.entryMode = on ? 1 : 0;
        p.autoStart = !on;
        if (on) {
            p.entryX = p.startX = m_cEntryX->value();
            p.entryY = p.startY = m_cEntryY->value();
        }
    }
    if (m_cExitOn) {
        p.exitMode = m_cExitOn->isChecked() ? 1 : 0;
        p.exitX = m_cExitX->value();
        p.exitY = m_cExitY->value();
    }
    op.dirty = true;
    return op;
}

QWidget *EcDialog::withPick(QWidget *w, QPushButton *b) {
    auto *box = new QWidget;
    auto *h = new QHBoxLayout(box);
    h->setContentsMargins(0, 0, 0, 0);
    h->addWidget(w, 1);
    h->addWidget(b);
    return box;
}

QPushButton *EcDialog::pickButton(QDoubleSpinBox *x, QDoubleSpinBox *y, const QString &what, QColor color, std::function<void()> after,
                                  std::function<bool()> shown) {
    auto *b = new QPushButton(QStringLiteral("Parçadan seç"));
    b->setToolTip(QStringLiteral("Sınır sayfasındaki 3B görünümde parçaya tıklayarak %1 seçin (nesne yakalama: uç, orta, merkez).").arg(what));
    const int idx = static_cast<int>(m_targets.size());
    m_targets.push_back({x, y, what, color, std::move(after), std::move(shown)});
    connect(b, &QPushButton::clicked, this, [this, idx] {
        m_returnPage = m_stack->currentIndex();
        m_activeTarget = idx;
        showPage(2);
        setClickHint();
    });
    connect(x, &QDoubleSpinBox::valueChanged, this, [this] { refreshPicker(); });
    connect(y, &QDoubleSpinBox::valueChanged, this, [this] { refreshPicker(); });
    return b;
}

void EcDialog::setClickHint() {
    if (!m_picker) return;
    if (m_activeTarget >= 0)
        m_picker->setHint(QStringLiteral("Parçaya tıklayarak %1 seçin (F3 / yeşil işaret: yakalama)").arg(m_targets[size_t(m_activeTarget)].what));
    else
        m_picker->setHint(m_featList && m_featList->count() ? QStringLiteral("Unsur seçmek için parçaya tıklayın (tekrar tıklama seçimi kaldırır)") : QString());
}

void EcDialog::buildPicker() {
    if (!m_picker) return;
    if (!m_pickerBuilt) {
        m_pickerBuilt = true;
        if (width() < 1000) resize(1000, std::max(height(), 720));
        const double dz = m_ctx.model.valid ? m_ctx.model.max.z() : 0.0;
        if (m_ctx.mesh && !m_ctx.mesh->empty()) m_picker->setMesh(*m_ctx.mesh);
        m_picker->setStock(m_ctx.stock);
        m_picker->setSnapPoints(snapCandidates(m_ctx.mesh && !m_ctx.mesh->empty() ? m_ctx.mesh : nullptr,
                                               m_ctx.drawing && !m_ctx.drawing->empty() ? m_ctx.drawing : nullptr, dz, m_ctx.features));
        m_picker->setPickPlane(m_ctx.drawing && !m_ctx.drawing->empty(), dz);
        refreshPicker();
        m_picker->setView(Viewer::View::Iso);
    }
    setClickHint();
}

void EcDialog::refreshPicker() {
    if (!m_picker || !m_pickerBuilt) return;
    std::vector<Viewer::Segment> segs;
    const double dz = m_ctx.model.valid ? m_ctx.model.max.z() : 0.0;
    if (m_ctx.drawing)
        for (const Polyline2D &pl : m_ctx.drawing->items) {
            const size_t n = pl.pts.size();
            for (size_t i = 0; i + 1 < n + (pl.closed ? 1 : 0); ++i) {
                const QPointF a = pl.pts[i], b = pl.pts[(i + 1) % n];
                segs.push_back({QVector3D(float(a.x()), float(a.y()), float(dz)), QVector3D(float(b.x()), float(b.y()), float(dz)), QVector3D(0.75f, 0.75f, 0.8f)});
            }
        }
    if (m_ctx.features && m_featList) {
        std::vector<char> sel(m_ctx.features->size(), 0);
        for (int i = 0; i < m_featList->count(); ++i)
            if (m_featList->item(i)->checkState() == Qt::Checked) {
                const int k = m_featList->item(i)->data(Qt::UserRole).toInt();
                if (k >= 0 && k < int(sel.size())) sel[size_t(k)] = 1;
            }
        for (size_t k = 0; k < m_ctx.features->size(); ++k) {
            const Feature &f = (*m_ctx.features)[k];
            const QVector3D col = sel[k] ? QVector3D(1.0f, 0.55f, 0.05f) : QVector3D(0.3f, 0.7f, 0.95f);
            auto loop = [&](const std::vector<QPointF> &pl, double z) {
                for (size_t i = 0; i < pl.size(); ++i) {
                    const QPointF a = pl[i], b = pl[(i + 1) % pl.size()];
                    segs.push_back({QVector3D(float(a.x()), float(a.y()), float(z) + 0.05f), QVector3D(float(b.x()), float(b.y()), float(z) + 0.05f), col});
                }
            };
            if (!sel[k] && f.type == Feature::Flat) continue;  // seçili olmayan düz yüzeyler kalabalık yapmasın
            loop(f.boundary, f.topZ);
            if (sel[k] && f.type != Feature::Flat) loop(f.boundary, f.bottomZ);
        }
    }
    // Giriş / çıkış işaretleri: nokta üstünde dik çizgi ve artı
    const float top = m_ctx.stock.valid ? m_ctx.stock.max.z() : float(dz);
    auto marker = [&](double x, double y, QColor c) {
        const QVector3D col(float(c.redF()), float(c.greenF()), float(c.blueF()));
        const float s = 4.0f;
        const QVector3D p(float(x), float(y), top);
        segs.push_back({p, p + QVector3D(0, 0, 25), col});
        segs.push_back({p - QVector3D(s, 0, 0), p + QVector3D(s, 0, 0), col});
        segs.push_back({p - QVector3D(0, s, 0), p + QVector3D(0, s, 0), col});
    };
    for (const PickTarget &t : m_targets) {
        // Ortak grupta kapalı olanlar gösterilmez
        if (t.x == m_cEntryX && m_cEntryOn && !m_cEntryOn->isChecked()) continue;
        if (t.x == m_cExitX && m_cExitOn && !m_cExitOn->isChecked()) continue;
        if (t.shown && !t.shown()) continue;
        marker(t.x->value(), t.y->value(), t.color);
    }
    m_picker->setOverlay(std::move(segs));
}

void EcDialog::onPicked(QVector3D p, bool) {
    if (m_activeTarget >= 0 && m_activeTarget < int(m_targets.size())) {
        PickTarget &t = m_targets[size_t(m_activeTarget)];
        t.x->setValue(p.x());
        t.y->setValue(p.y());
        if (t.after) t.after();
        m_activeTarget = -1;
        setClickHint();
        refreshPicker();
        if (m_returnPage != 2) showPage(m_returnPage);
        return;
    }
    if (!m_featList || !m_ctx.features) return;
    const int k = featureAtPoint(*m_ctx.features, p);
    if (k < 0) return;
    for (int i = 0; i < m_featList->count(); ++i)
        if (m_featList->item(i)->data(Qt::UserRole).toInt() == k) {
            QListWidgetItem *it = m_featList->item(i);
            it->setCheckState(it->checkState() == Qt::Checked ? Qt::Unchecked : Qt::Checked);
            m_featList->scrollToItem(it);
            m_featList->setCurrentItem(it);
        }
}

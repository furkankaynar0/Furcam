#include "OpForm.h"
#include "Art.h"
#include "OpDialogBase.h"
#include "Theme.h"

#include <QAbstractButton>
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QEvent>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QLabel>
#include <QLocale>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QRadioButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>

namespace {
bool explicitlyHidden(const QWidget *w) { return w->isHidden() && w->testAttribute(Qt::WA_WState_ExplicitShowHide); }

// "Paralellik Açısı" -> "Paralellik açısı"; kısaltmalar (XY, NC, G41) olduğu gibi kalır

// Birim etiketten kutunun içine geçer: "İlerleme (mm/dk)" -> "İlerleme", kutuda "950 mm/dk"
QString withUnit(QString label, QWidget *field) {
    auto *d = qobject_cast<QDoubleSpinBox *>(field);
    auto *n = qobject_cast<QSpinBox *>(field);
    if (!d && !n) return label;
    auto set = [&](const QString &u) {
        if (d && d->suffix().isEmpty()) d->setSuffix(u);
        if (n && n->suffix().isEmpty()) n->setSuffix(u);
    };
    for (const QString &u : {QStringLiteral("mm/dk"), QStringLiteral("mm/tur")})
        if (label.contains(QStringLiteral("(%1)").arg(u))) {
            set(QLatin1Char(' ') + u);
            return label.remove(QStringLiteral("(%1)").arg(u)).trimmed();
        }
    if (label.contains(QStringLiteral("(RPM)"))) {
        set(QStringLiteral(" dev/dk"));
        return label.remove(QStringLiteral("(RPM)")).trimmed();
    }
    if (label.contains(QStringLiteral("(%Takım çapı)"))) {
        set(QStringLiteral(" % çap"));
        return label.remove(QStringLiteral("(%Takım çapı)")).trimmed();
    }
    if (label.contains(QLatin1Char('%'))) {
        set(QStringLiteral(" %"));
        return label.remove(QLatin1Char('%')).simplified();
    }
    if (label.contains(QStringLiteral("Yüzdesi")) || label == QStringLiteral("Talaş İlerlemesi")) set(QStringLiteral(" %"));
    else if (label.contains(QStringLiteral("Açı"))) set(QStringLiteral("°"));
    else if (d && d->decimals() >= 2 && !label.contains(QStringLiteral("Oran"))) {
        for (const char *k : {"Ofset", "Offset", "Derinli", "Mesafe", "Tolerans", "Yarıçap", "Genişli", "Çap", "Uzunluk", "Yüksekli", "Paso Miktarı", "Önceki Pay", "En Az Kalan", "Radyus Yumuşat"})
            if (label.contains(QString::fromUtf8(k))) {
                set(QStringLiteral(" mm"));
                break;
            }
    }
    return label;
}

// Strateji adından kart resmi; bilinmeyen ad boş döner (o listede kart yerine açılır liste kalır)
QIcon strategyPicture(const QComboBox *c, int i) {
    if (const QVariant d = c->itemData(i); d.isValid()) return opTypePicture(d.toInt());
    static const std::pair<const char *, const char *> map[] = {
        {"Forma Gör", "kaba"},       {"Paralel", "taban"},          {"Dalgaformu", "troko"},     {"Dışarıdan İçeriye", "cep"}, {"Sadece Duvar Dibi", "kose"},
        {"2D", "kanal"},             {"3D", "yansit"},              {"Zemin Temizle", "cep"},    {"Finish", "kontur"},         {"Geometriyi İzle", "gravur"},
        {"Merkezçizgisi", "yazi"},   {"Del", "delik"},              {"Talaşkır", "k_matkap"},    {"Rayba", "k_duz"},           {"Bara", "k_bara"},
        {"Helisel", "dis"},          {"Derin Delik", "derin"}};
    const QString t = c->itemText(i);
    for (const auto &[name, pic] : map)
        if (t == QString::fromUtf8(name) || (t.startsWith(QString::fromUtf8(name)) && t.size() > 3 && qstrlen(name) > 4)) return art::picture(QLatin1String(pic));
    return {};
}

// Resimli seçim kartı
class Card : public QAbstractButton {
public:
    Card(const QIcon &pic, const QString &text, int height) {
        setIcon(pic);
        setText(text);
        setCheckable(true);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::StrongFocus);
        setMinimumWidth(78);
        setFixedHeight(height);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setAttribute(Qt::WA_Hover);
    }
    QSize sizeHint() const override { return {104, height()}; }

protected:
    void paintEvent(QPaintEvent *) override {
        const RibbonColors &c = currentTheme().ribbon;
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QRectF r = QRectF(rect()).adjusted(1.5, 1.5, -1.5, -1.5);
        QPainterPath path;
        path.addRoundedRect(r, 9, 9);
        const int textH = height() > 100 ? 36 : 22;
        p.save();
        p.setClipPath(path);
        p.fillRect(r, c.page);
        QLinearGradient g(0, 0, 0, height() - textH);
        g.setColorAt(0, isChecked() ? c.accentSoft : c.page);
        g.setColorAt(1, c.bg);
        p.fillRect(QRectF(0, 0, width(), height() - textH), g);
        const QRect pr = QRect(5, 4, width() - 10, height() - textH - 6);
        icon().paint(&p, pr, Qt::AlignCenter);
        p.restore();
        QFont f(art::condensed());
        f.setPixelSize(13);
        f.setBold(true);
        p.setFont(f);
        p.setPen(isEnabled() ? c.text : palette().color(QPalette::Disabled, QPalette::Text));
        p.drawText(QRect(4, height() - textH, width() - 8, textH - 3), Qt::AlignCenter | Qt::TextWordWrap, text());
        const bool on = isChecked();
        p.setPen(QPen(on || underMouse() || hasFocus() ? c.accentBright : c.border, on ? 2 : 1));
        p.setBrush(Qt::NoBrush);
        p.drawPath(path);
    }
};

// Listenin yerine kartlar. Liste gizli kalır ve değeri taşımayı sürdürür.
QWidget *makeCards(QComboBox *src) {
    const int n = src->count();
    if (n < 2) return nullptr;
    QList<QIcon> pics;
    for (int i = 0; i < n; ++i) {
        pics << strategyPicture(src, i);
        if (pics.back().isNull()) return nullptr;
    }
    auto *w = new QWidget;
    auto *g = new QGridLayout(w);
    g->setContentsMargins(0, 0, 0, 0);
    g->setSpacing(7);
    auto *grp = new QButtonGroup(w);
    for (int i = 0; i < n; ++i) {
        auto *b = new Card(pics[i], sentenceCase(src->itemText(i)), n <= 3 ? 130 : 79);
        QString tip = src->itemData(i, Qt::ToolTipRole).toString();
        b->setToolTip(tip.isEmpty() ? src->toolTip() : tip);
        b->setChecked(i == src->currentIndex());
        grp->addButton(b, i);
        g->addWidget(b, i / 3, i % 3);
    }
    if (n == 2) g->setColumnStretch(2, 1);
    g->setRowStretch(g->rowCount(), 1);
    QObject::connect(grp, &QButtonGroup::idClicked, src, &QComboBox::setCurrentIndex);
    QObject::connect(src, &QComboBox::currentIndexChanged, w, [grp](int i) {
        if (auto *b = grp->button(i)) b->setChecked(true);
    });
    src->setParent(w);
    src->hide();
    return w;
}

// Alt alta seçenek düğmeleri -> açılır liste (düğmeler gizli kalır, değer yine onlarda)
QComboBox *comboFromRadios(QWidget *w) {
    const auto radios = w->findChildren<QRadioButton *>(Qt::FindDirectChildrenOnly);
    if (radios.size() < 2 || w->findChildren<QWidget *>(Qt::FindDirectChildrenOnly).size() != radios.size()) return nullptr;
    auto *c = new QComboBox(w);
    QStringList tips;
    for (int i = 0; i < radios.size(); ++i) {
        QRadioButton *r = radios[i];
        c->addItem(r->text());
        c->setItemData(i, r->toolTip(), Qt::ToolTipRole);
        if (!r->toolTip().isEmpty() && !tips.contains(r->toolTip())) tips << r->toolTip();
        if (r->isChecked()) c->setCurrentIndex(i);
        r->hide();
        QObject::connect(r, &QRadioButton::toggled, c, [c, i](bool on) {
            if (on) c->setCurrentIndex(i);
        });
    }
    c->setToolTip(tips.isEmpty() ? w->toolTip() : tips.join(QLatin1Char('\n')));
    QObject::connect(c, &QComboBox::currentIndexChanged, w, [radios](int i) {
        if (i >= 0 && i < radios.size() && !radios[i]->isChecked()) radios[i]->click();
    });
    if (w->layout()) w->layout()->addWidget(c);
    return c;
}

void addItem(OpForm::Parts &out, const QString &section, QString label, QWidget *w, bool wide) {
    if (w->property("fcPic").toBool()) {
        out.picture = w;
        return;
    }
    if (w->property("fcHelp").toBool()) {
        out.help = w;
        return;
    }
    OpForm::Item it;
    it.section = section;
    it.field = w;
    it.hidden = explicitlyHidden(w);
    if (auto *c = qobject_cast<QCheckBox *>(w); c && !c->text().isEmpty() && label.isEmpty()) {
        label = c->text();
        c->setAccessibleName(label);
        c->setText(QString());
        wide = label.size() > 34;
    }
    it.label = label;
    it.wide = wide || (label.isEmpty() && qobject_cast<QLabel *>(w));
    out.items.push_back(it);
}

void collect(QLayout *lay, QString &section, OpForm::Parts &out);

// layoutItem'ın sahibi çağırandır
void collectItem(QLayoutItem *it, QString &section, const QString &label, bool wide, OpForm::Parts &out) {
    if (!it) return;
    if (QWidget *w = it->widget()) {
        if (const QVariant s = w->property("fcSection"); s.isValid()) {
            section = s.toString();
            w->hide();
        } else if (auto *g = qobject_cast<QGroupBox *>(w); g && !g->isCheckable() && g->layout() && label.isEmpty()) {
            section = g->title();
            collect(g->layout(), section, out);
            g->hide();
        } else
            addItem(out, section, label, w, wide);
        delete it;
    } else if (QLayout *l = it->layout()) {
        if (label.isEmpty()) {
            collect(l, section, out);
            delete l;
        } else {  // yan yana parçalardan oluşan alan
            auto *box = new QWidget;
            l->setContentsMargins(0, 0, 0, 0);
            box->setLayout(l);
            addItem(out, section, label, box, wide || box->findChild<QPushButton *>() != nullptr);
        }
    } else
        delete it;
}

void collect(QLayout *lay, QString &section, OpForm::Parts &out) {
    if (auto *f = qobject_cast<QFormLayout *>(lay)) {
        while (f->rowCount() > 0) {
            const QFormLayout::TakeRowResult r = f->takeRow(0);
            QString label;
            if (r.labelItem) {
                if (auto *l = qobject_cast<QLabel *>(r.labelItem->widget())) label = l->text(), l->hide(), l->deleteLater();
                delete r.labelItem;
            }
            collectItem(r.fieldItem, section, label.replace(QLatin1Char('\n'), QLatin1Char(' ')), false, out);
        }
    } else if (auto *g = qobject_cast<QGridLayout *>(lay)) {
        struct Pos {
            int r, c, cs;
            QLayoutItem *it;
        };
        std::vector<Pos> all;
        while (g->count() > 0) {
            int r, c, rs, cs;
            g->getItemPosition(0, &r, &c, &rs, &cs);
            all.push_back({r, c, cs, g->takeAt(0)});
        }
        std::stable_sort(all.begin(), all.end(), [](const Pos &a, const Pos &b) { return a.r != b.r ? a.r < b.r : a.c < b.c; });
        for (size_t i = 0; i < all.size(); ++i) {
            auto *l = qobject_cast<QLabel *>(all[i].it->widget());
            if (l && !l->property("fcPic").toBool() && all[i].cs == 1 && all[i].c % 2 == 0 && i + 1 < all.size() && all[i + 1].r == all[i].r && all[i + 1].c == all[i].c + 1) {
                const QString label = l->text();
                l->hide();
                l->deleteLater();
                delete all[i].it;
                ++i;
                collectItem(all[i].it, section, label, false, out);
            } else
                collectItem(all[i].it, section, QString(), all[i].cs >= 4, out);
        }
    } else
        while (lay->count() > 0) collectItem(lay->takeAt(0), section, QString(), true, out);
}
}  // namespace

OpForm::Parts OpForm::take(QWidget *content) {
    Parts p;
    QString section;
    if (content->layout()) collect(content->layout(), section, p);
    // Alanlar yeni sayfaya geçince boş kalan eski parça silinir
    for (Item &i : p.items) i.field->setParent(nullptr);
    if (p.picture) p.picture->setParent(nullptr);
    if (p.help) p.help->setParent(nullptr);
    delete content;
    return p;
}

OpForm::Parts OpForm::split(Parts &from, const QString &section) {
    Parts out;
    for (auto it = from.items.begin(); it != from.items.end();) {
        if (it->section == section && it->label != QStringLiteral("Terskesim Bul")) {
            Item i = *it;
            i.section.clear();
            out.items.push_back(i);
            it = from.items.erase(it);
        } else
            ++it;
    }
    return out;
}

OpForm::Cell OpForm::makeCell(Item &it) {
    QWidget *f = it.field;
    if (QComboBox *c = comboFromRadios(f)) c->setMinimumWidth(60);
    const QString text = sentenceCase(withUnit(it.label, f));
    if (auto *d = qobject_cast<QDoubleSpinBox *>(f)) {
        d->setMinimumWidth(80);
        if (d->specialValueText() == QStringLiteral(" ") && (it.label == QStringLiteral("XY Ofset") || it.label == QStringLiteral("Z Ofset")))
            d->setSpecialValueText(QStringLiteral("= ofset"));
    } else if (auto *c = qobject_cast<QComboBox *>(f)) {
        c->setMinimumWidth(80);
        c->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        c->setMinimumContentsLength(6);
    }
    auto *box = new QWidget;
    auto *h = new QHBoxLayout(box);
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(8);
    const bool sw = qobject_cast<QCheckBox *>(f);
    if (sw) makeSwitch(static_cast<QCheckBox *>(f));
    for (QCheckBox *k : f->findChildren<QCheckBox *>())
        if (k->text().isEmpty()) makeSwitch(k);
    if (!text.isEmpty()) {
        auto *l = new QLabel(text);
        l->setWordWrap(true);
        l->setBuddy(f);
        l->setToolTip(f->toolTip());
        if (sw) h->addWidget(l, 1);
        else {
            l->setFixedWidth(116);
            h->addWidget(l);
        }
        m_entries.push_back({text, f});
    }
    h->addWidget(f, sw ? 0 : 1);
    box->setMinimumHeight(32);
    if (it.hidden) f->hide();
    f->installEventFilter(this);
    return {box, f, it.wide};
}

void OpForm::place(Group &g) {
    while (g.grid->count() > 0) delete g.grid->takeAt(0);
    int r = 0, c = 0, shown = 0;
    for (Cell &cell : g.cells) {
        if (explicitlyHidden(cell.field)) {
            cell.box->hide();
            continue;
        }
        ++shown;
        if (cell.wide && c > 0) c = 0, ++r;
        g.grid->addWidget(cell.box, r, c, 1, cell.wide ? g.columns : 1);
        cell.box->show();
        if (cell.wide || ++c >= g.columns) c = 0, ++r;
    }
    // Boş kalan sütun da yerini korur: bütün gruplarda kutular aynı hizada ve genişlikte
    for (int k = 0; k < int(g.fillers.size()); ++k) g.grid->addWidget(g.fillers[size_t(k)], r + 1, k);
    if (g.title) g.title->setVisible(shown > 0);
}

bool OpForm::eventFilter(QObject *o, QEvent *e) {
    if ((e->type() == QEvent::ShowToParent || e->type() == QEvent::HideToParent) && !m_pending) {
        m_pending = true;
        QTimer::singleShot(0, this, [this] {
            for (Group &g : m_groups) place(g);
            m_pending = false;
        });
    }
    return QWidget::eventFilter(o, e);
}

OpForm::OpForm(Parts parts, bool mainPage, QWidget *parent) : QWidget(parent) {
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(8, 6, 8, 6);
    v->setSpacing(8);

    // ---- strateji kartları ----
    QWidget *cards = nullptr;
    for (auto it = parts.items.begin(); it != parts.items.end(); ++it) {
        if (it->label != QStringLiteral("Strateji")) continue;
        QComboBox *c = qobject_cast<QComboBox *>(it->field);
        QWidget *holder = nullptr;
        if (!c) c = comboFromRadios(it->field), holder = it->field;
        if (!c) break;
        cards = makeCards(c);
        if (cards) {
            if (holder) holder->setParent(cards), holder->hide();
            m_entries.push_back({QStringLiteral("Strateji"), cards});
            parts.items.erase(it);
        }
        break;
    }

    // ---- gruplar ----
    QStringList order;
    static const QStringList allowances = {QStringLiteral("Ofset"),   QStringLiteral("XY Ofset"),     QStringLiteral("Z Ofset"),       QStringLiteral("Z Ofseti"),
                                           QStringLiteral("X Ofset (çap)"), QStringLiteral("Sabit Ofset"), QStringLiteral("Terskesim Bul"), QStringLiteral("Bitirme Payı"),
                                           QStringLiteral("Yan Pay"), QStringLiteral("Taban Payı"),   QStringLiteral("Pay")};
    for (Item &i : parts.items) {
        if (i.section == QStringLiteral("İlerleme")) i.section = QStringLiteral("Kesme değerleri");
        if (mainPage && allowances.contains(i.label)) i.section = QStringLiteral("Paylar");
        else if (mainPage && i.section.isEmpty()) i.section = QStringLiteral("Yol");
        if (!order.contains(i.section)) order << i.section;
    }
    auto rank = [](const QString &s) { return s == QStringLiteral("Paylar") ? 1 : s == QStringLiteral("Kesme değerleri") ? 2 : 0; };
    std::stable_sort(order.begin(), order.end(), [&](const QString &a, const QString &b) { return rank(a) < rank(b); });

    auto addGroup = [&](const QString &title, std::vector<Item> items, int columns) {
        Group g;
        g.columns = columns;
        auto *w = new QWidget;
        auto *gv = new QVBoxLayout(w);
        gv->setContentsMargins(0, 0, 0, 0);
        gv->setSpacing(5);
        if (!title.isEmpty()) {
            auto *t = new QLabel(sentenceCase(title));
            t->setStyleSheet(QStringLiteral("font-family: '%1'; font-weight: bold; font-size: 15px;").arg(art::condensed()));
            gv->addWidget(t);
            g.title = t;
        }
        g.grid = new QGridLayout;
        g.grid->setHorizontalSpacing(24);
        g.grid->setVerticalSpacing(5);
        for (int c = 0; c < columns; ++c) {
            g.grid->setColumnStretch(c, 1);
            g.grid->setColumnMinimumWidth(c, 200);
        }
        gv->addLayout(g.grid);
        for (int c = 0; c < columns; ++c) {
            auto *f = new QWidget(w);
            f->setFixedHeight(0);
            g.fillers.push_back(f);
        }
        for (Item &i : items) {
            g.cells.push_back(makeCell(i));
            g.cells.back().box->setParent(w);
        }
        place(g);
        m_groups.push_back(g);
        return w;
    };

    // ---- üst sıra: kartlar (yoksa ilk alanlar) ve açıklama resmi ----
    if (parts.picture) {
        auto *top = new QHBoxLayout;
        top->setSpacing(14);
        if (parts.help) {
            parts.help->setParent(parts.picture);
            parts.help->move(parts.picture->width() - parts.help->width() - 5, 5);
            parts.help->show();
        }
        if (cards) top->addWidget(cards, 1, Qt::AlignTop);
        else {
            std::vector<Item> lead;
            if (!order.isEmpty()) {
                for (auto it = parts.items.begin(); it != parts.items.end() && lead.size() < 4;)
                    if (it->section == order.first() && !it->wide) lead.push_back(*it), it = parts.items.erase(it);
                    else ++it;
            }
            if (!lead.empty()) top->addWidget(addGroup(order.first(), lead, 1), 1, Qt::AlignTop);
            else top->addStretch(1);
        }
        top->addWidget(parts.picture, 0, Qt::AlignTop);
        v->addLayout(top);
    } else if (cards)
        v->addWidget(cards);

    for (int k = 0; k < order.size(); ++k) {
        std::vector<Item> items;
        for (const Item &i : parts.items)
            if (i.section == order[k]) items.push_back(i);
        const bool continued = k == 0 && parts.picture && !cards;  // başlığı üstte yazıldı
        if (!items.empty()) v->addWidget(addGroup(continued ? QString() : order[k], items, 2));
    }
    v->addStretch(1);
}

QWidget *OpForm::page(Parts parts, bool mainPage) {
    auto *sc = new QScrollArea;
    sc->setWidget(new OpForm(std::move(parts), mainPage));
    sc->setWidgetResizable(true);
    sc->setFrameShape(QFrame::NoFrame);
    sc->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    return sc;
}

QString sentenceCase(const QString &s) {
    static const QLocale tr(QLocale::Turkish, QLocale::Turkey);
    QStringList words = s.simplified().split(QLatin1Char(' '));
    for (int i = 1; i < words.size(); ++i) {
        const QString &w = words[i];
        if (w.isEmpty() || !w[0].isLetter() || w == tr.toUpper(w)) continue;
        words[i] = tr.toLower(w.left(1)) + w.mid(1);
    }
    return words.join(QLatin1Char(' '));
}

#include "DialogUndo.h"

#include <QAbstractButton>
#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDateTimeEdit>
#include <QDebug>
#include <QDialog>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QGroupBox>
#include <QKeyEvent>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPointer>
#include <QProgressDialog>
#include <QScrollArea>
#include <QScrollBar>
#include <QSlider>
#include <QSpinBox>
#include <QTabWidget>
#include <QTableWidget>
#include <QTextEdit>
#include <QTimer>
#include <QTreeWidget>

#include <algorithm>
#include <map>
#include <set>
#include <vector>

namespace dialogundo {
namespace {

constexpr size_t kLimit = 100;
constexpr int kMergeMs = 1000;  // aynı kutuda art arda yazılan / artan değer tek adımdır

// Tablo hücresindeki alanlar satır / sütunla anılır: tablo yeniden kurulunca kutunun kendisi değişir
struct Slot {
    QPointer<QWidget> w;       // hücre dışındaki alan ya da tablo
    int row = -1, col = -1, nth = 0;
    bool operator==(const Slot &o) const { return w == o.w && row == o.row && col == o.col && nth == o.nth; }
    QWidget *widget() const;
};

struct State {
    std::vector<std::pair<Slot, QVariant>> values;
    std::vector<QByteArray> keys;
    std::vector<std::shared_ptr<const void>> extras;
    bool sameAs(const State &o) const {
        if (keys != o.keys || values.size() != o.values.size()) return false;
        for (size_t i = 0; i < values.size(); ++i)
            if (!(values[i].first == o.values[i].first) || values[i].second != o.values[i].second) return false;
        return true;
    }
};

bool excluded(const QWidget *w) { return w->property("fcNoUndo").toBool() || w->property("fcKept").toBool() || w->inherits("Viewer"); }

QVariant itemState(Qt::ItemFlags f, const QVariant &check, const QString &text) {
    const bool box = (f & Qt::ItemIsUserCheckable) && check.isValid();  // Qt her hücreyi işaretlenebilir sayar; kutusu yoksa değildir
    if (!box && !(f & Qt::ItemIsEditable)) return {};                   // yalnız gösterilen hücre
    return QVariantList{box ? check : QVariant(), f & Qt::ItemIsEditable ? QVariant(text) : QVariant()};
}

void treeItems(QTreeWidgetItem *it, QList<QTreeWidgetItem *> &out) {
    for (int i = 0; i < it->childCount(); ++i) {
        out << it->child(i);
        treeItems(it->child(i), out);
    }
}

// Alanın değeri; alan değilse geçersiz
QVariant read(QWidget *w) {
    if (auto *s = qobject_cast<QSpinBox *>(w)) return s->isReadOnly() ? QVariant() : s->value();
    if (auto *s = qobject_cast<QDoubleSpinBox *>(w)) return s->isReadOnly() ? QVariant() : s->value();
    if (auto *s = qobject_cast<QDateTimeEdit *>(w)) return s->isReadOnly() ? QVariant() : s->dateTime();
    if (auto *c = qobject_cast<QComboBox *>(w)) return c->isEditable() ? QVariantList{c->currentIndex(), c->currentText()} : QVariantList{c->currentIndex()};
    if (auto *b = qobject_cast<QAbstractButton *>(w)) return b->isCheckable() ? b->isChecked() : QVariant();
    if (auto *g = qobject_cast<QGroupBox *>(w)) return g->isCheckable() ? g->isChecked() : QVariant();
    if (auto *e = qobject_cast<QLineEdit *>(w)) return e->isReadOnly() ? QVariant() : e->text();
    if (auto *e = qobject_cast<QPlainTextEdit *>(w)) return e->isReadOnly() ? QVariant() : e->toPlainText();
    if (auto *e = qobject_cast<QTextEdit *>(w)) return e->isReadOnly() ? QVariant() : e->toHtml();
    if (auto *s = qobject_cast<QSlider *>(w)) return s->value();
    if (auto *t = qobject_cast<QTableWidget *>(w)) {
        QVariantList v{t->rowCount(), t->columnCount()};
        const Qt::ItemFlags may = t->editTriggers() == QAbstractItemView::NoEditTriggers ? ~Qt::ItemFlags(Qt::ItemIsEditable) : ~Qt::ItemFlags();
        for (int r = 0; r < t->rowCount(); ++r)
            for (int c = 0; c < t->columnCount(); ++c) {
                const QTableWidgetItem *it = t->item(r, c);
                v << (it ? itemState(it->flags() & may, it->data(Qt::CheckStateRole), it->text()) : QVariant());
            }
        return v;
    }
    if (auto *l = qobject_cast<QListWidget *>(w)) {
        QVariantList v;
        const bool multi = l->selectionMode() == QAbstractItemView::MultiSelection || l->selectionMode() == QAbstractItemView::ExtendedSelection;
        for (int i = 0; i < l->count(); ++i) v << QVariant(QVariantList{itemState(l->item(i)->flags() & ~Qt::ItemIsEditable, l->item(i)->data(Qt::CheckStateRole), l->item(i)->text()), multi && l->item(i)->isSelected()});
        return v;
    }
    if (auto *t = qobject_cast<QTreeWidget *>(w)) {
        QVariantList v;
        QList<QTreeWidgetItem *> all;
        treeItems(t->invisibleRootItem(), all);
        for (QTreeWidgetItem *it : all)
            for (int c = 0; c < t->columnCount(); ++c) v << itemState(it->flags() & ~Qt::ItemIsEditable, it->data(c, Qt::CheckStateRole), QString());
        return v;
    }
    return {};
}

template <class Item>
void writeItem(Item *it, const QVariant &v) {
    const QVariantList s = v.toList();
    if (!it || s.size() != 2) return;
    if (s[0].isValid() && int(it->checkState()) != s[0].toInt()) it->setCheckState(Qt::CheckState(s[0].toInt()));
    if (s[1].isValid() && it->text() != s[1].toString()) it->setText(s[1].toString());
}

// Kullanıcı yapmış gibi yazar: pencerenin "tıklandı / düzenlendi" işlevleri de çalışır
void write(QWidget *w, const QVariant &v) {
    if (auto *s = qobject_cast<QSpinBox *>(w)) {
        s->setValue(v.toInt());
        emit s->editingFinished();
    } else if (auto *d = qobject_cast<QDoubleSpinBox *>(w)) {
        d->setValue(v.toDouble());
        emit d->editingFinished();
    } else if (auto *t = qobject_cast<QDateTimeEdit *>(w)) {
        t->setDateTime(v.toDateTime());
        emit t->editingFinished();
    } else if (auto *c = qobject_cast<QComboBox *>(w)) {
        const QVariantList l = v.toList();
        const int i = l.value(0).toInt();
        if (i < c->count()) c->setCurrentIndex(i);
        if (l.size() > 1 && c->currentText() != l[1].toString()) c->setEditText(l[1].toString());
        if (i >= 0 && i < c->count()) {
            emit c->activated(i);
            emit c->textActivated(c->itemText(i));
        }
    } else if (auto *b = qobject_cast<QAbstractButton *>(w)) {
        const bool on = v.toBool();
        const bool one = b->autoExclusive() || (b->group() && b->group()->exclusive());
        if (!on && one) return;  // seçenek grubunda asıl seçenek işaretlenince bu kendiliğinden kalkar
        if (b->isEnabled()) b->click();
        if (b->isChecked() != on) b->setChecked(on);
    } else if (auto *g = qobject_cast<QGroupBox *>(w)) {
        g->setChecked(v.toBool());
        emit g->clicked(v.toBool());
    } else if (auto *e = qobject_cast<QLineEdit *>(w)) {
        e->setText(v.toString());
        emit e->textEdited(v.toString());
        emit e->editingFinished();
    } else if (auto *p = qobject_cast<QPlainTextEdit *>(w)) {
        const int at = p->textCursor().position();
        p->setPlainText(v.toString());
        QTextCursor c = p->textCursor();
        c.setPosition(std::min(at, int(p->document()->characterCount()) - 1));
        p->setTextCursor(c);
    } else if (auto *h = qobject_cast<QTextEdit *>(w)) h->setHtml(v.toString());
    else if (auto *sl = qobject_cast<QSlider *>(w)) sl->setValue(v.toInt());
    else if (auto *tw = qobject_cast<QTableWidget *>(w)) {
        const QVariantList l = v.toList();
        if (l.value(0).toInt() != tw->rowCount() || l.value(1).toInt() != tw->columnCount()) return;  // satırları pencere kurar (keep)
        for (int r = 0; r < tw->rowCount(); ++r)
            for (int c = 0; c < tw->columnCount(); ++c) writeItem(tw->item(r, c), l.value(2 + r * tw->columnCount() + c));
    } else if (auto *lw = qobject_cast<QListWidget *>(w)) {
        const QVariantList l = v.toList();
        if (l.size() != lw->count()) return;
        for (int i = 0; i < lw->count(); ++i) {
            writeItem(lw->item(i), l[i].toList().value(0));
            if (lw->item(i)->isSelected() != l[i].toList().value(1).toBool() && lw->selectionMode() != QAbstractItemView::SingleSelection) lw->item(i)->setSelected(l[i].toList().value(1).toBool());
        }
    } else if (auto *tr = qobject_cast<QTreeWidget *>(w)) {
        const QVariantList l = v.toList();
        QList<QTreeWidgetItem *> all;
        treeItems(tr->invisibleRootItem(), all);
        if (l.size() != all.size() * tr->columnCount()) return;
        for (int i = 0; i < all.size(); ++i)
            for (int c = 0; c < tr->columnCount(); ++c)
                if (const QVariant s = l[i * tr->columnCount() + c].toList().value(0); s.isValid() && int(all[i]->checkState(c)) != s.toInt()) all[i]->setCheckState(c, Qt::CheckState(s.toInt()));
    }
}

// w'nin altındaki alanlar (w dahil). Kutunun iç parçaları (yazı alanı, liste) ayrıca sayılmaz
void fields(QWidget *w, QWidget *window, std::vector<QWidget *> &out) {
    if (excluded(w) || w->property("fcOnlyKept").toBool() || (w != window && w->isWindow())) return;
    if (w != window && read(w).isValid()) out.push_back(w);
    if (qobject_cast<QAbstractSpinBox *>(w) || qobject_cast<QComboBox *>(w) || qobject_cast<QAbstractItemView *>(w) || qobject_cast<QLineEdit *>(w)) return;
    for (QObject *c : w->children())
        if (c->isWidgetType()) fields(static_cast<QWidget *>(c), window, out);
}

std::vector<QWidget *> cellFields(QTableWidget *t, int r, int c) {
    std::vector<QWidget *> f;
    if (QWidget *cell = t->cellWidget(r, c)) fields(cell, t->window(), f);
    return f;
}

QWidget *Slot::widget() const {
    if (!w || row < 0) return w;
    auto *t = qobject_cast<QTableWidget *>(w.data());
    if (!t || row >= t->rowCount() || col >= t->columnCount()) return nullptr;
    const std::vector<QWidget *> f = cellFields(t, row, col);
    return nth < int(f.size()) ? f[size_t(nth)] : nullptr;
}

class Tracker : public QObject {
public:
    explicit Tracker(QDialog *d) : QObject(d), m_d(d) {
        m_timer.setSingleShot(true);
        connect(&m_timer, &QTimer::timeout, this, [this] {
            const QWidget *modal = QApplication::activeModalWidget();
            if (QApplication::activePopupWidget() || QApplication::mouseButtons() != Qt::NoButton || (modal && modal != m_d && m_d->isAncestorOf(modal->parentWidget() ? modal->parentWidget() : modal)))
                return m_timer.start(250);
            settle();
        });
        // İlk hal: pencere ekrana gelip alanlarını doldurduktan sonra
        m_timer.start(0);
    }

    void touch() { m_timer.start(120); }
    bool ready() const { return m_ready; }
    std::vector<Extra> extras;

    State capture() const {
        State s;
        for (const Extra &e : extras) s.keys.push_back(e.key());  // önce: bekleyen hesabı bitiren pencere alanlarını yeniler
        std::vector<QWidget *> all;
        fields(m_d, m_d, all);
        // Sekme değişince Qt çocuk sırasını değiştirir: alanlar ilk görüldükleri sırada tutulur
        for (QWidget *w : all) m_order.emplace(w, m_order.size());
        std::sort(all.begin(), all.end(), [this](QWidget *a, QWidget *b) { return m_order.at(a) < m_order.at(b); });
        for (QWidget *w : all) {
            s.values.push_back({Slot{w}, read(w)});
            if (auto *t = qobject_cast<QTableWidget *>(w))
                for (int r = 0; r < t->rowCount(); ++r)
                    for (int c = 0; c < t->columnCount(); ++c) {
                        const std::vector<QWidget *> f = cellFields(t, r, c);
                        for (size_t n = 0; n < f.size(); ++n) s.values.push_back({Slot{t, r, c, int(n)}, read(f[n])});
                    }
        }
        for (size_t i = 0; i < extras.size(); ++i)  // değişmeyen kopya paylaşılır
            s.extras.push_back(i < m_base.keys.size() && m_base.keys[i] == s.keys[i] ? m_base.extras[i] : extras[i].get());
        return s;
    }

    void settle() {
        m_timer.stop();
        if (m_busy) return;
        State now = capture();
        if (!m_ready || now.sameAs(m_base)) {
            m_base = std::move(now);
            m_ready = true;
            return;
        }
        const QWidget *one = onlyChange(m_base, now);
        const qint64 t = QDateTime::currentMSecsSinceEpoch();
        const bool merge = one && one == m_last && !m_undo.empty() && t - m_at < kMergeMs;
        m_last = typed(one) ? one : nullptr;
        m_at = t;
        if (!merge) {
            m_undo.push_back(std::move(m_base));
            if (m_undo.size() > kLimit) m_undo.erase(m_undo.begin());
        }
        m_redo.clear();
        m_base = std::move(now);
    }

    bool step(bool back) {
        if (m_busy) return true;
        settle();
        auto &from = back ? m_undo : m_redo, &to = back ? m_redo : m_undo;
        if (from.empty()) return false;
        const State target = std::move(from.back());
        from.pop_back();
        const State old = m_base;
        restore(target);
        to.push_back(old);
        m_base = capture();
        m_last = nullptr;
        reveal(old, m_base);
        return true;
    }
    bool canUndo() const { return !m_undo.empty(); }

private:
    static bool typed(const QWidget *w) {
        return qobject_cast<const QAbstractSpinBox *>(w) || qobject_cast<const QLineEdit *>(w) || qobject_cast<const QPlainTextEdit *>(w) || qobject_cast<const QTextEdit *>(w) || qobject_cast<const QSlider *>(w);
    }

    static const QWidget *onlyChange(const State &a, const State &b) {
        if (a.values.size() != b.values.size()) return nullptr;
        const QWidget *w = nullptr;
        for (size_t i = 0; i < a.values.size(); ++i) {
            if (!(a.values[i].first == b.values[i].first)) return nullptr;
            if (a.values[i].second == b.values[i].second) continue;
            if (w) return nullptr;
            w = b.values[i].first.widget();
        }
        return w ? w : QApplication::focusWidget();  // yalnız keep() ile izlenen değişti: yazılan kutu
    }

    void restoreExtras(const State &s) {
        for (size_t i = 0; i < extras.size() && i < s.extras.size(); ++i)
            if (extras[i].key() != s.keys[i]) extras[i].set(s.extras[i].get());
    }

    // Bir alan başka alanları da değiştirebilir (tip, birim): durum oturana kadar yeniden yazılır
    void restore(const State &s) {
        m_busy = true;
        const QPointer<QDialog> alive = m_d;
        // Pencerelerde "seçili kutu elle değişti" kuralları var (yanındaki onay kutusunu ayarlar): geri alırken kutu seçili olmasın
        const QPointer<QWidget> focus = m_d->focusWidget();
        if (focus) focus->clearFocus();
        for (int pass = 0; pass < 6; ++pass) {
            restoreExtras(s);
            bool changed = false;
            for (const auto &[slot, v] : s.values) {
                QWidget *w = slot.widget();
                if (!w || read(w) == v) continue;
                const QSignalBlocker quiet(pass == 5 ? w : nullptr);  // birbirini değiştiren alanlar: son sözü kayıt söyler
                write(w, v);
                changed = true;
                if (!alive) return;
            }
            if (!changed) break;
        }
        restoreExtras(s);
        if (focus && focus->isVisible() && focus->isEnabled()) focus->setFocus(Qt::OtherFocusReason);
        m_busy = false;
    }

    // Değişen alan başka sekmedeyse o sekme öne gelir, alan seçilir
    void reveal(const State &a, const State &b) {
        QWidget *w = nullptr;
        for (size_t i = 0; i < b.values.size() && !w; ++i)
            if (i >= a.values.size() || !(a.values[i].first == b.values[i].first) || a.values[i].second != b.values[i].second) {
                w = b.values[i].first.widget();
                if (auto *btn = qobject_cast<QAbstractButton *>(w); btn && !btn->isChecked() && btn->autoExclusive()) w = nullptr;
            }
        if (!w) return;
        for (QWidget *c = w, *p = w->parentWidget(); p && p != m_d; c = p, p = p->parentWidget()) {
            if (auto *area = qobject_cast<QScrollArea *>(p)) area->ensureWidgetVisible(w);
            auto *tabs = qobject_cast<QTabWidget *>(p->parentWidget());
            if (tabs && tabs->indexOf(c) >= 0) tabs->setCurrentWidget(c);
        }
        if (w->isVisible() && w->isEnabled() && w->focusPolicy() != Qt::NoFocus) w->setFocus(Qt::OtherFocusReason);
    }

    QDialog *m_d;
    QTimer m_timer;
    State m_base;
    std::vector<State> m_undo, m_redo;
    const QWidget *m_last = nullptr;
    qint64 m_at = 0;
    bool m_ready = false, m_busy = false;
    mutable std::map<const QWidget *, size_t> m_order;
};

// İzlenmeyen yazı kutusu (arama, NC düzenleyici): kendi geri alı çalışır
bool ownText(const QWidget *w) {
    const bool text = qobject_cast<const QLineEdit *>(w) || qobject_cast<const QAbstractSpinBox *>(w) || qobject_cast<const QPlainTextEdit *>(w) || qobject_cast<const QTextEdit *>(w);
    if (!text) return false;
    for (const QWidget *p = w; p; p = p->parentWidget()) {
        if (p->property("fcKept").toBool()) return false;
        if (p->property("fcNoUndo").toBool() || p->property("fcOnlyKept").toBool()) return true;
        if (p->isWindow()) break;
    }
    return false;
}

bool fits(const QDialog *d) {
    return !excluded(d) && !qobject_cast<const QMessageBox *>(d) && !qobject_cast<const QFileDialog *>(d) && !qobject_cast<const QProgressDialog *>(d);
}

Tracker *trackerOf(QDialog *d, bool create) {
    for (QObject *c : d->children())
        if (auto *t = dynamic_cast<Tracker *>(c)) return t;
    return create && fits(d) ? new Tracker(d) : nullptr;
}

class Watch : public QObject {
public:
    using QObject::QObject;

protected:
    bool eventFilter(QObject *o, QEvent *e) override {
        switch (e->type()) {
        case QEvent::Show:
            if (auto *d = qobject_cast<QDialog *>(o); d && d->isWindow()) trackerOf(d, true);
            break;
        case QEvent::MouseButtonRelease:
        case QEvent::KeyRelease:
        case QEvent::Wheel:
        case QEvent::Drop:
            for (QWidget *w : QApplication::topLevelWidgets())
                if (auto *d = qobject_cast<QDialog *>(w); d && d->isVisible())
                    if (Tracker *t = trackerOf(d, false)) t->touch();
            break;
        case QEvent::ShortcutOverride:
        case QEvent::KeyPress: {
            const Key k = keyOf(static_cast<QKeyEvent *>(e));
            auto *w = k == Key::None ? nullptr : qobject_cast<QWidget *>(o);
            auto *d = w ? qobject_cast<QDialog *>(w->window()) : nullptr;
            if (!d) break;
            if (ownText(w)) return false;
            Tracker *t = trackerOf(d, false);
            if (!t) break;
            e->accept();
            if (e->type() == QEvent::KeyPress) t->step(k == Key::Undo);
            return true;
        }
        default: break;
        }
        return false;
    }
};

}  // namespace

Key keyOf(const QKeyEvent *e) {
    const auto m = e->modifiers() & ~Qt::KeypadModifier;
    if (e->key() == Qt::Key_Z && m == Qt::ControlModifier) return Key::Undo;
    if ((e->key() == Qt::Key_Y && m == Qt::ControlModifier) || (e->key() == Qt::Key_Z && m == (Qt::ControlModifier | Qt::ShiftModifier))) return Key::Redo;
    return Key::None;
}

void install() {
    static Watch *w = nullptr;
    if (w) return;
    w = new Watch(qApp);
    qApp->installEventFilter(w);
}

bool undo(QDialog *d) {
    Tracker *t = trackerOf(d, true);
    return t && t->step(true);
}

bool redo(QDialog *d) {
    Tracker *t = trackerOf(d, true);
    return t && t->step(false);
}

bool canUndo(QDialog *d) {
    Tracker *t = trackerOf(d, false);
    return t && t->canUndo();
}

void settle(QDialog *d) {
    if (Tracker *t = trackerOf(d, true)) t->settle();
}

void addExtra(QDialog *d, Extra e) {
    if (Tracker *t = trackerOf(d, true)) t->extras.push_back(std::move(e));
}

// ============================================================================
// Sınama
// ============================================================================
namespace {

// Kullanıcının yapabileceği bir değişiklik; yapılamıyorsa false
bool change(QWidget *w) {
    if (!w->isEnabled()) return false;
    // Farede olduğu gibi seçim değiştirilen alana geçer
    if (QWidget *f = QApplication::focusWidget(); f && f != w) f->clearFocus();
    if (w->isVisible() && w->focusPolicy() != Qt::NoFocus) w->setFocus(Qt::MouseFocusReason);
    const QVariant old = read(w);
    if (auto *s = qobject_cast<QSpinBox *>(w)) s->setValue(s->value() < s->maximum() ? s->value() + 1 : s->value() - 1);
    else if (auto *d = qobject_cast<QDoubleSpinBox *>(w)) d->setValue(d->value() + d->singleStep() <= d->maximum() ? d->value() + d->singleStep() : d->value() - d->singleStep());
    else if (auto *c = qobject_cast<QComboBox *>(w)) {
        if (c->count() < 2) return false;
        const int i = c->currentIndex() == 0 ? 1 : 0;
        c->setCurrentIndex(i);
        emit c->activated(i);
    } else if (auto *b = qobject_cast<QAbstractButton *>(w)) b->click();
    else if (auto *e = qobject_cast<QLineEdit *>(w)) {
        e->setText(e->text() + QStringLiteral("7"));
        emit e->textEdited(e->text());
        emit e->editingFinished();
    } else if (auto *p = qobject_cast<QPlainTextEdit *>(w)) p->appendPlainText(QStringLiteral("(SINAMA)"));
    else if (auto *t = qobject_cast<QTableWidget *>(w)) {
        for (int r = 0; r < t->rowCount() && read(w) == old; ++r)
            for (int k = 0; k < t->columnCount() && read(w) == old; ++k)
                if (QTableWidgetItem *it = t->item(r, k)) {
                    if (it->flags() & Qt::ItemIsUserCheckable && it->data(Qt::CheckStateRole).isValid()) it->setCheckState(it->checkState() == Qt::Checked ? Qt::Unchecked : Qt::Checked);
                    else if (it->flags() & Qt::ItemIsEditable && t->editTriggers() != QAbstractItemView::NoEditTriggers) it->setText(QStringLiteral("7"));
                }
    } else if (auto *l = qobject_cast<QListWidget *>(w)) {
        if (l->count() && l->item(0)->flags() & Qt::ItemIsUserCheckable && l->item(0)->data(Qt::CheckStateRole).isValid()) l->item(0)->setCheckState(l->item(0)->checkState() == Qt::Checked ? Qt::Unchecked : Qt::Checked);
    } else return false;
    return read(w) != old;
}

void press(QWidget *w, int key) {
    for (QEvent::Type t : {QEvent::ShortcutOverride, QEvent::KeyPress, QEvent::KeyRelease}) {
        QKeyEvent e(t, key, Qt::ControlModifier);
        QApplication::sendEvent(w, &e);
    }
}

QString nameOf(QWidget *w) {
    QString n = QString::fromLatin1(w->metaObject()->className());
    if (auto *b = qobject_cast<QAbstractButton *>(w)) n += QStringLiteral(" \"%1\"").arg(b->text());
    if (!w->objectName().isEmpty()) n += QStringLiteral(" #") + w->objectName();
    if (!w->toolTip().isEmpty()) n += QStringLiteral(" [%1]").arg(w->toolTip().left(40));
    return n;
}

QString difference(const State &a, const State &b) {
    if (a.keys != b.keys) return QStringLiteral("alanlarda görünmeyen ayar");
    if (a.values.size() != b.values.size()) return QStringLiteral("alan sayısı");
    for (size_t i = 0; i < a.values.size(); ++i)
        if (a.values[i].second != b.values[i].second) return QStringLiteral("%1: %2 -> %3").arg(a.values[i].first.widget() ? nameOf(a.values[i].first.widget()) : QStringLiteral("?"),
                                                                                                   QDebug::toString(a.values[i].second).left(80), QDebug::toString(b.values[i].second).left(80));
    return QStringLiteral("alan");
}

}  // namespace

QStringList check(QDialog *d) {
    QStringList out;
    Tracker *t = fits(d) ? trackerOf(d, true) : nullptr;
    if (!t) return out;
    t->settle();
    const State first = t->capture();
    static std::set<QString> seen;  // aynı pencere başka işlemle yeniden açılınca bir kez yeter
    if (!seen.insert(QString::fromLatin1(d->metaObject()->className()) + d->windowTitle() + QString::number(first.values.size())).second) return out;
    int done = 0;
    for (size_t i = 0; i < first.values.size(); ++i) {
        QWidget *w = first.values[i].first.widget();
        if (!w) continue;
        const QString name = d->windowTitle() + QStringLiteral(": ") + nameOf(w);
        const State before = t->capture();
        if (!change(w)) continue;
        t->settle();
        const State after = t->capture();
        if (after.sameAs(before)) continue;
        ++done;
        w = first.values[i].first.widget();
        if (!w) w = d;
        press(w, Qt::Key_Z);
        if (const State s = t->capture(); !s.sameAs(before)) out << QStringLiteral("geri al %1 / %2").arg(name, difference(before, s));
        w = first.values[i].first.widget();
        press(w ? w : d, Qt::Key_Y);
        if (const State s = t->capture(); !s.sameAs(after)) out << QStringLiteral("yinele %1 / %2").arg(name, difference(after, s));
        w = first.values[i].first.widget();
        press(w ? w : d, Qt::Key_Z);
    }
    if (!t->capture().sameAs(first)) out << QStringLiteral("geri al %1: ilk hale dönülmedi, %2").arg(d->windowTitle(), difference(first, t->capture()));
    if (qEnvironmentVariableIsSet("FURCAM_UNDOLOG")) fprintf(stderr, "GERIAL %s: %d alan, %d hata\n", qPrintable(d->windowTitle()), done, int(out.size()));
    return out;
}

QStringList checkAction(QDialog *d, const QString &what, const std::function<void()> &act) {
    Tracker *t = trackerOf(d, true);
    if (!t) return {what + QStringLiteral(": pencere izlenmiyor")};
    QStringList out;
    const QString name = d->windowTitle() + QStringLiteral(": ") + what;
    t->settle();
    const State before = t->capture();
    act();
    t->settle();
    const State after = t->capture();
    if (after.sameAs(before)) return {name + QStringLiteral(": bir şey değişmedi")};
    press(d, Qt::Key_Z);
    if (const State s = t->capture(); !s.sameAs(before)) out << QStringLiteral("geri al %1 / %2").arg(name, difference(before, s));
    press(d, Qt::Key_Y);
    if (const State s = t->capture(); !s.sameAs(after)) out << QStringLiteral("yinele %1 / %2").arg(name, difference(after, s));
    press(d, Qt::Key_Z);
    if (qEnvironmentVariableIsSet("FURCAM_UNDOLOG")) fprintf(stderr, "GERIAL %s: iş, %d hata\n", qPrintable(name), int(out.size()));
    return out;
}

}  // namespace dialogundo

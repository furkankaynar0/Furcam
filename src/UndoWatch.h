#pragma once
// Geri al: kullanıcının fare / klavye işlerinden sonra "bir şey değişti mi" denetimini başlatır. Değişiklik yapan her
// yere kayıt satırı koymak yerine iş, olaydan sonra önceki haliyle karşılaştırılır; hiçbir ayar unutulmaz.
#include "DialogUndo.h"

#include <QAbstractSpinBox>
#include <QApplication>
#include <QEvent>
#include <QKeyEvent>
#include <QLineEdit>
#include <QTimer>
#include <functional>

class UndoWatch : public QObject {
public:
    // settle: durağan anda çağrılır. ready: false iken (hesap, açık pencere) beklenir
    UndoWatch(QObject *parent, std::function<void()> settle, std::function<bool()> ready = {}) : QObject(parent), m_settle(std::move(settle)), m_ready(std::move(ready)) {
        m_timer.setSingleShot(true);
        connect(&m_timer, &QTimer::timeout, this, [this] {
            if (QApplication::activeModalWidget() || QApplication::activePopupWidget() || QApplication::mouseButtons() != Qt::NoButton || (m_ready && !m_ready())) return m_timer.start(250);
            m_pending = false;
            m_settle();
        });
        qApp->installEventFilter(this);
    }
    bool pending() const { return m_pending; }
    void touch(int ms = 150) {
        m_pending = true;
        m_timer.start(ms);
    }
    void done() {
        m_pending = false;
        m_timer.stop();
    }

protected:
    bool eventFilter(QObject *o, QEvent *e) override {
        switch (e->type()) {
        case QEvent::MouseButtonRelease:
        case QEvent::KeyRelease:
        case QEvent::Wheel:
        case QEvent::Drop: touch(); break;
        case QEvent::ShortcutOverride:
            // Sayı kutusu odaktayken Ctrl+Z kutunun yazısını değil, programdaki son işi geri alır
            if (auto *k = static_cast<QKeyEvent *>(e); dialogundo::keyOf(k) != dialogundo::Key::None && !QApplication::activeModalWidget() && ours(o)) {
                e->ignore();
                return true;
            }
            break;
        default: break;
        }
        return false;
    }

private:
    // Odak sayı kutusunun kendisinde de içindeki yazı alanında da olabilir
    bool ours(QObject *o) const {
        if (!qobject_cast<QLineEdit *>(o) && !qobject_cast<QAbstractSpinBox *>(o)) return false;
        const QWidget *w = static_cast<QWidget *>(o)->window();
        return w == parent() || w->inherits("QDockWidget");
    }
    std::function<void()> m_settle;
    std::function<bool()> m_ready;
    QTimer m_timer;
    bool m_pending = false;
};

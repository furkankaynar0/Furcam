#pragma once
#include <QFrame>

class QDoubleSpinBox;
class QLabel;
class QPushButton;
class QToolButton;

// 3B ekranın altında, yüzey seçerken açılan çubuk: işlenecek / korunacak yüzeyler, bitirme ekle
class FaceBar : public QFrame {
    Q_OBJECT
public:
    explicit FaceBar(QWidget *view);
    void open(double guardClear, bool editing);  // editing: var olan işlemin yüzeyleri değişiyor
    void setCounts(int work, int guard);
    bool guardMode() const;
    void setGuardMode(bool on);
    double guardClear() const;
    QPushButton *addButton() const { return m_add; }

signals:
    void tangentsAsked();
    void clearAsked();
    void accepted();  // Bitirme ekle / Uygula
    void cancelled();

protected:
    bool eventFilter(QObject *o, QEvent *e) override;

private:
    void place();
    QLabel *m_title = nullptr;
    QToolButton *m_work = nullptr, *m_guard = nullptr;
    QLabel *m_clearLabel = nullptr;
    QDoubleSpinBox *m_clear = nullptr;
    QPushButton *m_tangent = nullptr, *m_erase = nullptr, *m_add = nullptr, *m_cancel = nullptr;
    bool m_editing = false;
};

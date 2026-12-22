#pragma once
// 3B ekranın sol altında duran küçük bilgi kartı: seçili işlemin adı, birkaç değeri ve düğmeleri.
#include <QFrame>
#include <QList>
#include <QPair>
#include <QString>

class QHBoxLayout;
class QLabel;
class QPushButton;

class ViewCard : public QFrame {
    Q_OBJECT
public:
    explicit ViewCard(QWidget *view);  // view: üstünde duracağı görünüm
    // values: {ad, değer}; warning doluysa uyarı simgesi ve ipucu gösterilir
    void show(const QString &title, const QList<QPair<QString, QString>> &values, const QString &warning = QString());
    QPushButton *primary() const { return m_primary; }
    QPushButton *secondary() const { return m_secondary; }

protected:
    bool eventFilter(QObject *o, QEvent *e) override;

private:
    void place();
    QLabel *m_title = nullptr, *m_values = nullptr, *m_warn = nullptr;
    QPushButton *m_primary = nullptr, *m_secondary = nullptr;
};

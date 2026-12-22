#pragma once
#include <QDialog>
#include <QPixmap>
#include <QString>
#include <map>

class QLabel;
class QLineEdit;
class QPushButton;

// Takım deposundan seçilen takıma programdaki T numarasını verme penceresi (Freze ve Torna ortak).
// Depodaki takımın numarası yoktur; numarayı kullanıcı burada yazar. Kutu boş açılır.
class ToolNumberDialog : public QDialog {
    Q_OBJECT
public:
    // used: programdaki takımlar (T -> ad). places: magazin / taret yeri sayısı (üstü yalnız uyarı verir)
    ToolNumberDialog(const QPixmap &picture, const QString &name, const QString &info, const std::map<int, QString> &used, int places,
                     const QString &placeName, QWidget *parent = nullptr);
    int number() const;
    void setNumber(int n);

private:
    void updateState();
    std::map<int, QString> m_used;
    int m_places;
    QString m_placeName;
    QLineEdit *m_edit = nullptr;
    QLabel *m_note = nullptr;
    QPushButton *m_ok = nullptr;
};

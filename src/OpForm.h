#pragma once
#include <QList>
#include <QWidget>
#include <vector>

class QComboBox;
class QGridLayout;
class QLayout;

// Strateji penceresindeki bir bölümün sayfası: resimli strateji kartları ve açıklama resmi üstte, altında başlıklı gruplar
// (Yol, Paylar, Kesme değerleri...) iki sütunda. Alanlar eski form düzeninden alınır; alan nesneleri değişmez, yalnız yerleri değişir.
// Onay kutusu açma kapama düğmesine, seçenek düğmeleri açılır listeye, "Strateji" listesi resimli kartlara dönüşür.
// Kod bir alanı gizlerse satırlar kendiliğinden toplanır.
class OpForm : public QWidget {
    Q_OBJECT
public:
    struct Item {
        QString section, label;
        QWidget *field = nullptr;
        bool hidden = false, wide = false;
    };
    struct Parts {
        std::vector<Item> items;
        QWidget *picture = nullptr;  // "fcPic" özellikli parça
        QWidget *help = nullptr;     // "fcHelp" özellikli parça
    };
    // Parçanın düzenini boşaltır ve alanlarını sırasıyla verir. Ara başlıklar "fcSection" özelliğinden okunur.
    static Parts take(QWidget *content);
    // Verilen ara başlığın altındaki alanları ayırır
    static Parts split(Parts &from, const QString &section);

    // mainPage: ilk sayfa (gruplar Yol / Paylar / Kesme değerleri diye ayrılır)
    OpForm(Parts parts, bool mainPage, QWidget *parent = nullptr);
    // Kaydırılabilir sayfa olarak
    static QWidget *page(Parts parts, bool mainPage);

    struct Entry {
        QString label;
        QWidget *field;
    };
    const QList<Entry> &entries() const { return m_entries; }  // ayar arama

protected:
    bool eventFilter(QObject *o, QEvent *e) override;

private:
    struct Cell {
        QWidget *box, *field;
        bool wide;
    };
    struct Group {
        QWidget *title = nullptr;
        std::vector<QWidget *> fillers;
        QGridLayout *grid = nullptr;
        int columns = 2;
        std::vector<Cell> cells;
    };
    Cell makeCell(Item &it);
    void place(Group &g);
    std::vector<Group> m_groups;
    QList<Entry> m_entries;
    bool m_pending = false;
};

// "Ön Yüzey Profili" -> "Ön yüzey profili" (kısaltmalar aynen kalır)
QString sentenceCase(const QString &s);

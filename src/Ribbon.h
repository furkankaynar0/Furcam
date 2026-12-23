#pragma once
// FurCam üst alanı. İki satır:
//  1) Üst çubuk: logo, program adı, Dosya menüsü, dosya adı; ortada iş adımları (Parça, Unsurlar, İşleme, ...); sağda hızlı düğmeler ve komut arama
//  2) Bant: seçili adımın komutları. İşleme adımında resimli strateji kartları (solda kategori düğmeleri, sağda ana komutlar)
#include <QColor>
#include <QIcon>
#include <QList>
#include <QString>
#include <QWidget>

class QAction;
class QButtonGroup;
class QGridLayout;
class QHBoxLayout;
class QLabel;
class QLineEdit;
class QMenu;
class QStackedWidget;
class QStandardItemModel;
class QToolBar;
class QToolButton;
class QVBoxLayout;
class StepButton;

// Arayüz renkleri (temaya göre değişir). Varsayılanlar açık tema.
struct RibbonColors {
    QColor bar{0xFBFCFD}, page{0xFBFCFD}, bg{0xEDF1F4}, field{0xFFFFFF}, border{0xD3DCE2};
    QColor text{0x15242F}, dim{0x526472}, disabled{0x9AA8B2};
    QColor accent{0xC4500C}, accentBright{0xF0641E}, accentSoft{0xFBE9DF}, accentOn{0xFFFFFF};
    QColor sel{0x15242F}, selText{0xFFFFFF};         // seçili adım / sekme
    QColor head{0x15242F}, headBack{0x51636F};       // pencere başlığı: öndeki, arkadaki
    QColor card1{0xF3F6F8}, card2{0xDDE5EA};         // kart zemini
    QColor ok{0x1B7F4B}, warn{0xB45F06};
};
// Stil metnindeki @ad yer tutucularını renklerle doldurur
QString ribbonFill(QString style, const RibbonColors &c);

class RibbonGroup : public QWidget {
    Q_OBJECT
public:
    struct Entry {
        QAction *action = nullptr;
        QMenu *menu = nullptr;
    };
    RibbonGroup(const QString &title, QWidget *parent = nullptr);
    // Büyük düğme. label boşsa eylemin yazısı kullanılır; "\n" ile iki satıra bölünebilir.
    QToolButton *addLarge(QAction *a, const QString &label = QString(), QMenu *menu = nullptr);
    // Küçük düğme (simge + yazı); üçü bir sütun oluşturur.
    QToolButton *addSmall(QAction *a, QMenu *menu = nullptr);
    // Resimli strateji kartı
    QToolButton *addCard(QAction *a, const QString &label = QString(), QMenu *menu = nullptr);
    void addSeparator();                       // düğme kümeleri arasında ince çizgi
    void setSmallRows(int n) { m_smallRows = n; }   // küçük düğmeler sütunda kaçar (2 ya da 3)
    void setCardWidth(int w) { m_cardWidth = w; }
    QString title() const { return m_title; }
    const QList<Entry> &entries() const { return m_entries; }

private:
    QToolButton *make(QAction *a, const QString &objectName, const QString &label, QMenu *menu);
    QString m_title;
    QHBoxLayout *m_row = nullptr;
    QVBoxLayout *m_smallCol = nullptr;
    int m_smallCount = 0, m_smallRows = 3, m_cardWidth = 112;
    QList<Entry> m_entries;
};

class RibbonPage : public QWidget {
    Q_OBJECT
public:
    explicit RibbonPage(QWidget *parent = nullptr);
    RibbonGroup *addGroup(const QString &title);
    // Kategori: soldaki düğmeye basınca kartları görünür
    RibbonGroup *addTab(const QString &title);
    void setTabColumns(int n) { m_tabCols = n; }   // kategori düğmeleri yan yana kaç tane
    // Sağdaki ana komut düğmesi (ikisi bir sütun). big: tek başına büyük turuncu düğme
    void addSide(QAction *a, const QString &label = QString(), bool big = false);
    int currentTab() const;
    void setCurrentTab(int i);
    int tabCount() const { return int(m_tabGroups.size()); }
    const QList<RibbonGroup *> &groups() const { return m_groups; }

private:
    QHBoxLayout *m_lay = nullptr, *m_groupRow = nullptr;
    QGridLayout *m_cats = nullptr, *m_side = nullptr;
    QButtonGroup *m_catButtons = nullptr;
    QStackedWidget *m_tabStack = nullptr;
    QList<RibbonGroup *> m_groups, m_tabGroups;
    int m_sideCount = 0, m_tabCols = 3;
};

class Ribbon : public QWidget {
    Q_OBJECT
public:
    explicit Ribbon(QWidget *parent = nullptr);
    void setModuleName(const QString &name);  // "Freze", "Torna", "Tel Erozyon"
    void setFileName(const QString &name);
    QToolBar *quickAccess() const { return m_quick; }
    // İlk sayfa "Dosya" menüsüdür; sonrakiler numaralı adım olur
    RibbonPage *addPage(const QString &title);
    // İş adımlarından ayrı bölüm: düğmesi adımların solunda, numarasız
    RibbonPage *addModePage(const QString &title, const QIcon &icon, const QString &tip);
    RibbonPage *page(int i) const;
    int pageCount() const;
    int currentPage() const;
    void setCurrentPage(int i);
    void setStepDone(int page, bool done);  // adımın numarası yerine onay işareti
    void setColors(const RibbonColors &c);

signals:
    void pageChanged(int index);
    void stepClicked(int index);  // kullanıcı adıma bastı (pageChanged'den sonra)

protected:
    void resizeEvent(QResizeEvent *e) override;

private:
    void fillFileMenu();
    void collectCommands();
    QLabel *m_logo = nullptr, *m_module = nullptr, *m_file = nullptr;
    QToolButton *m_fileBtn = nullptr;
    QMenu *m_fileMenu = nullptr;
    QWidget *m_steps = nullptr;
    QHBoxLayout *m_stepRow = nullptr;
    QList<StepButton *> m_stepButtons;
    QHBoxLayout *m_topRow = nullptr;
    QToolButton *m_mode = nullptr;
    int m_modePage = -1;
    QToolBar *m_quick = nullptr;
    QLineEdit *m_search = nullptr;
    QStandardItemModel *m_commands = nullptr;
    QStackedWidget *m_stack = nullptr;
    QList<RibbonPage *> m_pages;
};

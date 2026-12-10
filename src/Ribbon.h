#pragma once
// Şeritli (ribbon) üst menü: hızlı erişim çubuğu + sekmeler (DOSYA, AYAR, UNSURLAR, İŞLEME, NC KOD).
// Her sekme gruplardan oluşur; grupta büyük (simge üstte, yazı altta) ve küçük (3'lü sütun) düğmeler bulunur.
#include <QColor>
#include <QWidget>

class QAction;
class QHBoxLayout;
class QMenu;
class QStackedWidget;
class QTabBar;
class QToolBar;
class QToolButton;
class QVBoxLayout;

// Şerit renkleri (temaya göre değişir)
struct RibbonColors {
    QColor bar{243, 245, 248}, page{255, 255, 255}, border{201, 211, 224}, text{27, 42, 64}, dim{80, 96, 122};
    QColor accent{31, 95, 168}, accentText{31, 95, 168}, hover{219, 232, 248}, disabled{160, 168, 180};
};

class RibbonGroup : public QWidget {
    Q_OBJECT
public:
    RibbonGroup(const QString &title, QWidget *parent = nullptr);
    // Büyük düğme. label boşsa eylemin yazısı kullanılır; "\n" ile iki satıra bölünebilir.
    QToolButton *addLarge(QAction *a, const QString &label = QString(), QMenu *menu = nullptr);
    // Küçük düğme (16 px simge + yazı); üçü bir sütun oluşturur.
    QToolButton *addSmall(QAction *a, QMenu *menu = nullptr);

private:
    QHBoxLayout *m_row = nullptr;
    QVBoxLayout *m_smallCol = nullptr;
    int m_smallCount = 0;
};

class RibbonPage : public QWidget {
    Q_OBJECT
public:
    explicit RibbonPage(QWidget *parent = nullptr);
    RibbonGroup *addGroup(const QString &title);

private:
    QHBoxLayout *m_lay = nullptr;
};

class Ribbon : public QWidget {
    Q_OBJECT
public:
    explicit Ribbon(QWidget *parent = nullptr);
    QToolBar *quickAccess() const { return m_quick; }
    RibbonPage *addPage(const QString &title);
    int currentPage() const;
    void setCurrentPage(int i);
    void setColors(const RibbonColors &c);

signals:
    void pageChanged(int index);

private:
    QToolBar *m_quick = nullptr;
    QTabBar *m_tabs = nullptr;
    QStackedWidget *m_stack = nullptr;
};

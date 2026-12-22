#pragma once
#include <QIcon>
#include <QList>
#include <QWidget>
#include <functional>

class QBoxLayout;
class QStackedWidget;
class QTabWidget;
class QToolButton;
class QVBoxLayout;

// Strateji pencerelerinin ortak düzeni: üstte resim, ad ve takım; solda bölümler (Genel, Kesme değerleri, Derinlik, Sınır...),
// sağda seçili bölümün ayarları, altta Vazgeç / Tamam, hesapla çubuğu. Koyu başlık pencerenin kendi başlığıdır:
// sürüklenir, ayar aranır, pencere küçültülür ve kapatılır; arkada kalan pencerenin başlığı soluklaşır.
class OpShell : public QWidget {
    Q_OBJECT
public:
    // content: sağda duran parça (QStackedWidget ya da doğrudan sekmeler). stack boşsa yalnız sekmeler vardır.
    OpShell(const QIcon &picture, const QString &title, const QString &tool, QTabWidget *tabs, QStackedWidget *stack, QWidget *footer,
            QWidget *parent = nullptr);
    // Sekmelerin hepsini bölüm yapar (sekme çubuğu gizlenir); pages: stack'in 1. sayfasından başlayarak ek bölüm adları
    void build(const QStringList &pages, bool warning = false);
    void setTitle(const QString &title);
    bool isCollapsed() const { return m_collapsed; }

protected:
    bool eventFilter(QObject *o, QEvent *e) override;
    void resizeEvent(QResizeEvent *e) override;

private:
    struct Section {
        QString name;
        int page, tab;
        QToolButton *button;
    };
    void sync();
    void setCollapsed(bool on);
    void paintHead(bool front);
    void setupSearch();
    void jumpTo(QWidget *field);
    void placeWindow();

    class QFrame *m_head;
    class QLineEdit *m_search;
    class QSizeGrip *m_grip;
    bool m_placed = false;
    QTabWidget *m_tabs;
    QStackedWidget *m_stack;
    QWidget *m_body, *m_footer;
    class QLabel *m_title;
    QVBoxLayout *m_nav;
    QToolButton *m_fold;
    QList<Section> m_sections;
    bool m_collapsed = false;
    QSize m_full;
};

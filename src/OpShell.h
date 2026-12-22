#pragma once
#include <QIcon>
#include <QList>
#include <QWidget>
#include <functional>

class QBoxLayout;
class QGridLayout;
class QStackedWidget;
class QTabWidget;
class QToolButton;
class QVBoxLayout;

// Strateji pencerelerinin ortak düzeni: üstte resim, ad ve takım; solda bölümler (Genel, Kesme değerleri, Derinlik, Sınır...),
// sağda seçili bölümün ayarları, altta TAMAM / İptal çubuğu. Başlıktaki düğme pencereyi yalnız başlık kalacak kadar küçültür.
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

private:
    struct Section {
        QString name;
        int page, tab;
        QToolButton *button;
    };
    void sync();
    void setCollapsed(bool on);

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

// Formdaki bir ara başlığın (section başlığı, "fcSection" özelliği) altındaki satırları ayrı bir sayfaya taşır; başlık yoksa nullptr
QWidget *takeFormSection(QGridLayout *g, const QString &title);

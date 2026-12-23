#pragma once
// NC kod paneli (Freze, Torna, Tel Erozyon): satır numaralı kod, arama, işleme gitme, kopyalama ve kaydetme.
#include <QPlainTextEdit>
#include <QVector3D>
#include <QWidget>
#include <vector>

class QComboBox;
class QFrame;
class QLabel;
class QLineEdit;
class QPushButton;
class QToolButton;

// Satır numaraları ve seçili satır vurgusu olan salt okunur kod görünümü
class NcView : public QPlainTextEdit {
    Q_OBJECT
public:
    explicit NcView(QWidget *parent = nullptr);
    void gotoLine(int line);  // 0'dan; satırı üste yakın gösterir
    int gutterWidth() const;
    void paintGutter(QPaintEvent *e);

signals:
    void linePicked(int line);  // kullanıcı bir satıra geldi (0'dan)

protected:
    void resizeEvent(QResizeEvent *e) override;
    void changeEvent(QEvent *e) override;

private:
    void markLine();
    QWidget *m_gutter;
    bool m_jump = false;
};

// Düzenlenebilir görünüme NC renklerini verir (salt okunur paneldekiyle aynı)
void colorizeNc(NcView *view);

// Kodda bir satıra kadar okununca takımın durduğu yer (G54'e göre)
struct NcPosition {
    double x = 0, y = 0, z = 0, a = 0, c = 0;
    bool hasX = false, hasY = false, hasZ = false;
};
NcPosition ncPositionAt(const QString &code, int line);

struct NcMark {
    int line = 0;  // işlemin başladığı satır (0'dan)
    int op = 0;    // işlem listesindeki sıra
    QString label;
};

class NcPanel : public QWidget {
    Q_OBJECT
public:
    explicit NcPanel(QWidget *parent = nullptr);
    NcView *view() const { return m_view; }
    QLabel *info() const { return m_info; }
    QPushButton *options() const { return m_options; }
    QPushButton *save() const { return m_save; }
    QToolButton *refresh() const { return m_refresh; }
    void setControl(const QString &name);   // ör. Mitsubishi M80
    void setSimple();                       // yalnız kod, arama, kopyala, kaydet (Tel Erozyon)
    void setMarks(std::vector<NcMark> marks);
    int opAt(int line) const;               // satırın ait olduğu işlem; yoksa -1
    void gotoOp(int op);
    void openSearch();

signals:
    void linePicked(int line);
    void closed();  // panel gizlendi: 3B ekrandaki takım kaldırılabilir
    void copied();

protected:
    void hideEvent(QHideEvent *e) override;
    void changeEvent(QEvent *e) override;

private:
    void updateTitle();
    void find(bool back);
    NcView *m_view;
    QLabel *m_title, *m_control, *m_info, *m_found;
    QPushButton *m_options, *m_save;
    QToolButton *m_refresh;
    QComboBox *m_ops;
    QFrame *m_findBar;
    QLineEdit *m_findEdit;
    class NcColors *m_colors = nullptr;
    std::vector<NcMark> m_marks;
};

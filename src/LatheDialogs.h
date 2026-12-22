#pragma once
#include <map>
// Torna işlem penceresi (sekmeli), torna takım penceresi ve torna strateji simgeleri
#include "Lathe.h"

#include <QDialog>
#include <QIcon>
#include <QWidget>
#include <functional>

QIcon latheOpIcon(lathe::OpKind k, int size = 32);
QIcon latheToolIcon(const lathe::Tool &t, int size = 32);
// Takımı gerçek ölçülü tutucusuyla çizer (sap uzunsa kırık gösterilir). dims: ölçü okları (f, b, ØD, l1)
class QPainter;
void drawLatheTool(QPainter &p, const QRectF &area, const lathe::Tool &t, bool dims, bool compact = false);
// Takım deposu / takım penceresi resmi
class LatheToolPreview : public QWidget {
public:
    explicit LatheToolPreview(QWidget *parent = nullptr) : QWidget(parent) { setMinimumSize(180, 220); }
    void setTool(const lathe::Tool *t) { m_t = t; update(); }
    void setCaption(bool on) { m_caption = on; }
protected:
    void paintEvent(QPaintEvent *) override;
private:
    const lathe::Tool *m_t = nullptr;
    bool m_caption = true;
};
// Tezgahta olmayan çevrimler (menüde soluk): 0 B eksen kontür, 1 dengeli kaba, 2 dengeli düz, 3 aynalı kaba, 4 aynalı düz
QIcon latheCycleIcon(int which, int size = 32);

class LatheOpDialog : public QDialog {
    Q_OBJECT
public:
    // pickTool: "Takım Deposu…" düğmesi; depodan seçilen takımı programa ekler ve verilen T'yi döner (vazgeçilirse 0)
    using ToolPicker = std::function<int(QWidget *)>;
    LatheOpDialog(lathe::Operation &op, const lathe::Job &job, QWidget *parent = nullptr, ToolPicker pickTool = {});

private:
    lathe::Operation &m_op;
    lathe::Operation m_work;
};

class LatheToolDialog : public QDialog {
    Q_OBJECT
public:
    // libraryMode: depo takımı (Takım No / Ofset yok)
    LatheToolDialog(lathe::Tool &tool, QWidget *parent = nullptr, bool libraryMode = false,
                    const std::map<int, QString> *program = nullptr, int current = 0);
    // program: programdaki diğer takımlar (T -> ad). current 0: Takım No boş açılır; >0: programdaki takım düzenleniyor, çakışmada takas

private:
    lathe::Tool &m_tool;
    lathe::Tool m_work;
};

// Torna takım deposu (EdgeCAM düzeni): Torna / Delik / Tahrikli sekmeleri, filtre simgeleri,
// Oluştur / Düzenle / Sil / Kopyala, İnç / Milimetre
class QTabWidget;
class QTreeWidget;
class QToolButton;
class QRadioButton;
class LatheToolStoreDialog : public QDialog {
    Q_OBJECT
public:
    explicit LatheToolStoreDialog(QWidget *parent = nullptr, bool selectMode = true);
    bool hasSelection() const { return m_selected >= 0; }
    lathe::Tool selectedTool() const;
    // Programa takım seçme: Seç'ten sonra takım penceresi açılır, T orada yazılır (used: programdaki takımlar, T -> ad)
    void setProgramTools(const std::map<int, QString> &used);

private:
    void chooseCurrent();
    bool m_assign = false;
    std::map<int, QString> m_used;
    lathe::Tool m_program;
    void refresh();
    void updatePreview();
    int currentIndex() const;
    QTreeWidget *currentTree() const;
    LatheToolPreview *m_preview = nullptr;
    class QLabel *m_prevInfo = nullptr;
    lathe::Tool m_prevTool;
    std::vector<lathe::Tool> m_lib;
    QTabWidget *m_tabs = nullptr;
    QTreeWidget *m_trees[4] = {nullptr, nullptr, nullptr, nullptr};  // Torna, Delik, Tahrikli, Sık Kullanılanlar (sekmede en başta)
    class QPushButton *m_fav = nullptr;
    void toggleFavorite();
    void updateKindButtons();
    std::vector<QToolButton *> m_filters;
    class QPushButton *m_inch = nullptr;
    int m_selected = -1;
    std::function<void()> m_filterNow;
};

// Takım deposu kalıcı listesi (ilk açılışta ISO standart katalog)
std::vector<lathe::Tool> loadLatheLibrary();
void saveLatheLibrary(const std::vector<lathe::Tool> &lib);

// Unsur Bul (EdgeCAM düzeni): Torna / Freze / Seçenekler sekmeleri, Torna Seçenekleri alt penceresi
#include "LatheFeatures.h"
class LatheFeatureDialog : public QDialog {
    Q_OBJECT
public:
    LatheFeatureDialog(lathe::LatheFeatureOptions &opt, QWidget *parent = nullptr);
    void showTornaOptions();   // Torna Seçenekleri (ekran görüntüsü / test için de)

private:
    lathe::LatheFeatureOptions &m_opt;
    lathe::LatheFeatureOptions m_work;
    std::vector<std::function<void()>> m_apply;
};

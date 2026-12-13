#pragma once
// Torna işlem penceresi (sekmeli), torna takım penceresi ve torna strateji simgeleri
#include "Lathe.h"

#include <QDialog>
#include <QIcon>
#include <functional>

QIcon latheOpIcon(lathe::OpKind k, int size = 32);
QIcon latheToolIcon(const lathe::Tool &t, int size = 32);
// Tezgahta olmayan çevrimler (menüde soluk): 0 B eksen kontür, 1 dengeli kaba, 2 dengeli düz, 3 aynalı kaba, 4 aynalı düz
QIcon latheCycleIcon(int which, int size = 32);

class LatheOpDialog : public QDialog {
    Q_OBJECT
public:
    LatheOpDialog(lathe::Operation &op, const lathe::Job &job, QWidget *parent = nullptr);

private:
    lathe::Operation &m_op;
    lathe::Operation m_work;
};

class LatheToolDialog : public QDialog {
    Q_OBJECT
public:
    // turret: taretteki takımlar (resimde dolu istasyonlar). libraryMode: depo takımı (Takım No / Ofset yok)
    LatheToolDialog(lathe::Tool &tool, QWidget *parent = nullptr, const std::vector<lathe::Tool> *turret = nullptr, bool libraryMode = false);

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

private:
    void refresh();
    int currentIndex() const;
    QTreeWidget *currentTree() const;
    std::vector<lathe::Tool> m_lib;
    QTabWidget *m_tabs = nullptr;
    QTreeWidget *m_trees[3] = {nullptr, nullptr, nullptr};
    std::vector<QToolButton *> m_filters;
    QRadioButton *m_inch = nullptr;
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

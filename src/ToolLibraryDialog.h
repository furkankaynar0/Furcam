#pragma once
#include <map>
#include "Material.h"
#include "Tool.h"

#include <QDialog>
#include <QString>
#include <vector>

class QButtonGroup;
class QGroupBox;
class QHBoxLayout;
class QPushButton;
class QTabBar;
class QTableWidget;
class QToolButton;

// Takım kütüphanesi penceresi (EdgeCAM "Takım Deposu" düzeni):
// Freze / Delik / Prob / Eklemeli sekmeleri, sıralanabilir tablo, altta takım tipi filtre düğmeleri,
// sağda Araçlar (Görünüm / Oluştur / Düzenle / Sil / Kopyala) ve Filtre, İnç / Milimetre, Seç / İptal / Yardım.
class ToolLibraryDialog : public QDialog {
    Q_OBJECT
public:
    enum class Mode { Manage, Select };
    ToolLibraryDialog(const ToolLibrary &lib, QWidget *parent = nullptr, Mode mode = Mode::Manage, ToolCategory category = ToolCategory::Milling,
                      int preselect = 0);
    ToolLibrary library() const { return m_lib; }
    bool modified() const { return m_modified; }
    // Numarası değişen takımlar: eski T -> yeni T (işlemleri güncellemek için)
    const std::map<int, int> &renumbered() const { return m_renumber; }
    int selectedNumber() const { return m_selected; }
    void setReadOnly(bool ro);
    void setMachine(MaterialGroup material, int maxRpm, int atcSize);
    void setStoragePath(const QString &p);
    void selectNumber(int number);
    // Programa takım seçme: Seç'ten sonra takım penceresi açılır, T orada yazılır (used: programdaki takımlar, T -> ad)
    void setProgramTools(const std::map<int, QString> &used);
    void showFavorites();
    const Tool &programTool() const { return m_program; }  // T numarası verilmiş, programa özel ayarlı kopya

    // Sütunlar
    enum Col { CName, CMaxCut, CDia, CAngle, CFlute, CSmall, CCornerR, CThreadAngle, CPitch, CFlutes, CNumber, CPocket, CMount, CDesc, CCount };

private:
    void refresh();
    void markModified();  // değişikliği hemen dosyaya yazar (yol verilmişse)
    void rebuildFilterButtons();
    std::vector<Col> columnsFor(ToolCategory c) const;
    std::vector<Col> shownColumns() const;  // açık sekmenin sütunları
    bool passesFilter(const Tool &t) const;
    int currentIndex() const;  // m_lib.tools içindeki indeks, yoksa -1
    void updateButtons();
    void createTool();
    void editTool();
    void removeTool();
    void toggleFavorite();
    bool favTab() const;                  // en baştaki "Sık Kullanılanlar" sekmesi açık mı
    void showCategory(ToolCategory c);
    void copyTool();
    void chooseColumns();
    void filterDialog();
    void loadFile();
    void saveFile();
    void addDefaults();
    void printList();
    void help();
    void choose();
    bool runEditor(Tool &t, bool isNew);
    void noteRenumber(const std::map<int, int> &step);
    std::map<int, int> m_renumber;
    ToolCategory category() const;

    bool m_assign = false;
    std::map<int, QString> m_used;
    Tool m_program;
    ToolLibrary m_lib;
    class QLabel *m_prev = nullptr, *m_prevInfo = nullptr;  // seçili takımın tutucuyla resmi
    Mode m_mode;
    bool m_readOnly = false;
    bool m_modified = false;
    bool m_inch = false;
    int m_selected = 0;
    MaterialGroup m_material = MaterialGroup::ToolSteelSoft;
    int m_maxRpm = 12000, m_atcSize = 24;
    QString m_path;
    // Filtre ("Takımlar…")
    QString m_fText;
    double m_fMin = 0, m_fMax = 0;
    std::vector<bool> m_hidden;  // gizli sütunlar (Col)

    QTabBar *m_tabs = nullptr;
    QTableWidget *m_table = nullptr;
    QHBoxLayout *m_filterRow = nullptr;
    QButtonGroup *m_typeButtons = nullptr;
    QPushButton *m_view = nullptr, *m_create = nullptr, *m_edit = nullptr, *m_delete = nullptr, *m_copy = nullptr, *m_fav = nullptr;
    QPushButton *m_filterSet = nullptr, *m_filterUse = nullptr;
    QPushButton *m_inchBtn = nullptr, *m_mmBtn = nullptr;
    QPushButton *m_select = nullptr, *m_cancel = nullptr;
};

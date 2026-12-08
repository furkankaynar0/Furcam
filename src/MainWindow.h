#pragma once
#include "Geometry2D.h"
#include "Material.h"
#include "Mesh.h"
#include "Operations.h"
#include "Stock.h"
#include "Tool.h"

#include <QMainWindow>
#include <vector>

class Viewer;
class QDoubleSpinBox;
class QSpinBox;
class QComboBox;
class QLabel;
class QCheckBox;
class QTreeWidget;
class QTreeWidgetItem;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);

    // Komut satırından veya testlerden model açmak için
    bool openModel(const QString &path);
    bool openDxf(const QString &path);
    void loadTestPart(int index);
    // Tanıtım: test parçasına kaba + bitirme işlemlerini ekleyip hesaplar (komut satırı --demo)
    void addDemoOperations();

private slots:
    void onOpen();
    void onImportDxf();
    void onStockChanged();
    void onToolLibrary();
    void onAddOperation(OpType type);
    void onEditOperation(int index);
    void onRecomputeAll();
    void onSaveGcode();
    void onTreeContextMenu(const QPoint &pos);
    void onTreeSelection();
    void onAbout();
    void onSimulate(bool uptoSelected);
    void onShowModel();

private:
    void buildMenus();
    void buildSetupPanel();
    void updateInfo();
    void refreshTree();
    void refreshOverlay();
    bool computeOp(Operation &op);
    MachiningContext context() const;
    Bounds modelBounds() const;
    QString toolLibraryPath() const;

    Viewer *m_viewer = nullptr;
    Mesh m_mesh;
    Drawing2D m_drawing;
    Stock m_stock;
    MachineLimits m_machine;
    ToolLibrary m_tools;
    std::vector<Operation> m_ops;
    int m_selectedOp = -1;
    MaterialGroup m_material = MaterialGroup::ToolSteelSoft;
    int m_maxRpm = 8000;
    bool m_showingSim = false;
    bool m_simRunning = false;  // Simülasyon arka planda hesaplanıyor
    bool m_lastCancelled = false;  // Son işlem hesabı kullanıcı tarafından iptal edildi

    QTreeWidget *m_tree = nullptr;
    QDoubleSpinBox *m_offXY = nullptr;
    QDoubleSpinBox *m_offTop = nullptr;
    QDoubleSpinBox *m_offBottom = nullptr;
    QDoubleSpinBox *m_dxfThickness = nullptr;
    QComboBox *m_origin = nullptr;
    QComboBox *m_materialCombo = nullptr;
    QSpinBox *m_maxRpmSpin = nullptr;
    QCheckBox *m_showStock = nullptr;
    QLabel *m_info = nullptr;
};

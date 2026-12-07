#pragma once
#include "Mesh.h"
#include "Stock.h"
#include "Tool.h"

#include <QMainWindow>

class Viewer;
class QDoubleSpinBox;
class QComboBox;
class QLabel;
class QCheckBox;
class QTreeWidget;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);

    // Komut satırından veya testlerden model açmak için
    bool openModel(const QString &path);
    void loadTestPart(int index);

private slots:
    void onOpen();
    void onStockChanged();
    void onToolLibrary();
    void onAbout();

private:
    void buildMenus();
    void buildSetupPanel();
    void updateInfo();
    void refreshTree();
    QString toolLibraryPath() const;

    Viewer *m_viewer = nullptr;
    Mesh m_mesh;
    Stock m_stock;
    MachineLimits m_machine;
    ToolLibrary m_tools;

    QTreeWidget *m_tree = nullptr;
    QDoubleSpinBox *m_offXY = nullptr;
    QDoubleSpinBox *m_offTop = nullptr;
    QDoubleSpinBox *m_offBottom = nullptr;
    QComboBox *m_origin = nullptr;
    QCheckBox *m_showStock = nullptr;
    QLabel *m_info = nullptr;
};

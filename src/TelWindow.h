#pragma once
// FurCam Tel Erozyon: DXF / DWG çiziminden ya da STL modelden Sodick VZ300L / Mitsubishi FX30 tel programı.
// Düzen FurCam Freze / Torna gibi: üstte şerit, solda Unsur Ağacı, ortada kesim ayarları + önizleme + NC.
#include "JobArchiveDialog.h"
#include "CostDialog.h"
#include <QJsonObject>
#include <QMainWindow>
#include <memory>
#include <vector>
#include "Geometry2D.h"

class Ribbon;
class QTreeWidget;
class QTreeWidgetItem;
class QDockWidget;
class QLabel;
class WireDialog;
namespace wiredb { class Finder; }

namespace wireui { class PairDialog; }
class TelWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit TelWindow(QWidget *parent = nullptr);
    bool openDrawing(const QString &path);  // DXF / DWG / STL
    bool openModel(const QString &path);
    void loadSample();  // deneme için kalıp plakası (matris delikleri, pim delikleri, dış kontur)
    void showRibbonPage(int page);
    void selectFeatureGroup(int group);  // ekran görüntüsü için: ağaçta grup seç
    int selfTest();
    void findDatabase(const QStringList &where = {});  // koşul tablosu yoksa bilgisayarda arar
    int databaseTest(const QString &dir);              // CI: bu klasördeki .mdb bulunup alınıyor mu
    void autoFind();                      // konturları bul: kesilecekler, matris / zımba, başlangıç delikleri
    class QDialog *pick3D(bool run = true);  // 3B parçada tıklayarak seç
    void upperProfile();                  // seçilen kontura başka bir şekli üst profil yap (4 eksen)
    void pairProfiles();                  // tek çizimde önce üst, sonra alt şekil, kalınlık: 4 eksen yolu
    void applyPair(const wireui::PairDialog &d);
    void setUpper(int item, const std::vector<QPointF> &upper, int shift);
    void templates();
    void contourDemo(int page);  // örnek plakada kontura özel ayarlar (ekran görüntüsü, sınama)
    cost::Job costJob() const;
    class WireSimDialog *openSim();
    class WireResumeDialog *openResume();  // kaldığı yerden devam programı
    WireDialog *wire() const { return m_wire; }
    class NcCheckDialog *openNcCheck(const QString &file = QString());
    // Proje (.telcam): çizim, seçilen konturlar, başlangıç delikleri, pasolar ve bütün ayarlar
    bool openProject(const QString &path);
    bool saveProjectTo(const QString &path);
    class ProjectGuard *guard() const { return m_guard; }

protected:
    void closeEvent(QCloseEvent *e) override;

public:

    // Unsur grupları (ağacın ana düğümleri)
    enum Group { GroupInner = 0, GroupHoles, GroupOuter, GroupOpen, GroupCount };
    // Çizim elemanlarını sınıflandırır (test edilebilir): her eleman için grup
    static std::vector<int> classify(const Drawing2D &d);

private:
    void adoptDrawing(Drawing2D d, const QString &path);  // açık çizimin yerine geçer
    void buildRibbon();
    void applyTheme(int index);
    void resetWire();
    void rebuildTree();
    void defaultChecks();
    void pickZero();                // sıfır noktası penceresi
    void setZero(QPointF at);       // şimdiki koordinattaki bu nokta X0 Y0 olur
    void applyStartHoles(std::vector<bool> &on) const;
    void treeChanged();
    void treeSelection();
    void setChecks(const std::vector<bool> &on);
    void updateTitle();
    void onRibbonPage(int page);
    void updateSteps();

    Ribbon *m_ribbon = nullptr;
    QTreeWidget *m_tree = nullptr;
    QDockWidget *m_treeDock = nullptr;
    QLabel *m_summary = nullptr;
    wiredb::Finder *m_dbFinder = nullptr;
    WireDialog *m_wire = nullptr;
    QWidget *m_center = nullptr;
    Drawing2D m_drawing;
    QString m_path;
    double m_minutes = -1;  // tahmini kesim süresi
    std::vector<int> m_groups;
    bool m_filling = false;
    QString m_projectPath;
    class ProjectGuard *m_guard = nullptr;
    bool m_recovering = false;
    void buildGuard();
    bool onSaveProject(bool saveAs);
    archive::Hooks archiveHooks();
    void onOpenProject();
    void newProject();

    // Geri al / yinele: çizim, seçim, başlangıç delikleri, pasolar ve bütün kesim ayarları
    struct UndoState {
        std::shared_ptr<const Drawing2D> drawing;
        QString path, projectPath, label;
        QJsonObject wire;
    };
    UndoState undoState();
    void settleUndo();
    void clearUndo();
    void stepUndo(std::vector<UndoState> &from, std::vector<UndoState> &to, const QString &text);
    void updateUndoActions();
    std::vector<UndoState> m_undo, m_redo;
    UndoState m_base;
    std::shared_ptr<const Drawing2D> m_drawingCopy;  // m_drawing'in paylaşılan kopyası; çizim değişince boşalır
    qint64 m_undoAt = 0;
    class QAction *m_aUndo = nullptr, *m_aRedo = nullptr;
};

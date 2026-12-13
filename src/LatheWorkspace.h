#pragma once
// Torna modu ekranı: solda Parça / İşlemler / Takımlar, ortada 2D torna görünümü ve simülasyon,
// sağda NC kod (Fanuc 0i-TF Plus, SMEC SL2500BM).
#include "Lathe.h"

#include <QJsonObject>
#include <QWidget>

class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QPlainTextEdit;
class QSlider;
class QSpinBox;
class QTabWidget;
class QTimer;
class QToolButton;
class QTreeWidget;
class QCheckBox;
class QLineEdit;

// 2D torna görünümü: kesit (üst yarı + aynası), kütük, ayna, takım yolları, simülasyon
class LatheView : public QWidget {
    Q_OBJECT
public:
    explicit LatheView(QWidget *parent = nullptr);
    void setJob(const lathe::Job *job);
    void setSelectedOp(int i) { m_sel = i; update(); }
    void setRemaining(const lathe::Region *r) { m_remaining = r; update(); }
    void setTool(const lathe::Tool *t, double z, double r, double c = 0);  // t = nullptr: gizle
    void setPathLimit(int op, int move) { m_limOp = op; m_limMove = move; update(); }
    void setShowAllPaths(bool on) { m_allPaths = on; update(); }
    void fit();

protected:
    void paintEvent(QPaintEvent *) override;
    void wheelEvent(QWheelEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void mouseDoubleClickEvent(QMouseEvent *) override { fit(); }
    void resizeEvent(QResizeEvent *) override;

private:
    QPointF toScreen(double z, double r) const { return QPointF(m_ox + z * m_s, m_oy - r * m_s); }
    QPointF toWorld(const QPointF &p) const { return QPointF((p.x() - m_ox) / m_s, (m_oy - p.y()) / m_s); }
    const lathe::Job *m_job = nullptr;
    const lathe::Region *m_remaining = nullptr;
    const lathe::Tool *m_tool = nullptr;
    double m_tz = 0, m_tr = 0, m_tc = 0;
    int m_sel = -1, m_limOp = -1, m_limMove = -1;
    bool m_allPaths = true;
    double m_s = 4, m_ox = 0, m_oy = 0;
    bool m_fitted = false;
    QPoint m_drag;
    bool m_dragging = false;
    QPointF m_mouse;
};

class LatheWorkspace : public QWidget {
    Q_OBJECT
public:
    explicit LatheWorkspace(QWidget *parent = nullptr);

    lathe::Job &job() { return m_job; }
    // Profil kaynağı
    bool useModel(const Mesh &mesh);          // 3D model (STEP / STL)
    bool openDrawing(const QString &path);    // DXF / DWG
    bool useDrawing(const Drawing2D &d, const QString &name);
    void loadTestPart();                      // örnek mil
    void addOperation(lathe::OpKind k, bool showDialog = true);
    void editOperation(int i);
    void editTools();
    void addFromLibrary();                    // takım deposundan seç, Takım No / Ofset ver, tarete ekle
    void computeAll();
    void generateNc();
    bool saveNc(const QString &path = QString());
    void startSimulation();
    void postSettingsDialog();
    QString ncText() const;
    int selectedOp() const { return m_sel; }
    // Proje dosyasında saklanan ayarlar (model ana pencerenin projesinde)
    QJsonObject toJson() const;
    void fromJson(const QJsonObject &o, const Mesh *mesh);
    void setModelName(const QString &n) { m_modelName = n; }
    // Ekran görüntüsü / test: örnek işlemler ekleyip hesaplar, simülasyonu sona götürür
    void demo(double simFraction = 1.0);
    void showTab(int i);

signals:
    void changed();
    void message(const QString &text);

private:
    QWidget *buildPartTab();
    QWidget *buildOpsTab();
    QWidget *buildToolsTab();
    QWidget *buildNcPanel();
    void refreshProfile();
    void refreshOps();
    void refreshTools();
    void refreshInfo();
    void syncStockFromUi();
    void syncStockToUi();
    void stockFromProfile();
    void opsChanged();
    void moveOp(int dir);
    void deleteOp();
    void simSeek(int globalMove);
    void simUpdate();
    int simTotal() const;
    bool reextract();

    lathe::Job m_job;
    lathe::PostSettings m_post;
    Mesh m_mesh;              // 3D kaynak (kopya)
    Drawing2D m_drawing;      // 2D kaynak
    QString m_modelName, m_drawingName;
    int m_sel = -1;
    lathe::SimResult m_sim;
    bool m_simOn = false;

    LatheView *m_view = nullptr;
    QTabWidget *m_tabs = nullptr;
    QTreeWidget *m_opsTree = nullptr, *m_toolsTree = nullptr;
    QLabel *m_partInfo = nullptr, *m_ncInfo = nullptr, *m_simLabel = nullptr;
    QComboBox *m_axis = nullptr, *m_front = nullptr, *m_drawAxis = nullptr;
    QDoubleSpinBox *m_stD = nullptr, *m_stL = nullptr, *m_stFace = nullptr, *m_stBore = nullptr, *m_stGrip = nullptr;
    QPlainTextEdit *m_nc = nullptr;
    QSlider *m_simSlider = nullptr;
    QToolButton *m_playBtn = nullptr;
    QComboBox *m_simSpeed = nullptr;
    QTimer *m_simTimer = nullptr;
    bool m_block = false;
};

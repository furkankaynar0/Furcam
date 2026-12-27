#pragma once
// Modelleme bölümü: solda model ağacı, ortada çizim / katı ekranı, sağda açık adımın ayarları. İş adımlarından (Parça ... NC Kod) ayrıdır;
// "Parçaya aktar" biten modeli Parça adımına STEP olarak verir.
#include "ModelView.h"
#include "SolidModel.h"

#include <QList>
#include <QWidget>
#include <functional>
#include <map>
#include <vector>

class QAction;
class QBoxLayout;
class QComboBox;
class QDoubleSpinBox;
class QFrame;
class QLabel;
class QLineEdit;
class QPushButton;
class QScrollArea;
class QSlider;
class QTimer;
class QVBoxLayout;

class ModelWorkspace : public QWidget {
    Q_OBJECT
public:
    explicit ModelWorkspace(QWidget *parent = nullptr);

    // Komut şeridinin eylemleri
    QAction *toolAction(ModelView::Tool t) const { return m_toolActs.value(int(t)); }
    enum Command { CExtrude, CCut, CRevolve, CSweep, CLoft, CHole, CFillet, CChamfer, CShell, CDraft, CPattern, CMirror, CCombine, CBlock, CCylinder, CRemoveFaces, CTransform, CMold, CStandard, CGear, CElectrode, CRefPlane, CHelix, CRib, CWrap, CSketch, CommandCount };
    QAction *command(Command c) const { return m_cmdActs.value(int(c)); }
    QAction *checkAction() const { return m_check; }     // Çıkma kontrolü (açık / kapalı)
    QAction *drawingAction() const { return m_drawing; } // Teknik resim
    QAction *finishAction() const { return m_finish; }
    void addViewAction(QAction *a);                     // görünüş çubuğuna (Ölç)

    ModelView *view() const { return m_view; }
    SolidModel &model() { return m_model; }
    bool isEmpty() const { return m_model.features.empty(); }
    QJsonObject toJson() const { return m_hist.empty() ? QJsonObject() : m_hist[size_t(m_pos)]; }  // son onaylanan hal
    void load(const QJsonObject &o);          // proje açıldı (boş nesne: temiz sayfa)
    void applyColors();                       // tema
    void setFileName(const QString &n);
    // Açık STEP parçasını düzenlemek için: veri yoksa boş döner
    std::function<QByteArray()> currentPart;

    bool canUndo() const { return m_pos > 0 || (m_edit && !isSketching()); }
    bool canRedo() const { return m_edit && !isSketching() ? m_panelPos + 1 < int(m_panelHist.size()) : m_pos + 1 < int(m_hist.size()); }
    void undo();
    void redo();
    void deleteKey();
    void start(Command c);
    void newSketch(bool ask = false);  // ask: boşken de düzlemi sor
    bool accept();                            // açık pencereyi Tamam ile kapatır
    void cancel();
    bool importFile(const QString &path);
    bool isSketching() const { return m_view->sketchId() != 0; }
    // Tanıtım parçaları (belge görüntüsü ve test)
    void buildDemo(int stage);                // 1 çizim, 2 yükseltme penceresi açık, 3 bitmiş model, 4 kapak (çıkma kontrolü), 5 kapağın kalıbı, 6 kapağın teknik resmi, 7 yan maçalı kalıp, 8 kalıp elemanları, 9 dişli, 10 elektrot
    bool selfTest(QString *why);

signals:
    void transferRequested();
    void changed();                           // belge değişti (kayıtlı değil işareti, geri al düğmeleri)
    void sketchModeChanged(bool on);
    void message(const QString &text);

protected:
    bool eventFilter(QObject *o, QEvent *e) override;
    void keyPressEvent(QKeyEvent *e) override;

private:
    void buildCover();                        // tanıtım: plastik kapak
    // --- belge ---
    void commit(const QString &label);
    void restore(const QJsonObject &doc);
    void rebuild(bool fit = false);
    void rebuildSoon();
    void refreshTree();
    // --- kabuk (ModelShell.cpp) ---
    enum Ctx { CtxFace, CtxEdge, CtxFeature, CtxPlane };
    // Çizim, düzlem ve helis eğrisi: parçayı değiştirmez, göster / gizle ile çalışır
    static bool isGuide(const ModelFeature &f) { return f.type == ModelFeature::SketchF || f.type == ModelFeature::RefPlane || (f.type == ModelFeature::Helix && f.num("wire") <= 0); }
    static QIcon featureIcon(const ModelFeature &f);
    bool sketchShown(const ModelFeature &f) const { return !f.off && f.flag("show", m_model.dependents(f.id).empty()); }
    QWidget *buildTabs();
    QWidget *buildPanelBar();
    void buildShell();
    void placeShell();
    void setTab(int t);
    void refreshDims();
    void toggleFeature(int id);
    void rollTo(int n);                       // ilk n adım; -1 hepsi
    void rollToEnd();
    void showContext(QPoint at, Ctx what);
    void hideContext();
    void showShortcuts(QPoint global);
    void orient(int i);
    void applyCut();
    int owner(const ModelRef &r) const;       // yüzeyi / kenarı oluşturan adım
    void refreshCard();
    void buildCheck();                        // ModelCheck.cpp
    void refreshCheck();
    QString draftText(int face) const;
    void refreshView();
    void edit(int id, bool isNew);
    void closePanel();
    void removeFeature(int id);
    void moveFeature(int id, int dir);
    void featureMenu(int id, const QPoint &global);
    QString subtitle(const ModelFeature &f) const;
    QString edgeText(const ModelRef &r) const;
    QString faceText(const ModelRef &r) const;
    std::vector<int> sketchesBefore(int id) const;
    // --- panel ---
    void buildPanel();
    void placePanel();
    void clearPanel();
    ModelFeature *cur() { return m_model.find(m_edit); }
    void setParam(const char *key, const QJsonValue &v, bool rebuildPanel = false);
    QLabel *section(const QString &t);
    QWidget *row(const QString &label, QWidget *field, const QString &tip = QString());
    QLineEdit *number(const QString &label, double value, const QString &unit, std::function<void(double)> set, const QString &tip = QString());
    QLineEdit *param(const QString &label, const char *key, double def, const QString &unit, const QString &tip = QString());
    void toggle(const QString &label, bool on, std::function<void(bool)> set, const QString &tip = QString());
    void combo(const QString &label, const QStringList &items, int at, std::function<void(int)> set, const QString &tip = QString());
    void segments(const QStringList &items, int at, std::function<void(int)> set);
    void note(const QString &t, bool warn = false);
    QPushButton *button(const QString &t, const QString &icon, std::function<void()> fn);
    void refList(const char *key, bool face);
    void refPlanePanel(ModelFeature &f);
    void helixPanel(ModelFeature &f);
    void wrapPanel(ModelFeature &f);
    void baseCombo(const QString &label);     // temel düzlem: ana düzlemler, düzlem adımları, yüzey
    bool setBase(int plane);                  // 0..2 ya da 100 + düzlem adımı
    std::vector<int> planesBefore(int id) const;
    void sketchPanel();
    void planePanel();
    void sketchCombo(const char *key, const QString &label);
    void extrudePanel(ModelFeature &f);
    void holePanel(ModelFeature &f);
    void pointList(const ModelFeature &f, bool sketchCenters);   // deliklerin / elemanların yerleri
    void standardPanel(ModelFeature &f);
    void gearPanel(ModelFeature &f);
    void saveGearDxf();
    void edgePanel(ModelFeature &f);
    void patternPanel(ModelFeature &f);
    void refreshNote();
    void refreshPick();
    void refreshRegions();
    void updateArrow();
    void setPlane(int plane);
    void beginSketchEdit(int id);
    void onPicked(int face, int edge, QVector3D p, bool add);
    void addHole(int face, const QVector3D &p);
    void importDialog();
    void saveStepDialog();
    void editCurrentPart();
    void syncTools();

    SolidModel m_model;
    ModelView *m_view = nullptr;
    QMap<int, QAction *> m_toolActs, m_cmdActs;
    QAction *m_finish = nullptr;

    std::vector<QJsonObject> m_hist;
    std::vector<QString> m_labels;
    int m_pos = 0;

    // Sol panel
    QWidget *m_side = nullptr;
    QLabel *m_file = nullptr;
    QVBoxLayout *m_tree = nullptr;
    QWidget *m_treeBody = nullptr;
    QWidget *m_treePage = nullptr;
    QScrollArea *m_dimPage = nullptr, *m_treeScroll = nullptr;
    QPushButton *m_fly = nullptr;
    QFrame *m_ctx = nullptr, *m_cutBox = nullptr;
    QSlider *m_cutPos = nullptr;
    int m_tab = 0, m_cutAxis = 0;        // 0 ağaç, 1 ayar, 2 ölçüler
    bool m_cutFlip = false;
    QFrame *m_heads = nullptr, *m_corner = nullptr;
    QPushButton *m_tabs[3] = {};
    std::vector<std::pair<QWidget *, int>> m_rows;
    std::set<int> m_shut;
    int m_mark = 0;                      // ağaçta seçili adım
    QPushButton *m_import = nullptr, *m_save = nullptr;

    // Sağ pencere
    QFrame *m_panel = nullptr;
    QLabel *m_title = nullptr;
    QScrollArea *m_scroll = nullptr;
    QVBoxLayout *m_form = nullptr;
    QLabel *m_note = nullptr, *m_noteIcon = nullptr;
    QFrame *m_noteBox = nullptr;
    QPushButton *m_ok = nullptr, *m_cancel = nullptr, *m_trash = nullptr;
    QLineEdit *m_height = nullptr;       // okla değişen kutu
    std::map<int, QLineEdit *> m_dimEdits;

    // Çıkma kontrolü
    QAction *m_check = nullptr;
    QFrame *m_checkPanel = nullptr;
    QComboBox *m_checkDir = nullptr;
    QDoubleSpinBox *m_checkMin = nullptr;
    QLabel *m_checkArea[5] = {}, *m_checkText = nullptr;
    std::vector<std::pair<double, double>> m_checkFaces;

    QAction *m_drawing = nullptr;

    // Alt kart
    QFrame *m_card = nullptr;
    QLabel *m_cardText = nullptr;
    QPushButton *m_transfer = nullptr;

    int m_edit = 0;                      // düzenlenen adım
    bool m_isNew = false, m_choosing = false;  // choosing: çizim düzlemi seçiliyor
    QJsonObject m_before;
    int m_beforePos = 0;
    std::vector<QJsonObject> m_panelHist;  // açık adım penceresinde değişen değerler (Ctrl+Z önce bunları geri alır)
    int m_panelPos = 0;
    qint64 m_panelAt = 0;
    void notePanel();
    void stepPanel(int to);
    int m_pending = -1;                  // çizim bitince açılacak komut
    bool m_sameSize = false, m_pickTo = false, m_oneFace = false;
    double m_lastR = 3, m_lastC = 1;
    QTimer *m_timer = nullptr;
    QString m_fileName;
};

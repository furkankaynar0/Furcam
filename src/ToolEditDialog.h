#pragma once
#include "Material.h"
#include "Tool.h"
#include "ToolPictures.h"

#include <QDialog>
#include <functional>
#include <map>
#include <vector>

class QButtonGroup;
class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QRadioButton;
class QSpinBox;
class QTabWidget;
class QTableWidget;

// Takım düzenleme penceresi (EdgeCAM "Freze Takımları" düzeni):
// Genel / Diğer / Yükleme / TakımDeposu / Spindle / Açılı Kafa sekmeleri, sağ üstte açıklayıcı resim.
class ToolEditDialog : public QDialog {
    Q_OBJECT
public:
    // lib: "Bul…" ve magazin cebi listesi için (değiştirilmez). extraCheck: kaydetmeden önce ek denetim (ör. aynı T numarası).
    ToolEditDialog(const Tool &tool, const ToolLibrary *lib, QWidget *parent = nullptr, MaterialGroup material = MaterialGroup::ToolSteelSoft,
                   int maxRpm = 12000, int atcSize = 24);
    Tool tool() const { return m_tool; }
    void setExtraCheck(std::function<QStringList(const Tool &)> f) { m_extraCheck = std::move(f); }
    void setTitle(const QString &t);
    // Depo takımı: T numarası yoktur (Takım No, Ofset ve magazin sekmesi gizlenir)
    void setDepotMode();
    // Programa takım alma: Takım No boş açılır, kullanıcı yazar. used: programdaki takımlar (T -> ad)
    // current > 0: programdaki takım düzenleniyor (numarası dolu gelir, çakışmada takas); 0: numara boş açılır
    void setProgramMode(const std::map<int, QString> &used, int current = 0);
    void focusNumber();  // açılınca Genel sekmesi, Takım No alanı seçili

protected:
    bool eventFilter(QObject *o, QEvent *e) override;

private:
    void buildGeneral(QWidget *w);
    void buildOther(QWidget *w);
    void buildLoading(QWidget *w);
    void buildAtc(QWidget *w);
    void buildSpindle(QWidget *w);
    void buildAngleHead(QWidget *w);
    void load(const Tool &t);
    Tool collect() const;
    void fillTypeCombo();
    void updateEnabled();
    void updatePictures();
    void setUnits(bool inch);
    void findInLibrary();
    void readFromModel();
    void suggestCuts();
    void help();
    void tryAccept();
    void updateNumberNote();
    QDoubleSpinBox *len(double lo, double hi);
    double mm(const QDoubleSpinBox *s) const;
    void setMm(QDoubleSpinBox *s, double v);
    ToolCategory currentCategory() const;
    ToolType currentType() const;

    Tool m_tool;
    const ToolLibrary *m_lib;
    MaterialGroup m_material;
    int m_maxRpm, m_atcSize;
    bool m_inch = false;
    bool m_loading = false;
    ToolDim m_focusDim = ToolDim::None;
    bool m_focusAtc = true;
    std::function<QStringList(const Tool &)> m_extraCheck;
    std::vector<QDoubleSpinBox *> m_lengths;  // birim değişince çevrilen uzunluk alanları

    bool m_depotMode = false, m_programMode = false;
    std::map<int, QString> m_used;
    int m_currentNumber = 0;
    QLabel *m_numberLabel = nullptr, *m_offsetLabel = nullptr, *m_numberNote = nullptr;
    class QFrame *m_numberBox = nullptr;
    QLabel *m_title = nullptr;
    QTabWidget *m_tabs = nullptr;
    // Genel
    QLineEdit *m_name = nullptr, *m_mount = nullptr, *m_desc = nullptr, *m_group = nullptr, *m_code = nullptr;
    QCheckBox *m_sphere = nullptr;
    QSpinBox *m_number = nullptr, *m_offset = nullptr;
    QButtonGroup *m_catGroup = nullptr;
    QComboBox *m_type = nullptr, *m_units = nullptr, *m_feedMode = nullptr;
    QDoubleSpinBox *m_dia = nullptr, *m_rad = nullptr, *m_angle = nullptr, *m_threadAngle = nullptr, *m_small = nullptr;
    QLabel *m_picGeneral = nullptr;
    QLabel *m_preview = nullptr, *m_previewInfo = nullptr;  // sağda her zaman: takım + tutucu, anlık
    // Diğer
    QSpinBox *m_flutes = nullptr;
    QDoubleSpinBox *m_shank = nullptr, *m_flute = nullptr, *m_stick = nullptr, *m_pitch = nullptr;
    QComboBox *m_toolMat = nullptr;
    QPlainTextEdit *m_note = nullptr;
    QLabel *m_picOther = nullptr;
    // Yükleme
    QComboBox *m_holder = nullptr;
    QDoubleSpinBox *m_holderMin = nullptr, *m_holderMax = nullptr, *m_noseDia = nullptr, *m_noseLen = nullptr, *m_stick2 = nullptr;
    QLabel *m_gauge = nullptr, *m_picLoad = nullptr;
    // TakımDeposu
    QSpinBox *m_pocket = nullptr;
    QCheckBox *m_fixedPocket = nullptr;
    QTableWidget *m_pockets = nullptr;
    QLabel *m_picAtc = nullptr, *m_atcInfo = nullptr;
    // Spindle
    QRadioButton *m_cw = nullptr, *m_ccw = nullptr;
    QSpinBox *m_rpm = nullptr;
    QDoubleSpinBox *m_feed = nullptr, *m_plunge = nullptr;
    QComboBox *m_coolant = nullptr;
    QLabel *m_picSpindle = nullptr, *m_suggestInfo = nullptr;
    // Açılı kafa
    QCheckBox *m_angleHead = nullptr;
    QDoubleSpinBox *m_ahAngle = nullptr, *m_ahOffset = nullptr;
    QLabel *m_picAngle = nullptr;
};

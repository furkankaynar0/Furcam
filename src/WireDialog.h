#pragma once
#include <QCheckBox>
#include <QDialog>
#include "Geometry2D.h"
#include "WireEdm.h"
#include <QJsonObject>
#include <array>
#include <functional>
#include <map>

class QComboBox;
class QLineEdit;
class QDoubleSpinBox;
class QSpinBox;
class QListWidget;
class QPlainTextEdit;
class QLabel;
class QGroupBox;
class QTableWidget;
class QTabWidget;
class WirePreview;
class WireSection;
namespace wireui {
class ContourTree;
class OrderPanel;
class Timeline;
}  // namespace wireui

// Tel erozyon penceresi: DXF konturlarından Sodick VZ300L / Mitsubishi FX30 programı.
class WireDialog : public QDialog {
    Q_OBJECT
public:
    WireDialog(const Drawing2D &drawing, QWidget *parent = nullptr);
    QString ncText() const { return m_nc; }

    // FurCam Tel Erozyon penceresine gömülü kullanım: kontur listesi ve Kapat düğmesi gizlenir,
    // kesilecek konturları soldaki Unsur Ağacı belirler.
    void setEmbedded();
    void setCutItems(const std::vector<int> &items);  // işaretli konturlar (Drawing2D::items indeksleri)
    std::vector<int> cutItems() const;
    void setHighlight(const std::vector<int> &items);  // önizlemede vurgulanan konturlar
    std::vector<int> selectedContours() const;         // Konturlar listesinde seçilenler
    int cutKind() const;                               // 0 dişi (iç), 1 erkek (dış), 2 çizgi üstü (ofsetsiz)
    // STL'den açılan parça: yükseklik bilgisi; üst profili farklı kontur varsa 4 eksen XYUV seçilir
    void setPartHeight(double h, bool hasUpper);
    void saveNcFile() { saveNc(); }
    // Onay listesini gösterip kaydeder (devam programı da buradan)
    bool saveCode(QWidget *parent, const QString &code, const QString &name, QStringList trials);
    QString programName() const;
    const std::vector<wire::NcMark> &marks() const { return m_marks; }  // N satırı -> paso

    // Çalışma adımı: 0 çizim / unsurlar (yalnız önizleme), 1 kesim (ayarlar + önizleme), 2 NC kod (önizleme + büyük kod alanı)
    void setStage(int stage);
    void setKind(int kind);    // genel tür (türü seçilmemiş konturlar): dişi, erkek, çizgi üstü
    void setMachine(int machine);  // 0 Sodick, 1 Mitsubishi
    void setAxes(int mode);    // genel duvar: 2 eksen, sabit açı, 4 eksen, ağızlı
    void showGeneral();        // Genel sekmesi
    void showConditions();     // Koşullar sekmesi
    void showOrder();          // Paso sırası sekmesi
    void showContours();       // Konturlar sekmesi
    void editContours(std::vector<int> items = {});  // kontura özel ayar penceresi (boşsa listede seçilenler)
    void removeCuts(const std::vector<int> &items);

    // Tıklayarak kesim ekleme: tür, (dik / açılı), şekil, giriş deliği, giriş yeri. Şekil ekledikçe sıradaki şekle geçer
    enum class CutStep { Off, Choice, Upper, Shape, Start, Entry };
    void beginCut(int card);   // 0 dişi, 1 erkek, 2 ağızlı, 3 4 eksen
    void cancelCut();
    bool cutting() const { return m_cutStep != CutStep::Off; }
    CutStep cutStep() const { return m_cutStep; }
    void setWall(bool tapered, double angle = 0);  // açı artı: altı geniş
    void setSide(int kind);                        // 4 eksende 0 dişi, 1 erkek
    void topView();
    void isoView();
    void pokePreview(QPointF w);  // sınama: fareyle tıkla
    bool mixedTp() const;
    std::function<void(int item, const std::vector<QPointF> &upper, int shift)> onUpper;  // 4 eksen: üst şekil çizime yazılır
    // Hazır sıralar: 0 gece / gündüz (kabalar bağlı, göbek ayırma, inceler), 1 kontur kontur, 2 en yakın (elle sırayı siler)
    void orderPreset(int preset);
    void setClamps(const std::vector<wire::Clamp> &c, double headDia, double headGap);
    void setStarts(const std::map<int, QPointF> &starts, double dia);  // verilenleri ekler
    void setOwn(const std::vector<int> &items, const std::function<void(wire::ContourSettings &)> &change);

    // Proje dosyası: bütün kesim ayarları, pasolar, seçilen konturlar ve başlangıç delikleri
    void reject() override;  // Esc pencereyi değil, yarım kesimi kapatır
    QJsonObject state() const;
    void restoreState(const QJsonObject &o);

    // 3B simülasyon için: son hesaplanan kesimler
    const std::vector<wire::Cut> &cuts() const { return m_cuts; }
    wire::Settings currentSettings() const { return settings(); }
    void setTabs(bool on) { m_tabs2->setChecked(on); }
    double partHeight() const { return m_height; }
    // Çizim kaydırıldı: giriş yerleri ve pabuçlar da birlikte kayar
    void moveDrawing(QPointF by);
    QPointF drawingZero() const { return m_zero; }  // çizimin kendi sıfırının şimdiki yeri
    void setThickness(double mm) ;
    void setLandTp(double mm) ;
    void clickPreview(QPointF w) { previewClick(w, false, false); }  // sınama
    void hoverPreview(QPointF w) { cutHover(w); }
    void showSodick();
    bool pickDb(const QString &material, const QString &wire, int head, int cuts);

    void dbSearch(bool sodick, const QString &file);  // tablo kendiliğinden bulundu, alınıyor
    void dbArrived(bool sodick, bool ok);
    int dbRows() const { return int(m_db.size()); }

signals:
    void rebuilt(int cuts, double lengthMm, double minutes);
    void zeroRequested();     // sıfır noktası penceresi istendi

private:
    void loadSettings();
    void saveSettings();
    void machineChanged();
    void rebuild();
    void saveNc();
    wire::Settings settings() const;
    // Koşul veritabanı
    void importDb();
    void loadDb();
    void fillDbCombos(int level, bool fromPick = false);
    void followThickness();
    void applyDbRecipe();
    QString dbCsvPath() const;
    // Paso tablosu
    void setPasses(const wire::Settings &s);
    void updatePassColumns();
    double startHoleMax() const;  // eski projeler: bu çapa kadar daireler giriş deliği sayılır (0: kapalı)
    void buildCutBar();
    void showCutStep(const QString &warn = QString());
    void cutClick(QPointF w, bool right);
    void cutHover(QPointF w);
    void cutPair();
    void finishCut(QPointF entry);
    int cutShapeAt(QPointF w) const;
    double cutAngle() const;
    wire::CutRole cutRole() const;
    QString cutConflict() const;
    void syncLand(bool fromTp);
    void syncThickness(bool fromThickness);
    double planesThickness() const;
    void previewClick(QPointF w, bool right, bool twice);

    const Drawing2D &m_drawing;
    QComboBox *m_machine, *m_kind, *m_dir;
    QLineEdit *m_name, *m_c0, *m_aic;
    QDoubleSpinBox *m_lead, *m_angle, *m_h0, *m_tp, *m_tn;
    QDoubleSpinBox *m_z1, *m_z2, *m_z5, *m_back, *m_rate;
    QCheckBox *m_core;
    QDoubleSpinBox *m_adj, *m_leadR, *m_noCoreDia, *m_noCoreStep;
    QComboBox *m_leadType, *m_order;
    QComboBox *m_axes, *m_uv;
    QDoubleSpinBox *m_taper, *m_land, *m_landGap;
    QComboBox *m_landSide;
    std::map<QWidget *, QWidget *> m_axLabel;  // gizlenen satırların etiketleri
    QDoubleSpinBox *m_thick, *m_landTp;  // parça kalınlığı; ağızlı kesimde açının başladığı yer (Sodick TP)
    QLabel *m_landTpText, *m_planeInfo;
    // Giriş deliği: çizimdeki küçük daireler
    QCheckBox *m_startAuto;
    QDoubleSpinBox *m_startMax;
    double m_drawnDia = -1;              // son bulunan küçük dairenin çapı (-1: proje yeni açıldı)
    QLabel *m_axInfo;
    double m_height = 0;
    QPointF m_zero;
    QLabel *m_zeroInfo;
    QCheckBox *m_noCore;
    QDoubleSpinBox *m_dropOff;        // düşürme ofseti (en küçük: kaba ofseti)
    QCheckBox *m_tabs2, *m_tabSkims;   // tutma bağı
    QDoubleSpinBox *m_tabLen;
    QCheckBox *m_alt, *m_taperFlip, *m_corner, *m_bsa, *m_g54, *m_fig;
    QDoubleSpinBox *m_cornerX;
    QComboBox *m_dualFormat, *m_taperFormat, *m_sodickStyle;
    // Kontura özel ayarlar ve paso sırası
    std::map<int, wire::ContourSettings> m_own;
    std::vector<int> m_manual;
    std::array<std::vector<int>, 3> m_phaseOrder;
    wire::Sequence m_sequence = wire::Sequence::ByContour;
    double m_holeDia = 2.0;
    std::vector<wire::Clamp> m_clamps;
    double m_headDia = 50, m_headGap = 0.1;
    wireui::ContourTree *m_tree;
    wireui::OrderPanel *m_orderPanel;
    wireui::Timeline *m_timeline;
    QWidget *m_contourPage, *m_orderPage, *m_condPage;
    class QPushButton *m_preset[3];
    int m_stage = 0;
    std::map<int, QPointF> m_starts;  // giriş delikleri
    std::map<int, QPointF> m_entries; // parçaya girilen yerler
    std::map<int, wire::CutRole> m_roles;  // tıklanarak seçilen kesim türü
    class QFormLayout *m_genRows = nullptr;
    // Kesim ekleme çubuğu ve adımı
    bool m_embedded = false;
    QWidget *m_cutBar = nullptr, *m_cutOpts = nullptr;
    QLabel *m_cutTitle, *m_cutText, *m_cutThickText, *m_cutTpText, *m_cutShiftText;
    class QPushButton *m_wall[2], *m_side[2], *m_cutCancel;
    QDoubleSpinBox *m_cutAngle, *m_cutThick, *m_cutTp;
    QComboBox *m_cutWide;
    QSpinBox *m_cutShift;
    CutStep m_cutStep = CutStep::Off;
    int m_card = 0, m_cutUp = -1, m_cutItem = -1, m_cutAdded = 0;
    QPointF m_cutStart;
    double m_cutLean = 0;
    std::vector<QPointF> m_cutUpper;
    std::vector<std::pair<QPointF, QPointF>> m_cutWires;
    QGroupBox *m_sodick, *m_fx;
    QTableWidget *m_passes;
    QComboBox *m_dbTable, *m_dbMat, *m_dbWire, *m_dbThick, *m_dbHead;
    QTableWidget *m_dbRecipe;
    struct DbPick {
        QString table, mat, wire, water;
        double thick = 0;
        int head = 0, cuts = 0;
    };
    DbPick m_dbPick;        // tablodaki son seçim
    bool m_dbUsed = false;  // pasolar tablodan dolduruldu, elle değiştirilmedi
    QLabel *m_dbInfo;
    std::vector<wire::Recipe> m_db;
    QTabWidget *m_tabs = nullptr;
    class QSplitter *m_split = nullptr;
    QListWidget *m_list;
    QGroupBox *m_listGroup = nullptr;
    QWidget *m_closeBtn = nullptr;
    WirePreview *m_preview;
    WireSection *m_section = nullptr;
    QPlainTextEdit *m_text;
    class NcPanel *m_ncPanel = nullptr;
    QWidget *m_saveBtn = nullptr;
    QLabel *m_info;
    QString m_nc;
    std::vector<wire::Cut> m_cuts;
    std::vector<wire::NcMark> m_marks;
    bool m_loading = false;
};

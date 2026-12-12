#pragma once
#include "OpDialogBase.h"

#include <QList>
#include <QVector3D>
#include <functional>
#include <vector>

class QButtonGroup;
class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QGridLayout;
class QLabel;
class QListWidget;
class QPushButton;
class Viewer;
class QSpinBox;
class QStackedWidget;
class QTabWidget;

// EdgeCAM düzenindeki strateji pencerelerinin ortak iskeleti: üstte siyah sayfa şeridi (İşlem, Takım, Sınır, Bilgi),
// İşlem sayfasında stratejiye özel sekmeler, her sekmenin sağ üstünde yardım düğmesi ve açıklama resmi, altta
// siyah çubukta ? / TAMAM / İptal. Alt sınıf sekmeleri kurar, applyParams ile ayarları yazar.
class EcDialog : public OpDialogBase {
    Q_OBJECT
public:
    EcDialog(const Operation &op, const MachiningContext &ctx, MaterialGroup material, int maxRpm, QWidget *parent);
    Operation result() const override;
    void setToolLibrary(ToolLibrary *lib) override { m_editLib = lib; }
    bool libraryChanged() const override { return m_libChanged; }
    int pageCount() const override;
    int tabCount() const override;
    void showPage(int page, int tab = -1) override;

protected:
    // İki sütunlu form (etiket + alan | etiket + alan); sağ sütunun üst satırları resim için boş bırakılabilir
    struct Form {
        QWidget *w = nullptr;
        QGridLayout *g = nullptr;
        int row = 0;
    };
    Form newForm();
    void field(Form &f, int col, const QString &label, QWidget *w);  // satırı ilerletmez
    void next(Form &f) { ++f.row; }
    void section(Form &f, const QString &title);
    QButtonGroup *radios(Form &f, int col, const QString &label, const QStringList &items, int current, int span = 1);
    QCheckBox *check(Form &f, int col, const QString &label, bool on);
    QDoubleSpinBox *num(double v, double lo, double hi, int dec = 3, const QString &special = {});
    QComboBox *combo(const QStringList &items, int current);
    // İlerleme bölümü: İlerleme, Devir | Dalma ilerlemesi, Teknoloji
    void feedSection(Form &f);
    QComboBox *techCombo();  // Teknoloji (Yok / Malzemeye göre), diğer teknoloji kutularıyla eşlenir
    // Sekme ekle: resim sağ üstte (picRows satır boyunca), yanında ? düğmesi
    QLabel *addTab(const QString &name, Form &f, int picRows);
    // Sayfaları ve düzeni kur (alt sınıf yapıcısının sonunda). profileList: Sınır sayfasında kapalı çizim listesi
    void finish(bool profileList, const QString &profileTitle);

    QComboBox *toolCombo() const { return m_tool; }
    // Parçadan nokta seç düğmesi: Sınır sayfasındaki 3B görünümde tıklanan nokta x / y'ye yazılır.
    // after: seçimden sonra (ör. Giriş Noktası kutusunu "Nokta" yapmak için)
    QPushButton *pickButton(QDoubleSpinBox *x, QDoubleSpinBox *y, const QString &what, QColor color, std::function<void()> after = {},
                            std::function<bool()> shown = {});  // shown: işaret ne zaman gösterilsin
    bool m_ownEntry = false;    // alt sınıf giriş (başlangıç) noktası alanlarını kendi sunuyor
    bool m_ownExit = false;     // alt sınıf çıkış noktası alanlarını kendi sunuyor
    QWidget *withPick(QWidget *w, QPushButton *b);
    void refreshPickerMarks() { refreshPicker(); }  // alan + Parçadan seç düğmesi yan yana
    bool m_openCurves = false;  // Sınır listesinde açık çizgiler de (finish öncesi ayarlanır)  // Takım sayfasındaki takım seçimi (finish sonrası)

    virtual void applyParams(OpParams &p) const = 0;
    virtual QString helpText(int tab) const = 0;

    Operation m_op;
    MachiningContext m_ctx;
    MaterialGroup m_material;
    int m_maxRpm;
    QTabWidget *m_tabs = nullptr;

protected slots:
    virtual void refresh() {}
    void suggest();

private slots:
    void showHelp();
    void openLibrary();
    void updateToolInfo();

private:
    void fillToolCombo(int selectNumber);
    void buildPicker();            // 3B seçici (ilk gösterimde; yakalama noktaları hesaplanır)
    void refreshPicker();          // unsur vurgusu, giriş / çıkış işaretleri
    void onPicked(QVector3D p, bool add);
    void setClickHint();
    struct PickTarget {
        QDoubleSpinBox *x = nullptr, *y = nullptr;
        QString what;
        QColor color;
        std::function<void()> after;
        std::function<bool()> shown;
    };
    std::vector<PickTarget> m_targets;
    int m_activeTarget = -1;       // -1: tıklama unsur seçer
    int m_returnPage = 0;
    Viewer *m_picker = nullptr;
    bool m_pickerBuilt = false;
    QListWidget *m_featList = nullptr;
    std::vector<int> m_featOrig;
    QCheckBox *m_cEntryOn = nullptr, *m_cExitOn = nullptr;
    QDoubleSpinBox *m_cEntryX = nullptr, *m_cEntryY = nullptr, *m_cExitX = nullptr, *m_cExitY = nullptr;

    ToolLibrary *m_editLib = nullptr;
    bool m_libChanged = false;
    QStackedWidget *m_stack = nullptr;
    QButtonGroup *m_pages = nullptr;
    QDoubleSpinBox *m_feed = nullptr, *m_plunge = nullptr;
    QSpinBox *m_rpm = nullptr;
    QList<QComboBox *> m_techs;
    QComboBox *m_tool = nullptr;
    QLabel *m_toolInfo = nullptr;
    QCheckBox *m_coolant = nullptr;
    QListWidget *m_geom = nullptr;
};

#pragma once
// NC Kontrol: yazılmış, elle değiştirilmiş ya da eski bir NC programını okuyup takım hareketlerini çizer, şüpheli satırları listeler.
// Üç programın ortak penceresi; parça, takım ve talaş kaldırma bilgisi açan programdan gelir.
#include "NcReader.h"

#include <QDialog>
#include <QStringList>
#include <atomic>
#include <functional>
#include <future>
#include <memory>

class NcView;
class QComboBox;
class QLabel;
class QListWidget;
class QProgressBar;
class QTimer;
class QToolButton;
class TimeBar;
class Viewer;

struct NcMaterialResult {
    bool ok = false;
    Mesh mesh;             // işlenmiş kütük
    QStringList messages;  // çarpma, dalma
    QString error;
};

struct NcCheckSetup {
    nc::Dialect dialect = nc::Dialect::Mill;
    nc::Options options;
    QString control;       // ör. Mitsubishi M80
    QString code;          // projedeki kod (boş olabilir)
    QString baseName;      // kaydederken önerilen ad
    QVector3D origin;      // freze: G54'ün modeldeki yeri
    double aY = 0, aZ = 0; // freze: A ekseni (G54'e göre)
    double wireHeight = 30;
    std::function<void(Viewer *)> scene;   // parça / kütük
    std::function<Mesh(int)> toolMesh;     // T numarasının modeli (boş: gösterge konisi)
    // Talaş kaldırma. Arka plan iş parçacığında çalışır; yalnız kendi kopyalarını kullanmalı. Yoksa düğme gösterilmez
    std::function<NcMaterialResult(const nc::Program &, const std::function<bool(double)> &)> material;
};

class NcCheckDialog : public QDialog {
    Q_OBJECT
public:
    explicit NcCheckDialog(NcCheckSetup setup, QWidget *parent = nullptr);
    ~NcCheckDialog() override;
    bool openFile(const QString &path);
    void setCode(const QString &code, const QString &name);
    const nc::Program &program() const { return m_prog; }
    void gotoLine(int line);          // 0'dan
    void showMaterial(bool on);
    bool materialReady() const { return m_hasMaterial; }

protected:
    void closeEvent(QCloseEvent *e) override;
    void reject() override;

private:
    void parse();
    void rebuildOverlay();
    void setStep(int step, double frac = 1);  // step: bu hareket yapılıyor / yapıldı
    void updateInfo();
    void fillIssues();
    void stopMaterial();
    bool saveAs();
    bool maySwitch();                 // değiştirilmiş kod kaybolmasın
    QVector3D view(const nc::Step &s, bool end, double frac = 1) const;

    NcCheckSetup m_s;
    nc::Program m_prog;
    std::vector<double> m_time;       // adım sonu süresi
    QStringList m_material;           // talaş kaldırma uyarıları
    QString m_name, m_saved;
    int m_step = -1;
    double m_now = 0;                 // oynatma süresi (sn)
    bool m_syncing = false, m_playing = false, m_hasMaterial = false;
    int m_toolShown = -1;

    NcView *m_code;
    Viewer *m_view;
    TimeBar *m_bar;
    QLabel *m_info, *m_state, *m_file;
    QListWidget *m_issues;
    QToolButton *m_play, *m_matBtn = nullptr;
    QComboBox *m_speed;
    QProgressBar *m_progress;
    QTimer *m_parseTimer, *m_playTimer, *m_matTimer;
    std::shared_ptr<std::atomic<bool>> m_cancel;
    std::shared_ptr<std::atomic<int>> m_percent;
    std::future<NcMaterialResult> m_job;
};

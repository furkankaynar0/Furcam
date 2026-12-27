#pragma once
// FurCam Torna ana penceresi: şerit (DOSYA, AYAR, UNSURLAR, İŞLEME, NC KOD), solda sekmeli paneller, torna çalışma alanı ve .tcam proje dosyası.
#include "JobArchiveDialog.h"
#include <QMainWindow>
#include <QByteArray>
#include <QString>

#include <functional>

class LatheWorkspace;
class Ribbon;
class QMenu;
class QDockWidget;
class Mesh;
class QAction;

class TornaWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit TornaWindow(QWidget *parent = nullptr);

    LatheWorkspace *lathe() const { return m_lathe; }
    bool openModel(const QString &path);       // STEP / IGES / STL
    bool openDrawing(const QString &path);     // DXF / DWG
    bool openProject(const QString &path);     // .tcam (ya da eski FurCAM .fcam içindeki torna işi)
    bool saveProjectTo(const QString &path);
    void newProject();
    void showRibbonPage(int page);
    // Ekran görüntüsü / tanıtım: örnek mil + işlemler (FURCAM_LATHE_* ortam değişkenleri)
    void latheDemo(double simFraction, int tab);
    // CI sınaması: tanıtım işi, unsur bul, .tcam kaydet / aç, karşılaştır. Dönen: hata sayısı
    int selfTest();
    class NcCheckDialog *openNcCheck(const QString &file = QString());
    class ProjectGuard *guard() const { return m_guard; }

protected:
    void closeEvent(QCloseEvent *e) override;

private:
    void buildRibbon();
    void buildFilePage();
    void buildLathePage();     // AYAR, UNSURLAR, İŞLEME, NC KOD (FurCam Freze düzeni)
    void buildQuickAccess();
    void onRibbonPage(int page);
    void paintBackground();
    void raisePanel(int panel);
    QMenu *makeThemeMenu();
    void applyTheme(int index);
    void updateWindowTitle();
    void updateSteps();  // üstteki adımların onay işaretleri
    bool maybeSave();                          // kaydedilmemiş değişiklik: sor. false: iptal
    bool onSaveProject(bool saveAs);
    archive::Hooks archiveHooks();
    bool openSampleJob();
    std::function<bool(const QString &, QString *)> projectWriter() const;
    void buildGuard();
    void onOpenProject();
    void onOpenModel();
    void onOpenDrawing();
    void onAbout();
    bool importFcam(const QString &path);
    bool loadCad(const QByteArray &data, const QString &suffix, Mesh &out);

    LatheWorkspace *m_lathe = nullptr;
    Ribbon *m_ribbon = nullptr;
    QDockWidget *m_docks[5] = {};
    bool m_syncPage = false;
    QString m_projectPath;
    QByteArray m_cadData;      // açık STEP / IGES (projeye gömülür)
    QString m_cadSuffix;
    bool m_modified = false;
    bool m_loading = false;
    class ProjectGuard *m_guard = nullptr;
    quint64 m_changeNo = 0;    // her değişiklikte artar (otomatik kayıt ve kayıt sorusu)
    bool m_recovering = false;
    QAction *m_aUndo = nullptr, *m_aRedo = nullptr;
    void updateUndoActions();
    int m_theme = 0;
};

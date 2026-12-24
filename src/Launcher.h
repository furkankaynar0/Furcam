#pragma once
// FurCam başlangıç ekranı (FurCam.exe): tek kısayol. Freze, Torna veya Tel Erozyon seçilir,
// seçilen program açılır, başlangıç ekranı açık kalır (Furkan 2026-12-24).
#include <QList>
#include <QPair>
#include <QString>
#include <QWidget>
#include <vector>

class QListWidget;
class QProcess;

class Launcher : public QWidget {
    Q_OBJECT
public:
    explicit Launcher(QWidget *parent = nullptr);
    ~Launcher() override;
    enum Mode { Freze = 0, Torna = 1, Tel = 2 };
    // Programı başlatır (args: açılacak dosya vb.); başlangıç ekranı açık kalır
    bool launch(int mode, const QStringList &args = {});
    // Dosyayı uzantısına göre doğru programda açar; belirsizse (STEP, DXF) sorar
    void openFile(const QString &path);
    static QString exePath(int mode);
    static int modeForFile(const QString &path);  // -1: belirsiz

    // Sınama (FurCam --selftest): son dosyalar listesi her pencere boyunda durağan ve iki sütun mu. Hata sayısını döndürür
    int testFileList();

    void bringToFront();

protected:
    void changeEvent(QEvent *e) override;
    bool eventFilter(QObject *o, QEvent *e) override;

private:
    void applyStyle();
    void refresh();
    void queueThumbnail(const QString &path);
    void nextThumbnail();
    bool setThumbnail(const QString &path, const QString &png);
    void openProjectDialog();
    void openFromFolder(const QString &dir);
    static QString recentKey();  // son dosyalar listesi değişti mi
    QString m_recentKey;
    std::vector<class QPushButton *> m_cards;
    QListWidget *m_files = nullptr;
    QListWidget *m_dirs = nullptr;
    QList<QPair<QString, QString>> m_thumbQueue;  // sıradaki önizlemeler: (dosya, png)
    QProcess *m_thumbProc = nullptr;
    class Updater *m_updater = nullptr;
};

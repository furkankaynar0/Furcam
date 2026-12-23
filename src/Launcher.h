#pragma once
// FurCam başlangıç ekranı (FurCam.exe): tek kısayol. Freze, Torna veya Tel Erozyon seçilir,
// seçilen program bütün özellikleriyle açılır ve başlangıç ekranı kapanır.
#include <QList>
#include <QPair>
#include <QString>
#include <QWidget>

class QListWidget;
class QProcess;

class Launcher : public QWidget {
    Q_OBJECT
public:
    explicit Launcher(QWidget *parent = nullptr);
    ~Launcher() override;
    enum Mode { Freze = 0, Torna = 1, Tel = 2 };
    // Programı başlatır (args: açılacak dosya vb.); başarılıysa başlangıç ekranı kapanır
    bool launch(int mode, const QStringList &args = {});
    // Dosyayı uzantısına göre doğru programda açar; belirsizse (STEP, DXF) sorar
    void openFile(const QString &path);
    static QString exePath(int mode);
    static int modeForFile(const QString &path);  // -1: belirsiz

    // Sınama (FurCam --selftest): son dosyalar listesi her pencere boyunda durağan ve iki sütun mu. Hata sayısını döndürür
    int testFileList();

protected:
    bool eventFilter(QObject *o, QEvent *e) override;

private:
    void applyStyle();
    void refresh();
    void queueThumbnail(const QString &path);
    void nextThumbnail();
    bool setThumbnail(const QString &path, const QString &png);
    void openProjectDialog();
    void openFromFolder(const QString &dir);
    QListWidget *m_files = nullptr;
    QListWidget *m_dirs = nullptr;
    QList<QPair<QString, QString>> m_thumbQueue;  // sıradaki önizlemeler: (dosya, png)
    QProcess *m_thumbProc = nullptr;
    class Updater *m_updater = nullptr;
};

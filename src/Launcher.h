#pragma once
// FurCam başlangıç ekranı (FurCam.exe): tek kısayol. Freze, Torna veya Tel Erozyon seçilir,
// seçilen program bütün özellikleriyle açılır ve başlangıç ekranı kapanır.
#include <QWidget>

class QListWidget;

class Launcher : public QWidget {
    Q_OBJECT
public:
    explicit Launcher(QWidget *parent = nullptr);
    enum Mode { Freze = 0, Torna = 1, Tel = 2 };
    // Programı başlatır (args: açılacak dosya vb.); başarılıysa başlangıç ekranı kapanır
    bool launch(int mode, const QStringList &args = {});
    // Dosyayı uzantısına göre doğru programda açar; belirsizse (STEP, DXF) sorar
    void openFile(const QString &path);
    static QString exePath(int mode);
    static int modeForFile(const QString &path);  // -1: belirsiz

private:
    void refresh();
    void loadThumbnail(const QString &path);
    void openProjectDialog();
    void openFromFolder(const QString &dir);
    QListWidget *m_files = nullptr;
    QListWidget *m_dirs = nullptr;
};

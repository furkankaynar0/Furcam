#pragma once
// İş arşivi pencereleri (Freze, Torna, Tel ortak): arşive kaydet, arşivde ara ve aç
#include "JobArchive.h"

#include <QDialog>
#include <functional>

class QCheckBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QPushButton;
class ProjectGuard;

namespace archive {

struct Hooks {
    QString program;                            // freze / torna / tel
    QString suffix;                             // proje uzantısı
    ProjectGuard *guard = nullptr;
    std::function<QString(QString *ext)> nc;    // güncel NC kodu (boş: yok)
    std::function<bool(const QString &)> sheet; // tezgah kağıdı PDF (isteğe bağlı)
    std::function<QImage()> picture;            // proje dosyasından resim çıkmazsa
};

class SaveDialog : public QDialog {
    Q_OBJECT
public:
    SaveDialog(const Hooks &h, QWidget *window);
    bool run(Save *out, QString *error);  // alanlardaki bilgiyle arşive yazar
    void fill(const Info &i);

private:
    void refresh();
    Hooks m_h;
    QWidget *m_window;
    std::vector<Job> m_jobs;
    QLineEdit *m_customer, *m_part, *m_revision, *m_note;
    QCheckBox *m_nc, *m_sheet = nullptr;
    QLabel *m_state;
    QPushButton *m_ok;
};

class BrowseDialog : public QDialog {
    Q_OBJECT
public:
    BrowseDialog(const Hooks &h, QWidget *window);
    void search(const QString &words);
    int count() const;
    const Save *current() const;
    bool openCurrent();  // kaydın kopyası açılır, arşivdeki dosya değişmez

private:
    void reload();
    void showJob();
    void showSave();
    void changeRoot();
    void removeCurrent();
    Hooks m_h;
    QWidget *m_window;
    std::vector<Job> m_all, m_jobs;
    QLineEdit *m_search;
    QLabel *m_root, *m_picture, *m_head, *m_note, *m_empty;
    QListWidget *m_list, *m_saves, *m_files;
    QPushButton *m_open, *m_folder, *m_delete;
};

void saveCurrent(const Hooks &h, QWidget *window);
void browse(const Hooks &h, QWidget *window);

}  // namespace archive

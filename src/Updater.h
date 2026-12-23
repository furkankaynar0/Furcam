#pragma once
#include "UpdateInfo.h"

#include <QDialog>
#include <QObject>

class QLabel;
class QMenu;
class QNetworkAccessManager;
class QNetworkReply;
class QProgressBar;
class QPushButton;

// Yeni sürüm haberi: açılışta GitHub'daki son yayına bakar (hiçbir bilgi göndermez), yenisi varsa haber verir;
// tek düğmeyle indirir, dosyayı doğrular, kurulumu başlatıp programı kapatır.
class Updater : public QObject {
    Q_OBJECT
public:
    explicit Updater(QWidget *window);
    // Dişli menüsüne "Yeni sürüm" bölümü ekler
    void addTo(QMenu *menu);
    // Kendiliğinden denetim (ayarla kapatılabilir; sınama / ekran görüntüsü çalışmalarında yapılmaz)
    void startQuietly();
    void check(bool manual);
    void openDialog();
    void feed(const QByteArray &json, bool manual);  // yanıtı işler (sınama da kullanır)
    const updates::Release &release() const { return m_rel; }
    static bool enabled();

signals:
    void available(const QString &version);

private:
    QWidget *m_window;
    QNetworkAccessManager *m_net = nullptr;
    updates::Release m_rel;
    bool m_busy = false;
};

class UpdateDialog : public QDialog {
    Q_OBJECT
public:
    UpdateDialog(const updates::Release &r, QWidget *window, QWidget *parent);
    ~UpdateDialog() override;

private:
    void download();
    void finished();
    void fail(const QString &why);
    updates::Release m_rel;
    QWidget *m_window;
    QNetworkAccessManager *m_net = nullptr;
    QNetworkReply *m_reply = nullptr;
    class QSaveFile *m_file = nullptr;
    class QCryptographicHash *m_hash = nullptr;
    qint64 m_got = 0;
    QProgressBar *m_bar;
    QLabel *m_state;
    QPushButton *m_go, *m_later;
};

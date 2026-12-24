#pragma once
// Kaydedilmemiş iş koruması (Freze, Torna, Tel ortak):
//  - Kapatırken / başka dosya açarken "Kaydedilsin mi?" sorusu
//  - Otomatik kayıt: değişen iş belirli aralıkla ayrı bir kurtarma dosyasına yazılır (kullanıcının dosyasına dokunmaz)
//  - Program çökerse ya da elektrik giderse sonraki açılışta geri yükleme
// Kurtarma dosyaları: %LOCALAPPDATA%\FurCAM\FurCAM\otomatik\<program>-<benzersiz>.<uzantı> + .json (asıl dosyanın yolu, saat)
#include <QByteArray>
#include <QObject>
#include <QString>

#include <functional>
#include <future>
#include <memory>

class QLockFile;
class QTimer;
class QWidget;

class ProjectGuard : public QObject {
    Q_OBJECT
public:
    struct Hooks {
        // İşin parmak izi. Boş iş (kaydedilecek bir şey yok) için boş dizi döner
        std::function<QByteArray()> fingerprint;
        // Arayüzde verinin kopyasını alır; dönen iş (dosyaya yazma) arka planda çalışır
        std::function<std::function<bool(const QString &)>()> writer;
        std::function<bool()> save;                    // Projeyi Kaydet; kullanıcı vazgeçerse false
        std::function<QString()> projectPath;          // asıl dosya (yoksa boş)
        std::function<QString()> displayName;
        std::function<bool(const QString &file, const QString &original)> restore;
        std::function<bool()> busy;                    // hesap sürerken otomatik kayıt bekler (isteğe bağlı)
    };
    // program: dosya adı öneki (freze / torna / tel), suffix: proje uzantısı
    ProjectGuard(QWidget *window, const QString &program, const QString &suffix, Hooks hooks);
    ~ProjectGuard() override;

    const Hooks &hooks() const { return m_h; }  // iş arşivi ve hata bildirimi aynı yazma / açma işlevlerini kullanır
    void markSaved();             // şu anki durum kayıtlı sayılır
    void markUnsaved();           // geri yüklenen iş: kaydedilene kadar değişmiş sayılır
    bool isModified() const;
    // Değişiklik varsa sorar: true devam, false vazgeçildi. Sınama / ekran görüntüsü çalışmalarında sormaz
    bool maybeSave();
    // Önceki oturumdan kalan işi önerir; geri yüklendiyse true
    bool offerRecovery();
    // Pencere kapanıyor: kurtarma dosyası silinir
    void closed();

    void setInterval(int seconds);  // 0: otomatik kayıt kapalı
    static int savedInterval();     // ayarlardaki süre (sn), varsayılan 120
    static void setSavedInterval(int seconds);

    // Dişli menüsü için: kapalı / 1 / 2 / 5 / 10 dakika
    class QMenu *makeMenu(QWidget *parent);

    bool autoSaveNow(bool wait = false);  // değişiklik varsa hemen yazar (sınama ve zamanlayıcı)
    QString autoFile() const { return m_file; }
    static QString folder();
    // Sahibi çalışmayan kurtarma dosyaları (en yeni önce)
    QStringList orphans() const;
    void removeAuto(const QString &file) const;

signals:
    void autoSaved(const QString &time);
    void modifiedChanged(bool modified);

private:
    bool startSession();
    void tick();
    static bool unattended();  // --shot / --selftest / FURCAM_NO_SAVE_PROMPT

    QWidget *m_window;
    QString m_program, m_suffix, m_file;
    Hooks m_h;
    QByteArray m_saved, m_auto;
    bool m_forced = false, m_lastModified = false, m_closed = false;
    std::unique_ptr<QLockFile> m_lock;
    QTimer *m_timer = nullptr, *m_titleTimer = nullptr;
    std::future<bool> m_job;
};

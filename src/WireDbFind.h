#pragma once
// Tezgahın kesim koşulu veritabanını (Sodick.mdb, Mitsubishi.mdb) bu bilgisayarda arar ve kendiliğinden alır.
// Tablo FurCam'e gömülmez: her bilgisayarda kendi dosyasından okunur, asıl dosyaya dokunulmaz.
#include <QObject>
#include <QProcess>
#include <QStringList>
#include <atomic>
#include <functional>
#include <memory>

class QThread;

namespace wiredb {

QString csvPath(bool sodick);              // aktarılmış tablo (FURCAM_TELDB: sınama)
bool ready(const QString &csv, bool sodick = true);  // tablo var ve sütunları tam (açı telafisi, hız, Sodick'te BSA)
QStringList roots();                       // önce masaüstü (CLAUDE klasörü başta), sonra EdgeCAM klasörleri
// Kökleri sırayla, sığdan derine gezer; ilk bulunan dosya. stop: vazgeç
QString find(const QString &name, const QStringList &roots, const std::function<bool()> &stop = {});
QProcess *startExport(const QString &mdb, const QString &out, bool sodick, QObject *parent);  // Windows dışında nullptr
bool exported(QProcess *p, QString *log = nullptr);

class Finder : public QObject {
    Q_OBJECT
public:
    explicit Finder(QObject *parent = nullptr) : QObject(parent) {}
    ~Finder() override;
    void start(const QStringList &where = roots());  // eksik ya da eski tabloları arka planda arar
signals:
    void found(bool sodick, const QString &file);
    void done(bool sodick, bool ok);
    void finished();

private:
    void next();
    void importFile(bool sodick, const QString &mdb);
    QStringList m_roots;
    QList<bool> m_todo;
    QThread *m_thread = nullptr;
    QProcess *m_proc = nullptr;
    std::shared_ptr<std::atomic_bool> m_stop = std::make_shared<std::atomic_bool>(false);
};

}

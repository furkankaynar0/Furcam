#include "Updater.h"
#include "Art.h"

#include <QAction>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QHBoxLayout>
#include <QLabel>
#include <QMainWindow>
#include <QMenu>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkProxyFactory>
#include <QNetworkReply>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QStatusBar>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <algorithm>

namespace {
const char *kFeed = "https://api.github.com/repos/furkankaynar0/furcam/releases/latest";

QNetworkRequest request(const QUrl &url) {
    QNetworkRequest q(url);
    q.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("FurCam"));
    q.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    q.setTransferTimeout(30000);
    return q;
}
}  // namespace

Updater::Updater(QWidget *window) : QObject(window), m_window(window) {}

bool Updater::enabled() { return QSettings().value(QStringLiteral("update/auto"), true).toBool(); }

void Updater::addTo(QMenu *menu) {
    menu->addAction(art::line(QStringLiteral("download")), QStringLiteral("Yeni sürüm var mı?"), this, [this] { check(true); });
    QAction *a = menu->addAction(QStringLiteral("Açılışta yeni sürüme bak"));
    a->setCheckable(true);
    a->setChecked(enabled());
    connect(a, &QAction::toggled, this, [](bool on) { QSettings().setValue(QStringLiteral("update/auto"), on); });
}

void Updater::startQuietly() {
    const QStringList args = QCoreApplication::arguments();
    if (!enabled() || args.contains(QStringLiteral("--selftest")) || args.contains(QStringLiteral("--shot"))) return;
    // Üç saatte bir sorulur; arada son yanıt kullanılır
    QSettings s;
    const QDateTime last = s.value(QStringLiteral("update/time")).toDateTime();
    const qint64 age = last.isValid() ? last.secsTo(QDateTime::currentDateTime()) : -1;
    if (age >= 0 && age < 3 * 3600) return feed(s.value(QStringLiteral("update/reply")).toByteArray(), false);
    QTimer::singleShot(1500, this, [this] { check(false); });
}

void Updater::check(bool manual) {
    if (m_busy) return;
    m_busy = true;
    if (!m_net) {
        QNetworkProxyFactory::setUseSystemConfiguration(true);  // iş yerindeki vekil sunucu ayarı
        m_net = new QNetworkAccessManager(this);
    }
    QNetworkReply *r = m_net->get(request(QUrl(QLatin1String(kFeed))));
    connect(r, &QNetworkReply::finished, this, [this, r, manual] {
        m_busy = false;
        r->deleteLater();
        if (r->error() != QNetworkReply::NoError) {
            if (manual) QMessageBox::information(m_window, QStringLiteral("Yeni sürüm"), QStringLiteral("Sürüm bilgisi alınamadı. İnternet bağlantısına bakın.\n\n%1").arg(r->errorString()));
            return;
        }
        const QByteArray json = r->readAll();
        QSettings s;
        s.setValue(QStringLiteral("update/time"), QDateTime::currentDateTime());
        s.setValue(QStringLiteral("update/reply"), json);
        feed(json, manual);
    });
}

void Updater::feed(const QByteArray &json, bool manual) {
    updates::Release r;
    if (updates::parseRelease(json, r) && updates::isNewer(r.version, QCoreApplication::applicationVersion())) {
        const bool first = m_rel.version != r.version;
        m_rel = r;
        if (first) {
            emit available(r.version);
            if (auto *mw = qobject_cast<QMainWindow *>(m_window)) {
                auto *b = new QPushButton(art::line(QStringLiteral("download")), QStringLiteral("Yeni sürüm: %1").arg(r.version));
                b->setObjectName(QStringLiteral("updateButton"));
                b->setFlat(true);
                b->setFocusPolicy(Qt::NoFocus);
                b->setCursor(Qt::PointingHandCursor);
                b->setToolTip(r.notes.join('\n'));
                connect(b, &QPushButton::clicked, this, [this] { openDialog(); });
                mw->statusBar()->addPermanentWidget(b);
            }
        }
        if (manual) openDialog();
        return;
    }
    if (manual) QMessageBox::information(m_window, QStringLiteral("Yeni sürüm"), QStringLiteral("En yeni sürümü kullanıyorsunuz (%1).").arg(QCoreApplication::applicationVersion()));
}

void Updater::openDialog() {
    if (m_rel.version.isEmpty()) return;
    auto *d = new UpdateDialog(m_rel, m_window, m_window);
    d->setAttribute(Qt::WA_DeleteOnClose);
    d->setWindowModality(Qt::WindowModal);
    d->show();
}

UpdateDialog::UpdateDialog(const updates::Release &r, QWidget *window, QWidget *parent) : QDialog(parent), m_rel(r), m_window(window) {
    setWindowTitle(QStringLiteral("Yeni sürüm"));
    setMinimumWidth(460);
    auto *v = new QVBoxLayout(this);
    v->setSpacing(10);
    auto *t = new QLabel(QStringLiteral("FurCam %1 hazır").arg(r.version));
    t->setStyleSheet(QStringLiteral("font-family: '%1'; font-size: 24px; font-weight: bold;").arg(art::condensed()));
    v->addWidget(t);
    QString text = QStringLiteral("Sizdeki sürüm: %1. İndirme %2 MB.").arg(QCoreApplication::applicationVersion()).arg(double(r.size) / 1e6, 0, 'f', 0);
    for (const QString &n : r.notes) text += QStringLiteral("\n• ") + n;
    auto *l = new QLabel(text);
    l->setTextFormat(Qt::PlainText);
    l->setWordWrap(true);
    v->addWidget(l);
    m_bar = new QProgressBar;
    m_bar->setRange(0, 1000);
    m_bar->hide();
    v->addWidget(m_bar);
    m_state = new QLabel(QStringLiteral("Kurulumdan önce program kapanır, kaydedilmemiş iş varsa sorulur. Ayarlarınız ve takım deponuz yerinde kalır."));
    m_state->setWordWrap(true);
    v->addWidget(m_state);
    auto *h = new QHBoxLayout;
    auto *page = new QPushButton(QStringLiteral("Sürüm sayfası"));
    connect(page, &QPushButton::clicked, this, [this] { QDesktopServices::openUrl(QUrl(m_rel.page)); });
    m_later = new QPushButton(QStringLiteral("Sonra"));
    m_go = new QPushButton(QStringLiteral("İndir ve kur"));
    m_go->setObjectName(QStringLiteral("ok"));
    m_go->setDefault(true);
    h->addWidget(page);
    h->addStretch(1);
    h->addWidget(m_later);
    h->addWidget(m_go);
    v->addLayout(h);
    connect(m_later, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_go, &QPushButton::clicked, this, [this] { download(); });
}

UpdateDialog::~UpdateDialog() {
    if (m_reply) {
        m_reply->disconnect(this);
        m_reply->abort();
    }
    delete m_file;  // tamamlanmamış indirme silinir
    delete m_hash;
}

void UpdateDialog::fail(const QString &why) {
    if (m_reply) {
        m_reply->disconnect(this);
        m_reply->abort();
        m_reply->deleteLater();
        m_reply = nullptr;
    }
    delete m_file;
    m_file = nullptr;
    m_bar->hide();
    m_state->setText(why);
    m_go->setText(QStringLiteral("Yeniden dene"));
    m_go->setEnabled(true);
}

void UpdateDialog::download() {
#ifndef Q_OS_WIN
    QDesktopServices::openUrl(QUrl(m_rel.page));
    return;
#endif
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::TempLocation);
    delete m_file;
    m_file = new QSaveFile(QDir(dir).filePath(QStringLiteral("FurCAM-Setup-v%1.exe").arg(m_rel.version)));
    if (!m_file->open(QIODevice::WriteOnly)) return fail(QStringLiteral("Dosya yazılamadı: %1").arg(m_file->errorString()));
    delete m_hash;
    m_hash = new QCryptographicHash(QCryptographicHash::Sha256);
    m_got = 0;
    if (!m_net) {
        QNetworkProxyFactory::setUseSystemConfiguration(true);
        m_net = new QNetworkAccessManager(this);
    }
    m_go->setEnabled(false);
    m_bar->setValue(0);
    m_bar->show();
    m_state->setText(QStringLiteral("İndiriliyor…"));
    m_reply = m_net->get(request(QUrl(m_rel.url)));
    connect(m_reply, &QNetworkReply::readyRead, this, [this] {
        const QByteArray part = m_reply->readAll();
        m_got += part.size();
        m_hash->addData(part);
        if (m_file->write(part) != part.size() || m_got > m_rel.size) return fail(QStringLiteral("İndirme yazılamadı. Diskte yer olduğuna bakın."));
        m_bar->setValue(int(1000.0 * double(m_got) / double(std::max<qint64>(1, m_rel.size))));
    });
    connect(m_reply, &QNetworkReply::finished, this, [this] { finished(); });
}

void UpdateDialog::finished() {
    if (!m_reply) return;
    if (m_reply->error() != QNetworkReply::NoError) return fail(QStringLiteral("İndirme yarım kaldı: %1").arg(m_reply->errorString()));
    m_reply->deleteLater();
    m_reply = nullptr;
    if (m_got != m_rel.size || m_hash->result().toHex() != m_rel.sha256) return fail(QStringLiteral("İnen dosya doğrulanamadı, kurulmadı. Yeniden deneyin."));
    const QString file = m_file->fileName();
    if (!m_file->commit()) return fail(QStringLiteral("Dosya yazılamadı."));
    m_state->setText(QStringLiteral("Kuruluyor…"));
    // Önce program kapanır; kullanıcı kaydetme sorusunda vazgeçerse kurulmaz
    QWidget *w = m_window;
    hide();
    if (!w->close()) {
        show();
        return fail(QStringLiteral("Program kapatılmadı, kurulum başlatılmadı."));
    }
    QProcess::startDetached(file, {QStringLiteral("/SILENT"), QStringLiteral("/NORESTART"), QStringLiteral("/GUNCELLE=1")});
    QCoreApplication::quit();
}

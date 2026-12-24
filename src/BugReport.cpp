#include "Trial.h"
#include "BugReport.h"
#include "Art.h"
#include "CrashGuard.h"
#include "SafeFile.h"
#include "Theme.h"
#include "ZipFile.h"

#include <QApplication>
#include <QBuffer>
#include <QCheckBox>
#include <QDateTime>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QLabel>
#include <QMainWindow>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScreen>
#include <QStandardPaths>
#include <QSysInfo>
#include <QTemporaryDir>
#include <QUrl>
#include <QVBoxLayout>

namespace bugreport {

QByteArray build(const Source &s, const QString &text, bool withProject, bool withScreen) {
    zipfile::Entries e;
    const QByteArray nl = "\r\n";
    auto plain = [](QString t) { return t.replace(QStringLiteral("\r\n"), QStringLiteral("\n")).replace(QLatin1Char('\n'), QStringLiteral("\r\n")).toUtf8(); };
    e.append({QStringLiteral("aciklama.txt"), plain(text.trimmed().isEmpty() ? QStringLiteral("(açıklama yazılmadı)") : text.trimmed()) + nl});
    QStringList info{QStringLiteral("Program: %1 %2").arg(s.program, QApplication::applicationVersion()),
                     QStringLiteral("Tarih: %1").arg(QDateTime::currentDateTime().toString(QStringLiteral("dd.MM.yyyy HH:mm:ss"))),
                     QStringLiteral("İşletim sistemi: %1 (%2)").arg(QSysInfo::prettyProductName(), QSysInfo::currentCpuArchitecture()),
                     QStringLiteral("Qt: %1").arg(QString::fromLatin1(qVersion())),
                     QStringLiteral("Ekran kartı: %1").arg(qApp->property("furcamGpu").toString().isEmpty() ? QStringLiteral("bilinmiyor") : qApp->property("furcamGpu").toString()),
                     QStringLiteral("Tema: %1").arg(currentTheme().name)};
    for (const QScreen *sc : QApplication::screens()) info << QStringLiteral("Ekran: %1 x %2, ölçek %3").arg(sc->size().width()).arg(sc->size().height()).arg(sc->devicePixelRatio());
    for (const trial::Item &i : trial::items())
        if (const trial::Result r = trial::result(i.id); r.state != trial::State::Untried)
            info << QStringLiteral("Tezgah denemesi, %1: %2 (%3) %4").arg(i.title, r.state == trial::State::Works ? QStringLiteral("çalıştı") : QStringLiteral("sorun var"), r.date.toString(QStringLiteral("dd.MM.yyyy")), r.note);
    e.append({QStringLiteral("bilgi.txt"), plain(info.join(QLatin1Char('\n'))) + nl});
    e.append({QStringLiteral("oturum.log"), CrashGuard::sessionLog()});
    const QByteArray crash = s.crash.isEmpty() ? CrashGuard::lastCrash() : s.crash.toUtf8();
    if (!crash.isEmpty()) e.append({QStringLiteral("cokme.log"), crash});
    if (withScreen && !s.screen.isNull()) {
        QByteArray png;
        QBuffer b(&png);
        b.open(QIODevice::WriteOnly);
        s.screen.save(&b, "PNG");
        e.append({QStringLiteral("ekran.png"), png});
    }
    if (withProject && s.project) {
        QTemporaryDir tmp;
        const QString p = tmp.filePath(QStringLiteral("proje.") + s.suffix);
        QFile f(p);
        if (tmp.isValid() && s.project(p) && f.open(QIODevice::ReadOnly)) e.append({QStringLiteral("proje.") + s.suffix, f.readAll()});
        else e.append({QStringLiteral("proje-yazilamadi.txt"), QByteArray("proje dosyasi yazilamadi") + nl});
    }
    return zipfile::pack(e);
}

Dialog::Dialog(Source s, QWidget *parent) : QDialog(parent), m_s(std::move(s)) {
    setWindowTitle(QStringLiteral("Hata Bildir"));
    setMinimumWidth(600);
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(16, 14, 16, 14);
    v->setSpacing(10);
    auto *h = new QLabel(QStringLiteral("Ne yaptınız, ne oldu?"));
    h->setStyleSheet(QStringLiteral("font-family: '%1'; font-weight: bold; font-size: 16px;").arg(art::condensed()));
    v->addWidget(h);
    m_text = new QPlainTextEdit;
    m_text->setObjectName(QStringLiteral("aciklama"));
    m_text->setPlaceholderText(QStringLiteral("ör. Cep kaba işlemini düzenleyip Tamam'a bastım, takım yolu cebin dışına çıktı."));
    m_text->setMinimumHeight(110);
    v->addWidget(m_text, 1);
    if (!m_s.screen.isNull()) {
        auto *pic = new QLabel;
        const double dpr = devicePixelRatioF();
        QPixmap pm = m_s.screen.scaled(QSize(560, 220) * dpr, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        pm.setDevicePixelRatio(dpr);
        pic->setPixmap(pm);
        pic->setAlignment(Qt::AlignCenter);
        v->addWidget(pic);
    }
    m_screen = new QCheckBox(QStringLiteral("Bu ekran görüntüsünü koy"));
    m_screen->setChecked(!m_s.screen.isNull());
    m_screen->setEnabled(!m_s.screen.isNull());
    makeSwitch(m_screen);
    v->addWidget(m_screen);
    m_project = new QCheckBox(m_s.project ? QStringLiteral("Açık projeyi koy (parça modeli ve işlemler)") : QStringLiteral("Açık proje yok"));
    m_project->setChecked(bool(m_s.project));
    m_project->setEnabled(bool(m_s.project));
    makeSwitch(m_project);
    v->addWidget(m_project);
    auto *note = new QLabel(QStringLiteral("Program kaydı, sürüm ve bilgisayar bilgisi de eklenir. Hepsi tek zip dosyası olur; program hiçbir yere göndermez, dosyayı siz iletirsiniz."));
    note->setWordWrap(true);
    v->addWidget(note);
    auto *box = new QDialogButtonBox;
    v->addWidget(box);
    QPushButton *ok = box->addButton(QStringLiteral("Dosyayı hazırla…"), QDialogButtonBox::ActionRole);
    ok->setObjectName(QStringLiteral("ok"));
    ok->setDefault(true);
    box->addButton(QStringLiteral("Vazgeç"), QDialogButtonBox::RejectRole)->setAutoDefault(false);
    connect(ok, &QPushButton::clicked, this, &Dialog::save);
    connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);
}

QByteArray Dialog::data() const { return build(m_s, m_text->toPlainText(), m_project->isChecked(), m_screen->isChecked()); }

void Dialog::save() {
    const QString desk = QStandardPaths::writableLocation(QStandardPaths::DesktopLocation);
    const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("Hata bildirimini kaydet"),
                                                      desk + QStringLiteral("/FurCam hata %1.zip").arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH.mm"))), QStringLiteral("Zip dosyası (*.zip)"));
    if (path.isEmpty()) return;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    QString err;
    const bool ok = safefile::write(path, data(), &err);
    QApplication::restoreOverrideCursor();
    if (!ok) {
        QMessageBox::warning(this, windowTitle(), err);
        return;
    }
    QMessageBox box(QMessageBox::Information, windowTitle(), QStringLiteral("Dosya hazır, bunu iletin:\n%1").arg(QDir::toNativeSeparators(path)), QMessageBox::NoButton, this);
    QPushButton *show = box.addButton(QStringLiteral("Klasörü aç"), QMessageBox::ActionRole);
    box.setDefaultButton(box.addButton(QStringLiteral("Tamam"), QMessageBox::AcceptRole));
    box.exec();
    if (box.clickedButton() == show) QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(path).absolutePath()));
    accept();
}

void open(QMainWindow *window, const QString &program, const QString &suffix, std::function<bool(const QString &)> project, const QString &crash) {
    Source s{program, suffix, std::move(project), window->grab(), crash};
    Dialog d(std::move(s), window);
    d.exec();
}

void offerCrash(QMainWindow *window, const QString &program, const QString &crash) {
    QMessageBox box(QMessageBox::Warning, QStringLiteral("%1 önceki oturumda beklenmedik şekilde kapandı").arg(program),
                    QStringLiteral("Çökme kaydı saklandı. Hata bildirimi hazırlarsanız nedeni bulunabilir. Kaydedilmemiş iş varsa birazdan geri yükleme sorulur."), QMessageBox::NoButton, window);
    QPushButton *rep = box.addButton(QStringLiteral("Hata bildirimi hazırla…"), QMessageBox::ActionRole);
    box.setDefaultButton(box.addButton(QStringLiteral("Devam et"), QMessageBox::AcceptRole));
    box.setDetailedText(crash);
    box.exec();
    if (box.clickedButton() != rep) return;
    Dialog d(Source{program, QString(), {}, QPixmap(), crash}, window);
    d.exec();
}

}  // namespace bugreport

// FurCam Tel Erozyon: DXF / DWG çiziminden tel erozyon programı (Sodick VZ300L, Mitsubishi FX30)
#include "BackupMenu.h"
#include "BugReport.h"
#include "CrashGuard.h"
#include "ProjectGuard.h"
#include "TelWindow.h"
#include "WireDialog.h"
#include "WireSimDialog.h"

#include <QApplication>
#include <QIcon>
#include <QMessageBox>
#include <QTimer>

int main(int argc, char *argv[]) {
    QApplication app(argc, argv);
    // Ayarlar (tema, tel koşulları) FurCam Freze ile ortak
    QApplication::setApplicationName(QStringLiteral("FurCAM"));
    QApplication::setOrganizationName(QStringLiteral("FurCAM"));
    QApplication::setApplicationDisplayName(QStringLiteral("FurCam Tel Erozyon"));
    QApplication::setApplicationVersion(QStringLiteral(FURCAM_VERSION));
    app.setStyle(QStringLiteral("Fusion"));
    app.setWindowIcon(QIcon(QStringLiteral(":/furcam-icon.png")));

    CrashGuard::install(QStringLiteral("tel-"));

    TelWindow w;
    w.show();
    backup::startDaily();

    const QStringList args = app.arguments();
    if (args.contains(QStringLiteral("--selftest"))) return w.selfTest();
    if (const int k = args.indexOf(QStringLiteral("--dbtest")); k >= 0 && k + 1 < args.size()) return w.databaseTest(args[k + 1]);
    if (!args.contains(QStringLiteral("--shot"))) QTimer::singleShot(1500, &w, [&w] { w.findDatabase(); });
    const QString crash = CrashGuard::pendingReport();
    if (!crash.isEmpty()) {
        bugreport::offerCrash(&w, QStringLiteral("FurCam Tel Erozyon"), crash);
    }

    if (w.guard()->offerRecovery()) return app.exec();

    // Komut satırı: FurCamTel.exe cizim.dxf | --sample
    if (args.size() >= 2 && args[1] == QLatin1String("--sample")) w.loadSample();
    else if (args.size() >= 2 && !args[1].startsWith(QLatin1String("--"))) w.openDrawing(args[1]);

    // Ekran görüntüsü: --shot dosya.png <şerit sekmesi: 0 DOSYA, 1 UNSURLAR> [ağaçta seçilecek grup]
    const int shot = args.indexOf(QStringLiteral("--shot"));
    if (shot >= 0 && shot + 2 < args.size()) {
        const QString file = args[shot + 1];
        w.showRibbonPage(args[shot + 2].toInt());
        if (shot + 3 < args.size()) w.selectFeatureGroup(args[shot + 3].toInt());
        if (qEnvironmentVariableIsSet("FURCAM_TABS")) w.wire()->setTabs(true);
        if (qEnvironmentVariableIsSet("FURCAM_TAPER")) w.wire()->setAxes(std::max(1, qEnvironmentVariableIntValue("FURCAM_TAPER")));  // 3: ağızlı matris
        if (const int demo = qEnvironmentVariableIntValue("FURCAM_TELDEMO"); demo > 0) w.contourDemo(demo);  // 1 konturlar, 2 paso sırası, 3 kontur ayarı, 4 delikler, 5 bağlama, 6 üst ve alt şekilden 4 eksen
        if (const QString nc = qEnvironmentVariable("FURCAM_NCCHECK"); !nc.isEmpty()) w.openNcCheck(nc == QLatin1String("1") ? QString() : nc);
        if (const double at = qEnvironmentVariable("FURCAM_WIRESIM").toDouble(); at > 0)  // simülasyon penceresi, süresinin bu oranında
            if (WireSimDialog *d = w.openSim()) {
                const QStringList opt = qEnvironmentVariable("FURCAM_WIRESIM_VIEW").split(QLatin1Char(','));
                d->setGlass(!opt.contains(QStringLiteral("kati")));
                d->setAngleColors(opt.contains(QStringLiteral("aci")));
                d->setLines(opt.contains(QStringLiteral("tum")) ? WireSimDialog::All : opt.contains(QStringLiteral("satir")) ? WireSimDialog::PerLine : WireSimDialog::Dense);
                for (int k = 1; k < 4; ++k)
                    if (opt.contains(QStringList{QStringLiteral("ust"), QStringLiteral("on"), QStringLiteral("sag")}[k - 1])) d->look(k);
                d->setFollow(opt.contains(QStringLiteral("izle")));
                d->showClamps(opt.contains(QStringLiteral("baglama")));
                d->setTime(d->total() * at);
                if (opt.contains(QStringLiteral("m00"))) d->advance(d->total());  // sıradaki duruşta kalır
                QTimer::singleShot(1500, d, [d, file] { d->grab().save(file + QStringLiteral(".sim.png")); });
            }
        QTimer::singleShot(qEnvironmentVariableIsSet("FURCAM_WIRESIM") ? 2500 : qEnvironmentVariableIsSet("FURCAM_NCCHECK") ? 7000 : 1200, &w, [&w, file] {
            w.grab().save(file);
            QApplication::quit();
        });
    }
    return app.exec();
}

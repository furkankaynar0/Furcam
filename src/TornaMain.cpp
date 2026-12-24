// FurCam Torna: CNC torna CAM programı (proje dosyası .tcam)
#include "BackupMenu.h"
#include "Theme.h"
#include "CrashGuard.h"
#include "ProjectGuard.h"
#include "TornaWindow.h"
#include "Viewer.h"

#include <QApplication>
#include <QIcon>
#include <QMessageBox>
#include <QSurfaceFormat>
#include <QTimer>

int main(int argc, char *argv[]) {
    QSurfaceFormat fmt;
    fmt.setVersion(3, 3);
    fmt.setProfile(QSurfaceFormat::CoreProfile);
    fmt.setDepthBufferSize(24);
    fmt.setSamples(4);
    QSurfaceFormat::setDefaultFormat(fmt);

    QApplication app(argc, argv);
    // Ayarlar (tema, taret, post) FurCam Freze ile aynı yerde: eski FurCAM ayarları korunur
    QApplication::setApplicationName(QStringLiteral("FurCAM"));
    QApplication::setOrganizationName(QStringLiteral("FurCAM"));
    QApplication::setApplicationDisplayName(QStringLiteral("FurCam Torna"));
    QApplication::setApplicationVersion(QStringLiteral(FURCAM_VERSION));
    app.setStyle(QStringLiteral("Fusion"));
    app.setWindowIcon(QIcon(QStringLiteral(":/furcam-torna-icon.png")));

    CrashGuard::install(QStringLiteral("torna-"));

    TornaWindow w;
    w.show();
    backup::startDaily();

    const QStringList args = app.arguments();
    const bool selftest = args.contains(QStringLiteral("--selftest"));
    const QString crash = CrashGuard::pendingReport();
    if (!crash.isEmpty() && !selftest) {
        QMessageBox box(QMessageBox::Warning, QStringLiteral("FurCam Torna önceki oturumda beklenmedik şekilde kapandı"),
                        QStringLiteral("Çökme kaydı aşağıda. 'Ayrıntılar'ı açıp kopyalayarak geliştiriciye iletirseniz sorunu bulabilirim.\n\n"
                                       "Kayıt dosyası: %LOCALAPPDATA%\\FurCAM\\FurCAM\\torna-crash.log.eski"),
                        QMessageBox::Ok, &w);
        box.setDetailedText(crash);
        box.exec();
    }

    if (!selftest && w.guard()->offerRecovery()) return app.exec();

    // Komut satırı: FurCamTorna.exe parca.tcam | parca.step | cizim.dxf | --lathe-demo [sim oranı] [sol sekme]
    if (args.size() >= 2 && args[1] == QLatin1String("--selftest")) {
        const int r = w.selfTest();
        return r;
    }
    if (args.size() >= 2 && args[1] == QLatin1String("--lathe-demo")) {
        w.latheDemo(args.size() >= 3 && !args[2].startsWith(QLatin1String("--")) ? args[2].toDouble() : -1,
                    args.size() >= 4 && !args[3].startsWith(QLatin1String("--")) ? args[3].toInt() : 1);
    } else if (args.size() >= 2 && !args[1].startsWith(QLatin1String("--"))) {
        const QString p = args[1];
        if (p.endsWith(QLatin1String(".tcam"), Qt::CaseInsensitive) || p.endsWith(QLatin1String(".fcam"), Qt::CaseInsensitive)) w.openProject(p);
        else if (p.endsWith(QLatin1String(".dxf"), Qt::CaseInsensitive) || p.endsWith(QLatin1String(".dwg"), Qt::CaseInsensitive)) w.openDrawing(p);
        else w.openModel(p);
    }

    // --save dosya.tcam: açılan / tanıtım işini projeye kaydet (sınama ve örnek dosya için)
    const int save = args.indexOf(QStringLiteral("--save"));
    if (save >= 0 && save + 1 < args.size()) w.saveProjectTo(args[save + 1]);

    // Ekran görüntüsü: --shot dosya.png <şerit sekmesi: 0 DOSYA, 1 TORNA>
    if (const QStringList o = qEnvironmentVariable("FURCAM_ORBIT").split(','); o.size() == 2)
        if (auto *v = w.findChild<Viewer *>()) v->orbit(o[0].toFloat(), o[1].toFloat());
    const int shot = args.indexOf(QStringLiteral("--shot"));
    if (shot >= 0 && shot + 2 < args.size()) {
        const QString file = args[shot + 1];
        w.showRibbonPage(args[shot + 2].toInt());
        if (const QString nc = qEnvironmentVariable("FURCAM_NCCHECK"); !nc.isEmpty()) w.openNcCheck(nc == QLatin1String("1") ? QString() : nc);
        QTimer::singleShot(200, &w, [&w] { openForShot(&w); });
        QTimer::singleShot(qEnvironmentVariableIsSet("FURCAM_NCCHECK") ? 7000 : 1500, &w, [&w, file] {
            w.grab().save(file);
            QApplication::quit();
        });
    }
    return app.exec();
}

#include "BackupMenu.h"
#include "Theme.h"
#include "CrashGuard.h"
#include "MainWindow.h"
#include "Viewer.h"
#include "ProjectGuard.h"

#include <QMessageBox>

#include <QApplication>
#include <QTimer>
#include <QIcon>
#include <QSurfaceFormat>

int main(int argc, char *argv[]) {
    // OpenGL 3.3 core profil iste (Windows'ta güncel ekran kartı sürücüleri destekler)
    QSurfaceFormat fmt;
    fmt.setVersion(3, 3);
    fmt.setProfile(QSurfaceFormat::CoreProfile);
    fmt.setDepthBufferSize(24);
    fmt.setSamples(4);
    QSurfaceFormat::setDefaultFormat(fmt);

    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("FurCAM"));
    QApplication::setOrganizationName(QStringLiteral("FurCAM"));
    QApplication::setApplicationDisplayName(QStringLiteral("FurCam Freze"));
    QApplication::setApplicationVersion(QStringLiteral(FURCAM_VERSION));
    app.setStyle(QStringLiteral("Fusion"));
    app.setWindowIcon(QIcon(QStringLiteral(":/furcam-icon.png")));

    CrashGuard::install();

    MainWindow w;
    w.show();
    backup::startDaily();

    const bool selftest = QApplication::arguments().contains(QStringLiteral("--selftest"));
    // Önceki oturum çökmüşse nedenini göster
    const QString crash = CrashGuard::pendingReport();
    if (!crash.isEmpty() && !selftest) {
        QMessageBox box(QMessageBox::Warning, QStringLiteral("FurCam Freze önceki oturumda beklenmedik şekilde kapandı"),
                        QStringLiteral("Çökme kaydı aşağıda. 'Ayrıntılar'ı açıp kopyalayarak geliştiriciye iletirseniz sorunu bulabilirim.\n\n"
                                       "Kayıt dosyası: %LOCALAPPDATA%\\FurCAM\\FurCAM\\crash.log.eski"),
                        QMessageBox::Ok, &w);
        box.setDetailedText(crash);
        box.exec();
    }

    // Çökme / elektrik kesintisinden kalan iş: geri yüklenirse komut satırındaki dosya açılmaz
    if (!selftest && w.guard()->offerRecovery()) return app.exec();

    // Komut satırı: FurCamFreze.exe model.stl  veya  FurCAM.exe --test 0
    const QStringList args = app.arguments();
    if (args.size() >= 2 && args[1] == QLatin1String("--selftest"))
        return w.selfTest();
    if (args.size() >= 3 && args[1] == QLatin1String("--test"))
        w.loadTestPart(args[2].toInt());
    else if (args.size() >= 2 && args[1] == QLatin1String("--demo")) {
        w.loadTestPart(0);
        w.addDemoOperations();
    } else if (args.size() >= 2 && args[1] == QLatin1String("--demo-features")) {
        // Unsur tanıtımı: kalıp plakası, cebe adaptif kaba + deliklere otomatik delik programı
        w.loadTestPart(3);
        w.addFeatureDemo();
        if (qEnvironmentVariableIsSet("FURCAM_FACES")) w.faceDemo(true);
    } else if (args.size() >= 3 && args[1] == QLatin1String("--demo-model")) {
        // Modelleme tanıtımı: 1 çizim, 2 yükseltme, 3 bitmiş parça, 0 boş sayfa
        if (const QStringList wh = qEnvironmentVariable("FURCAM_WIN").split(QLatin1Char('x')); wh.size() == 2) w.resize(wh[0].toInt(), wh[1].toInt());
        w.openModeler(args[2].toInt());
    } else if (args.size() >= 2 && args[1] == QLatin1String("--yeni")) {
        // FurCam başlangıç ekranında Freze seçildi: doğrudan boş çalışma alanı
        w.showWorkspace();
    } else if (args.size() >= 3 && args[1] == QLatin1String("--relief")) {
        // Fotoğraftan kabartma: --relief foto.jpg (pencereyi açar)  veya  --relief-auto foto.jpg (varsayılanlarla)
        w.openPhotoRelief(args[2], true);
    } else if (args.size() >= 3 && args[1] == QLatin1String("--relief-auto")) {
        w.openPhotoRelief(args[2], false);
    } else if (args.size() >= 2 && args[1].endsWith(QLatin1String(".fcam"), Qt::CaseInsensitive))
        w.openProject(args[1]);
    else if (args.size() >= 2 && args[1].endsWith(QLatin1String(".dxf"), Qt::CaseInsensitive))
        w.openDxf(args[1]);
    else if (args.size() >= 2 && !args[1].startsWith(QLatin1String("--")))
        w.openModel(args[1]);

    // --save dosya.fcam: açılan / tanıtım işini projeye kaydet (sınama ve örnek dosya için)
    const int save = args.indexOf(QStringLiteral("--save"));
    if (save >= 0 && save + 1 < args.size()) w.saveProjectTo(args[save + 1]);

    // Ekran görüntüsü (belgeler ve CI için): --shot dosya.png <sekme> [sonraki argümanlar yukarıdaki gibi]
    const int shot = args.indexOf(QStringLiteral("--shot"));
    if (shot >= 0 && shot + 2 < args.size()) {
        const QString file = args[shot + 1];
        if (const QStringList wh = qEnvironmentVariable("FURCAM_WIN").split(QLatin1Char('x')); wh.size() == 2) w.resize(wh[0].toInt(), wh[1].toInt());
        w.showRibbonPage(args[shot + 2].toInt());
        if (qEnvironmentVariableIsSet("FURCAM_SNAPDEMO")) w.snapDemo();
        if (qEnvironmentVariableIsSet("FURCAM_STRATSHOT")) w.strategyManager();
        if (qEnvironmentVariableIsSet("FURCAM_AUTOPROG")) w.onAutoDrillHoles();
        if (qEnvironmentVariableIsSet("FURCAM_ROTDEMO")) w.rotaryDemo(qEnvironmentVariableIntValue("FURCAM_ROTDEMO"));
        if (qEnvironmentVariableIsSet("FURCAM_UNDERCUT")) w.undercutDemo();
        if (qEnvironmentVariableIsSet("FURCAM_BACKGROUND")) w.backgroundDemo();
        if (qEnvironmentVariableIsSet("FURCAM_REVISE")) w.reviseDemo();
        if (qEnvironmentVariableIsSet("FURCAM_PATHEDIT")) w.pathEditDemo(qEnvironmentVariableIntValue("FURCAM_PATHEDIT"));
        // FURCAM_MEASURE="x,y,z,dx,dy,dz;...": ölçme aracı bu ışınlarla tıklanmış gibi
        if (const QString ms = qEnvironmentVariable("FURCAM_MEASURE"); !ms.isEmpty())
            for (Viewer *v : w.findChildren<Viewer *>()) {
                v->setMeasure(true);
                for (const QString &r : ms.split(';')) {
                    const QStringList n = r.split(',');
                    if (n.size() == 6) v->measureAt(QVector3D(n[0].toFloat(), n[1].toFloat(), n[2].toFloat()), QVector3D(n[3].toFloat(), n[4].toFloat(), n[5].toFloat()));
                }
            }
        if (qEnvironmentVariableIsSet("FURCAM_SETUP2")) w.setupDemo();  // ikinci bağlama örneği
        if (const QStringList g = qEnvironmentVariable("FURCAM_LAYOUT").split('x'); g.size() == 4) {  // çoklu parça: 3x2x240x190
            PartLayout l;
            l.kind = PartLayout::Grid;
            l.nx = g[0].toInt(); l.ny = g[1].toInt(); l.dx = g[2].toDouble(); l.dy = g[3].toDouble();
            w.setPartLayout(l);
        }
        if (qEnvironmentVariableIsSet("FURCAM_SIMAT")) w.simulateDemo(qEnvironmentVariable("FURCAM_SIMAT").toDouble());
        // FURCAM_ORBIT=<dx>,<dy>: görünüm fareyle bu kadar piksel sürüklenmiş gibi döner
        if (const QStringList o = qEnvironmentVariable("FURCAM_ORBIT").split(','); o.size() == 2)
            if (auto *v = w.findChild<Viewer *>()) v->orbit(o[0].toFloat(), o[1].toFloat());
        if (const QString nc = qEnvironmentVariable("FURCAM_NCCHECK"); !nc.isEmpty()) w.openNcCheck(nc == QLatin1String("1") ? QString() : nc);
        QTimer::singleShot(200, &w, [&w] { openForShot(&w); });
        QTimer::singleShot(qEnvironmentVariableIsSet("FURCAM_SNAPDEMO") ? 2500 : qEnvironmentVariableIsSet("FURCAM_NCCHECK") ? 7000 : qEnvironmentVariableIsSet("FURCAM_SHOTMS") ? qEnvironmentVariableIntValue("FURCAM_SHOTMS") : 1500, &w, [&w, file] {
            w.grab().save(file);
            QApplication::quit();
        });
    }
    return app.exec();
}

#include "MainWindow.h"

#include <QApplication>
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
    QApplication::setApplicationVersion(QStringLiteral(FURCAM_VERSION));
    app.setStyle(QStringLiteral("Fusion"));
    app.setWindowIcon(QIcon(QStringLiteral(":/furcam-icon.png")));

    MainWindow w;
    w.show();

    // Komut satırı: FurCAM.exe model.stl  veya  FurCAM.exe --test 0
    const QStringList args = app.arguments();
    if (args.size() >= 3 && args[1] == QLatin1String("--test"))
        w.loadTestPart(args[2].toInt());
    else if (args.size() >= 2 && args[1] == QLatin1String("--demo")) {
        w.loadTestPart(0);
        w.addDemoOperations();
    } else if (args.size() >= 2 && args[1] == QLatin1String("--demo-features")) {
        // Unsur tanıtımı: kalıp plakası, cebe adaptif kaba + deliklere otomatik delik programı
        w.loadTestPart(3);
        w.addFeatureDemo();
    } else if (args.size() >= 2 && args[1].endsWith(QLatin1String(".dxf"), Qt::CaseInsensitive))
        w.openDxf(args[1]);
    else if (args.size() >= 2)
        w.openModel(args[1]);

    return app.exec();
}

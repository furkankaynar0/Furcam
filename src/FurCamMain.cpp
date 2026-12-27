// FurCam (tek kısayol): başlangıç ekranı. Freze, Torna veya Tel Erozyon seçilir; seçilen program açılır.
// FurCam.exe dosya.fcam / dosya.tcam: doğrudan ilgili programda açar.
#include "DialogUndo.h"
#include "Launcher.h"
#include "Theme.h"
#include "Thumbnail.h"

#include <QApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QIcon>
#include <QLocalServer>
#include <QLocalSocket>
#include <QSettings>
#include <QTimer>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

int main(int argc, char *argv[]) {
    // Parça önizleme resmi (başlangıç ekranı ve Windows masaüstü çağırır): pencere açılmaz
    if (argc >= 2 && qstrcmp(argv[1], "--onizleme") == 0) {
        QCoreApplication core(argc, argv);
        const QStringList a = core.arguments();
        return a.size() >= 5 ? thumb::runCommand(a[2], a[3], a[4].toInt()) : 1;
    }

    QApplication app(argc, argv);
    dialogundo::install();
    QApplication::setApplicationName(QStringLiteral("FurCAM"));
    QApplication::setOrganizationName(QStringLiteral("FurCAM"));
    QApplication::setApplicationDisplayName(QStringLiteral("FurCam"));
    QApplication::setApplicationVersion(QStringLiteral(FURCAM_VERSION));
    app.setStyle(QStringLiteral("Fusion"));
    app.setWindowIcon(QIcon(QStringLiteral(":/furcam-icon.png")));
    {
        const auto &list = themes();
        int t = QSettings().value(QStringLiteral("ui/theme"), 0).toInt();
        if (t < 0 || t >= int(list.size())) t = 0;
        applyAppTheme(list[size_t(t)]);
    }

    Launcher w;
    const QStringList args = app.arguments();
    if (args.size() >= 2 && !args[1].startsWith(QLatin1String("--")) && Launcher::modeForFile(args[1]) >= 0)
        return w.launch(Launcher::modeForFile(args[1]), {args[1]}) ? 0 : 1;
    if (args.contains(QStringLiteral("--selftest"))) return w.testFileList() == 0 ? 0 : 1;

    // Tek başlangıç ekranı: açıkken kısayola yeniden basılırsa öndeki pencere o olur
    const QString channel = QStringLiteral("FurCamBaslangic-") + QString::fromLatin1(QCryptographicHash::hash(QDir::homePath().toUtf8(), QCryptographicHash::Sha1).toHex().left(12));
    QLocalServer server;
    if (!args.contains(QStringLiteral("--shot"))) {
        QLocalSocket s;
        s.connectToServer(channel);
        if (s.waitForConnected(300)) {
#ifdef Q_OS_WIN
            AllowSetForegroundWindow(ASFW_ANY);
#endif
            s.write("goster");
            s.waitForBytesWritten(500);
            if (s.waitForReadyRead(1500)) return 0;  // açık olan yanıt vermezse yeni pencere açılır
        }
        QLocalServer::removeServer(channel);
        server.listen(channel);
        QObject::connect(&server, &QLocalServer::newConnection, &w, [&server, &w] {
            while (QLocalSocket *c = server.nextPendingConnection()) {
                QObject::connect(c, &QLocalSocket::disconnected, c, &QObject::deleteLater);
                w.bringToFront();
                c->write("tamam");
                c->flush();
            }
        });
    }
    w.show();

    const int shot = args.indexOf(QStringLiteral("--shot"));
    if (shot >= 0 && shot + 1 < args.size()) {
        const QString file = args[shot + 1];
        QTimer::singleShot(800, &w, [&w, file] {
            w.grab().save(file);
            QApplication::quit();
        });
    }
    return app.exec();
}

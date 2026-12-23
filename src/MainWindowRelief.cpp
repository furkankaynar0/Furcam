// Fotoğraftan kabartma: pencere, model oluşturma ve hazır işlemler (MainWindow'un bu özelliğe ait kısmı)
#include "CrashGuard.h"
#include "MainWindow.h"
#include "PhotoReliefDialog.h"
#include "Viewer.h"

#include <QDoubleSpinBox>
#include <QFileInfo>
#include <QGuiApplication>
#include <QMessageBox>
#include <QStatusBar>
#include <QTimer>
#include <algorithm>
#include <cmath>

void MainWindow::onPhotoRelief() { openPhotoRelief(QString(), true); }

bool MainWindow::openPhotoRelief(const QString &imagePath, bool showDialog) {
    PhotoReliefSetup s;
    const ToolLibrary avail = planningTools();
    if (!showDialog && !imagePath.isEmpty()) {
        // Komut satırı / sınama: varsayılan ayarlarla, pencere göstermeden
        s = defaultPhotoReliefSetup(avail, PhotoReliefSetup::Relief);
        s.image = QImage(imagePath);
        s.path = imagePath;
        if (s.image.isNull()) return false;
        s.rp.heightMm = s.rp.widthMm * s.image.height() / std::max(1, s.image.width());
    } else {
        PhotoReliefDialog dlg(avail, imagePath, this);
        // Belge için ekran görüntüsü: FURCAM_RELIEFSHOT=dosya.png
        const QString shot = qEnvironmentVariable("FURCAM_RELIEFSHOT");
        if (!shot.isEmpty())
            QTimer::singleShot(900, &dlg, [&dlg, shot] {
                dlg.grab().save(shot);
                dlg.accept();
            });
        if (dlg.exec() != QDialog::Accepted) return false;
        s = dlg.setup();
    }
    if (s.mode != PhotoReliefSetup::ModelOnly) {  // depodan gelen takımların T numaralarını kullanıcı verir
        std::vector<int> numbers;
        if (s.addRough && s.mode == PhotoReliefSetup::Relief) numbers.push_back(s.roughTool);
        numbers.push_back(s.finishTool);
        std::map<int, int> given;
        if (!assignToolNumbers(avail, numbers, showDialog && !qEnvironmentVariableIsSet("FURCAM_RELIEFSHOT"), given)) return false;
        for (int *n : {&s.roughTool, &s.finishTool})
            if (const auto it = given.find(*n); it != given.end()) *n = it->second;
    }
    return applyPhotoRelief(s);
}

bool MainWindow::applyPhotoRelief(const PhotoReliefSetup &s) {
    CrashGuard::breadcrumb(QStringLiteral("Fotoğraftan kabartma: %1").arg(s.path));
    QString err;
    QGuiApplication::setOverrideCursor(Qt::WaitCursor);
    Mesh m = makeReliefMesh(s.image, s.rp, &err);
    QGuiApplication::restoreOverrideCursor();
    if (m.empty()) {
        if (!m_quiet) QMessageBox::warning(this, QStringLiteral("Kabartma oluşturulamadı"), err);
        return false;
    }
    m.name = QFileInfo(s.path).completeBaseName();
    if (m.name.isEmpty()) m.name = QStringLiteral("Kabartma");
    resetSetups();
    m_mesh = std::move(m);
    m_cadSnaps.clear();
    m_cadData.clear();
    m_cadSuffix.clear();
    simClose();
    m_showingSim = false;
    m_viewer->setMesh(m_mesh);
    // Kabartmada delik / cep unsuru aranmaz (binlerce küçük yüzey; anlamsız ve yavaş)
    m_featuresAll.clear();
    m_features.clear();
    m_featSel.clear();
    m_stock.manual = false;
    m_stock.useCustom = false;
    m_rotCenterSet = false;
    if (s.fitStock) {
        // Çerçeve modelde yoktur: kütük her yandan çerçeve kadar büyük (kesilmeyen kenar)
        m_offXY->setValue(std::max(0.0, s.rp.frameMm));
        m_offTop->setValue(0);
    }
    onStockChanged();
    m_viewer->setView(Viewer::View::Iso);

    int added = 0;
    if (s.mode != PhotoReliefSetup::ModelOnly) {
        const MachiningContext ctx = context();
        auto withCutting = [&](Operation &op) {
            if (const Tool *t = m_tools.find(op.p.toolNumber)) {
                const CuttingData c = suggestCutting(*t, m_material, m_maxRpm);
                op.p.rpm = c.rpm;
                op.p.feed = c.feed;
                op.p.plungeFeed = c.plungeFeed;
            }
            if (op.type == OpType::ParallelFinish) {
                // Her satır ayrı oluk / paso: satırlar arasında emniyet mesafesine kalkılır (videodaki gibi yuvarlak uçlu ayrı çizgiler)
                op.p.linkMethod = 1;
                op.p.shortLinkDist = 0;
            }
        };
        auto userCutting = [&](Operation &op) {
            if (s.rpm > 0) op.p.rpm = std::min(s.rpm, m_maxRpm);
            if (s.feed > 0) op.p.feed = s.feed;
            if (s.plungeFeed > 0) op.p.plungeFeed = s.plungeFeed;
        };
        const Tool *ft = m_tools.find(s.finishTool);
        const QString tName = ft ? (ft->name.isEmpty() ? toolTypeName(ft->type) : ft->name) : QString();
        std::vector<Operation> ops;
        if (s.addRough && s.mode == PhotoReliefSetup::Relief && m_tools.find(s.roughTool)) {
            Operation r;
            r.type = OpType::ZLevelRough;
            r.p = defaultParams(r.type, ctx);
            r.p.toolNumber = s.roughTool;
            r.p.allowance = std::max(0.15, s.stepMm * 0.5);
            r.p.stepDown = std::min(1.5, s.rp.depthMm);
            r.p.resolution = std::max(0.2, s.rp.resolution);
            r.name = QStringLiteral("Foto kabartma kaba T%1").arg(s.roughTool);
            withCutting(r);
            ops.push_back(r);
        }
        for (int pass = 0; pass < (s.crossPass && s.mode == PhotoReliefSetup::Relief ? 2 : 1); ++pass) {
            Operation f;
            f.type = OpType::ParallelFinish;
            f.p = defaultParams(f.type, ctx);
            f.p.toolNumber = s.finishTool;
            f.p.allowance = 0;
            f.p.slopeMode = 0;
            const double dia = ft ? std::max(0.1, ft->diameter) : 6.0;
            f.p.stepOverPct = std::clamp(s.stepMm / dia * 100.0, 0.1, 100.0);
            // Ayrıntı için ince ızgara (yan pasodan ve model çözünürlüğünden ince olmasın gerek yok)
            f.p.resolution = std::clamp(std::min(s.rp.resolution, s.stepMm) * 0.5, 0.05, 0.25);
            f.p.angleDeg = ((s.direction + pass) % 2) ? 90 : 0;
            f.name = s.mode == PhotoReliefSetup::VLines ? QStringLiteral("Foto gravür %1").arg(tName)
                                                        : QStringLiteral("Foto kabartma bitirme %1%2").arg(tName, pass ? QStringLiteral(" (çapraz)") : QString());
            withCutting(f);
            userCutting(f);
            ops.push_back(f);
        }
        pushUndo(QStringLiteral("Foto kabartma işlemleri eklendi"));
        for (Operation &op : ops) {
            computeOp(op);
            if (m_lastCancelled) break;
            m_ops.push_back(op);
            ++added;
        }
        m_selectedOp = m_ops.empty() ? -1 : static_cast<int>(m_ops.size()) - 1;
    }
    refreshFeatureTree();
    refreshTree();
    refreshOverlay();
    updateInfo();
    statusBar()->showMessage(QStringLiteral("Kabartma oluşturuldu: %1 x %2 mm, derinlik %3 mm, %4 üçgen, %5 işlem eklendi")
                                 .arg(s.rp.widthMm, 0, 'f', 1)
                                 .arg(s.rp.heightMm, 0, 'f', 1)
                                 .arg(s.rp.depthMm, 0, 'f', 2)
                                 .arg(m_mesh.triangles.size())
                                 .arg(added));
    return true;
}

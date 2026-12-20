#include "LatheWorkspace.h"
// Proje dosyası (.fcam): model, çizim, kütük / sıfır, takımlar, işlemler ve takım yolları tek dosyada.
#include "MainWindow.h"
#include "CadImport.h"
#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QTemporaryDir>
#include <QJsonArray>
#include <cstring>
#include "ProjectIO.h"
#include "Viewer.h"

#include <QAbstractButton>
#include <QApplication>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QMessageBox>
#include <QRadioButton>
#include <QSettings>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStatusBar>
#include <set>

namespace {
const QString kFilter = QStringLiteral("FurCam Freze projesi (*.fcam)");
}

void MainWindow::updateWindowTitle() {
    QString t = QStringLiteral("FurCam Freze %1").arg(QApplication::applicationVersion());
    if (!m_projectPath.isEmpty()) t = QFileInfo(m_projectPath).fileName() + QStringLiteral(" - ") + t;
    setWindowTitle(t);
}

bool MainWindow::saveProjectTo(const QString &path) {
    ProjectData d;
    d.mesh = m_mesh;
    d.drawing = m_drawing;
    d.stock = m_stock;
    d.machine = m_machine;
    d.featOpts = m_featOpts;
    d.material = static_cast<int>(m_material);
    d.maxRpm = m_maxRpm;
    d.ops = m_ops;
    // Yalnız işlemlerde kullanılan takımlar + etkin takım (dosya küçük kalsın, açınca takım numaraları aynı kalsın)
    std::set<int> used;
    for (const Operation &op : m_ops) used.insert(op.p.toolNumber);
    used.insert(m_activeTool);
    for (const Tool &t : m_tools.tools)
        if (used.count(t.number)) d.tools.tools.push_back(t);
    d.settings[QStringLiteral("activeTool")] = m_activeTool;
    if (!m_cadSnaps.empty()) {
        // STEP/IGES tam yakalama noktaları: x y z tür, float dizisi (base64)
        QByteArray b;
        b.reserve(int(m_cadSnaps.size() * 16));
        for (const cadimport::CadPoint &c : m_cadSnaps) {
            const float v[4] = {c.p.x(), c.p.y(), c.p.z(), float(c.kind)};
            b.append(reinterpret_cast<const char *>(v), sizeof v);
        }
        d.settings[QStringLiteral("cadSnaps")] = QString::fromLatin1(b.toBase64());
    }
    if (!m_cadData.isEmpty()) {
        // Asıl STEP/IGES yüzeyleri projede saklanır (sıkıştırılmış)
        d.settings[QStringLiteral("cadSuffix")] = m_cadSuffix;
        d.settings[QStringLiteral("cadData")] = QString::fromLatin1(qCompress(m_cadData, 6).toBase64());
        QJsonArray xf;
        const float *mm = m_mesh.surfaceXf.constData();  // sütun sıralı
        for (int k = 0; k < 16; ++k) xf.append(double(mm[k]));
        d.settings[QStringLiteral("cadXf")] = xf;
    }
    QString err;
    if (!saveProject(path, d, &err)) {
        QMessageBox::warning(this, QStringLiteral("Proje kaydedilemedi"), err);
        return false;
    }
    m_projectPath = path;
    updateWindowTitle();
    QSettings().setValue(QStringLiteral("project/lastDir"), QFileInfo(path).absolutePath());
    statusBar()->showMessage(QStringLiteral("Proje kaydedildi: %1 (%2 işlem)").arg(QFileInfo(path).fileName()).arg(m_ops.size()), 6000);
    addRecent(path);
    return true;
}

void MainWindow::onSaveProject(bool saveAs) {
    if (m_mesh.empty() && m_drawing.empty() && m_ops.empty()) {
        QMessageBox::information(this, QStringLiteral("Proje"), QStringLiteral("Kaydedilecek bir şey yok: önce model ya da çizim açın."));
        return;
    }
    QString path = m_projectPath;
    if (saveAs || path.isEmpty()) {
        QString base = !m_mesh.name.isEmpty() ? m_mesh.name : (!m_drawing.name.isEmpty() ? m_drawing.name : QStringLiteral("proje"));
        base = QFileInfo(base).completeBaseName();
        const QString dir = QSettings().value(QStringLiteral("project/lastDir")).toString();
        path = QFileDialog::getSaveFileName(this, QStringLiteral("Projeyi kaydet"), dir.isEmpty() ? base + QStringLiteral(".fcam") : dir + QLatin1Char('/') + base + QStringLiteral(".fcam"), kFilter);
        if (path.isEmpty()) return;
        if (!path.endsWith(QStringLiteral(".fcam"), Qt::CaseInsensitive)) path += QStringLiteral(".fcam");
    }
    saveProjectTo(path);
}

void MainWindow::onOpenProject() {
    const QString dir = QSettings().value(QStringLiteral("project/lastDir")).toString();
    const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("Proje aç"), dir, kFilter);
    if (!path.isEmpty()) openProject(path);
}

bool MainWindow::openProject(const QString &path) {
    ProjectData d;
    QString err;
    if (!loadProject(path, d, &err)) {
        QMessageBox::warning(this, QStringLiteral("Proje açılamadı"), err);
        return false;
    }
    simClose();
    m_showingSim = false;
    m_mesh = std::move(d.mesh);
    m_cadSnaps.clear();
    m_cadSuffix = d.settings.value(QStringLiteral("cadSuffix")).toString();
    m_cadData = m_cadSuffix.isEmpty() ? QByteArray() : qUncompress(QByteArray::fromBase64(d.settings.value(QStringLiteral("cadData")).toString().toLatin1()));
    if (m_cadData.isEmpty()) m_cadSuffix.clear();
    // Gerçek yüzeyler: kaynak STEP/IGES yeniden okunur, kaydedilen konum dönüşümü uygulanır
    if (!m_cadData.isEmpty() && cadimport::available()) {
        QTemporaryDir tmp;
        const QString src = tmp.filePath(QStringLiteral("model.") + m_cadSuffix);
        QFile f(src);
        Mesh cm;
        std::vector<cadimport::CadPoint> pts;
        if (tmp.isValid() && f.open(QIODevice::WriteOnly) && f.write(m_cadData) == m_cadData.size()) {
            f.close();
            if (cadimport::load(src, cm, 0.01, nullptr, &pts)) {
                const QJsonArray xf = d.settings.value(QStringLiteral("cadXf")).toArray();
                if (xf.size() == 16) {
                    float v[16];
                    for (int k = 0; k < 16; ++k) v[k] = float(xf[k].toDouble());
                    const QMatrix4x4 M = QMatrix4x4(v).transposed();  // v sütun sıralı kaydedildi
                    cm.transform(M);
                }
                cm.name = m_mesh.name;
                if (cm.triangles.size() == m_mesh.triangles.size()) {
                    m_mesh = std::move(cm);
                    m_cadSnaps = std::move(pts);  // dosya koordinatında; ekranda surfaceXf ile taşınır
                }
            }
        }
    }
    {
        const QByteArray b = m_cadSnaps.empty() ? QByteArray::fromBase64(d.settings.value(QStringLiteral("cadSnaps")).toString().toLatin1()) : QByteArray();
        for (int i = 0; i + 16 <= b.size(); i += 16) {
            float v[4];
            std::memcpy(v, b.constData() + i, sizeof v);
            m_cadSnaps.push_back({QVector3D(v[0], v[1], v[2]), int(v[3])});
        }
    }
    m_drawing = std::move(d.drawing);
    m_stock = d.stock;
    m_machine = d.machine;
    m_featOpts = d.featOpts;
    m_material = static_cast<MaterialGroup>(d.material);
    m_maxRpm = d.maxRpm;
    // Takımlar: projedeki takımlar bu oturumda geçerli (numaralar işlemlerle eşleşir); kütüphanenin diğerleri korunur.
    // Kütüphane dosyası değiştirilmez.
    ToolLibrary lib = d.tools;
    std::set<int> have;
    for (const Tool &t : lib.tools) have.insert(t.number);
    for (const Tool &t : m_tools.tools)
        if (!have.count(t.number)) lib.tools.push_back(t);
    std::sort(lib.tools.begin(), lib.tools.end(), [](const Tool &a, const Tool &b) { return a.number < b.number; });
    m_tools = std::move(lib);
    m_ops = std::move(d.ops);
    clearUndo();  // yeni proje: geçmiş sıfırlanır
    m_activeTool = d.settings.value(QStringLiteral("activeTool")).toInt();
    m_selectedOp = -1;

    // Unsurlar aynı seçeneklerle yeniden bulunur (işlemlerdeki unsur numaraları aynı kalır)
    recomputeFeatures();

    // Arayüzü ayarlarla eşle (işlemleri "değişti" saymadan)
    {
        const QSignalBlocker b1(m_offXY), b2(m_offTop), b3(m_offBottom), b4(m_materialCombo), b5(m_maxRpmSpin);
        m_offXY->setValue(m_stock.offsetXY);
        m_offTop->setValue(m_stock.offsetTop);
        m_offBottom->setValue(m_stock.offsetBottom);
        if (m_stockShape) {
            const QSignalBlocker b1(m_stockShape), b2(m_stockDia);
            m_stockShape->setCurrentIndex(std::clamp(m_stock.shape, 0, 1));
            m_stockDia->setValue(m_stock.diameter);
            m_stockDia->setEnabled(m_stock.shape == 1);
            if (m_stockInner) {
                const QSignalBlocker b3(m_stockInner);
                m_stockInner->setValue(m_stock.innerDiameter);
                m_stockInner->setEnabled(m_stock.shape == 1);
            }
        }
        if (m_rotary) {
            const QSignalBlocker b1(m_rotary), b2(m_rotAuto), b3(m_rotY), b4(m_rotZ);
            m_rotary->setChecked(m_stock.rotary);
            m_rotAuto->setChecked(m_stock.rotAuto);
            m_rotY->setValue(m_stock.rotY);
            m_rotZ->setValue(m_stock.rotZ);
            m_rotAuto->setEnabled(m_stock.rotary);
            m_rotY->setEnabled(m_stock.rotary && !m_stock.rotAuto);
            m_rotZ->setEnabled(m_stock.rotary && !m_stock.rotAuto);
        }
        m_materialCombo->setCurrentIndex(static_cast<int>(m_material));
        m_maxRpmSpin->setValue(m_maxRpm);
    }
    if (m_gridXY.size() == 9 && m_gridZ.size() == 3) {
        for (auto *b : m_gridXY) {
            const QSignalBlocker bl(b);
            b->setChecked(false);
        }
        for (auto *b : m_gridZ) {
            const QSignalBlocker bl(b);
            b->setChecked(false);
        }
        const int row = 2 - std::clamp(m_stock.gridY, 0, 2), col = std::clamp(m_stock.gridX, 0, 2);
        {
            const QSignalBlocker bl(m_gridXY[size_t(row * 3 + col)]);
            m_gridXY[size_t(row * 3 + col)]->setChecked(true);
        }
        const QSignalBlocker bl(m_gridZ[size_t(2 - std::clamp(m_stock.gridZ, 0, 2))]);
        m_gridZ[size_t(2 - std::clamp(m_stock.gridZ, 0, 2))]->setChecked(true);
    }
    if (m_refPartBtn && m_refStock) {
        const QSignalBlocker a(m_refPartBtn), b(m_refStock);
        m_refPartBtn->setChecked(m_stock.refPart);
        m_refStock->setChecked(!m_stock.refPart);
    }
    m_viewer->setMesh(m_mesh);
    const Bounds mb = modelBounds();
    showWorkspace();
    addRecent(path);
    m_viewer->setStock(m_stock.box(mb));
    m_viewer->setStockCylinder(m_stock.shape == 1, m_stock.shape == 1 ? m_stock.innerDiameter : 0.0);
    m_viewer->setOrigin(mb.valid ? m_stock.originPoint(mb) : QVector3D());
    m_viewer->setView(Viewer::View::Iso);
    refreshTree();
    refreshOverlay();
    updateInfo();
    m_projectPath = path;
    updateWindowTitle();
    QSettings().setValue(QStringLiteral("project/lastDir"), QFileInfo(path).absolutePath());
    int ready = 0;
    for (const Operation &op : m_ops)
        if (!op.dirty && !op.path.empty()) ++ready;
    statusBar()->showMessage(QStringLiteral("Proje açıldı: %1 — %2 işlem, %3 tanesi hesaplı (NC kodu doğrudan kaydedilebilir)")
                                 .arg(QFileInfo(path).fileName())
                                 .arg(m_ops.size())
                                 .arg(ready) +
                             (d.settings.contains(QStringLiteral("lathe"))
                                  ? QStringLiteral(". Bu dosyadaki torna işi FurCam Torna'da açılır (Proje Aç ile bu .fcam dosyasını seçin).")
                                  : QString()));
    return true;
}

#include "LatheWorkspace.h"
// Proje dosyası (.fcam): model, çizim, kütük / sıfır, takımlar, işlemler ve takım yolları tek dosyada.
#include "MainWindow.h"
#include "CadImport.h"
#include "ModelWorkspace.h"
#include <QCheckBox>
#include <QCryptographicHash>
#include <QJsonDocument>
#include <QDoubleSpinBox>
#include <QFile>
#include <QTemporaryDir>
#include <QJsonArray>
#include <cstring>
#include "ProjectGuard.h"
#include "ProjectIO.h"
#include "Viewer.h"

#include <QAbstractButton>
#include <QApplication>
#include <QCloseEvent>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include "Ribbon.h"
#include <QMessageBox>
#include <QRadioButton>
#include <QSettings>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStatusBar>
#include <memory>
#include <set>

namespace {
const QString kFilter = QStringLiteral("FurCam Freze projesi (*.fcam)");
}

void MainWindow::updateWindowTitle() {
    QString t = QStringLiteral("FurCam Freze %1").arg(QApplication::applicationVersion());
    const QString star = m_guard && m_guard->isModified() ? QStringLiteral(" *") : QString();
    if (!m_projectPath.isEmpty()) t = QFileInfo(m_projectPath).fileName() + star + QStringLiteral(" - ") + t;
    else if (!star.isEmpty()) t = QStringLiteral("Adsız * - ") + t;
    setWindowTitle(t);
    m_ribbon->setFileName((m_projectPath.isEmpty() ? (m_mesh.empty() ? (m_drawing.empty() ? QString() : m_drawing.name) : m_mesh.name) : QFileInfo(m_projectPath).fileName()) + star);
}

// Kaydetmeden kapatma uyarısı + otomatik kayıt / kurtarma. İşlemi olmayan, kaydedilmemiş iş (yalnız model açık) sorulmaz
void MainWindow::buildGuard() {
    ProjectGuard::Hooks h;
    h.fingerprint = [this] {
        const bool model = m_modeler && !m_modeler->isEmpty();
        if (m_ops.empty() && m_projectPath.isEmpty() && !model) return QByteArray();
        if (m_modelerDirty) {
            m_modelerDirty = false;
            m_modelerHash = model ? QCryptographicHash::hash(QJsonDocument(m_modeler->toJson()).toJson(QJsonDocument::Compact), QCryptographicHash::Md5) : QByteArray();
        }
        return projectFingerprint(m_mesh, m_drawing, m_stock, m_machine, m_featOpts, static_cast<int>(m_material), m_maxRpm, m_tools, m_ops) + m_modelerHash;
    };
    h.writer = [this] {
        auto w = projectWriter();
        return [w](const QString &file) { return w(file, nullptr); };
    };
    h.save = [this] { return onSaveProject(false); };
    h.projectPath = [this] { return m_projectPath; };
    h.displayName = [this] {
        if (!m_projectPath.isEmpty()) return QFileInfo(m_projectPath).fileName();
        return !m_mesh.name.isEmpty() ? m_mesh.name : !m_drawing.name.isEmpty() ? m_drawing.name : QStringLiteral("Adsız iş");
    };
    h.busy = [this] { return m_simRunning || m_cancelFlag != nullptr; };
    h.restore = [this](const QString &file, const QString &original) {
        m_recovering = true;
        const bool ok = openProject(file);
        m_recovering = false;
        if (!ok) return false;
        m_projectPath = original;
        updateWindowTitle();
        statusBar()->showMessage(QStringLiteral("Otomatik kayıt geri yüklendi (%1 işlem). Projeyi Kaydet ile kalıcı yapın.").arg(m_ops.size()), 12000);
        return true;
    };
    m_guard = new ProjectGuard(this, QStringLiteral("freze"), QStringLiteral("fcam"), h);
    connect(m_guard, &ProjectGuard::modifiedChanged, this, [this] { updateWindowTitle(); });
}

void MainWindow::closeEvent(QCloseEvent *e) {
    if (m_simRunning || m_cancelFlag) {  // hesap sürüyor
        e->ignore();
        statusBar()->showMessage(QStringLiteral("Hesap sürüyor: bitince ya da iptal edince kapatın."), 5000);
        return;
    }
    if (m_guard && !m_guard->maybeSave()) {
        e->ignore();
        return;
    }
    if (m_guard) m_guard->closed();
    e->accept();
}

std::function<bool(const QString &, QString *)> MainWindow::projectWriter() const {
    auto data = std::make_shared<ProjectData>();
    ProjectData &d = *data;
    d.mesh = m_mesh;
    d.drawing = m_drawing;
    d.stock = m_stock;
    d.machine = m_machine;
    d.featOpts = m_featOpts;
    d.material = static_cast<int>(m_material);
    d.maxRpm = m_maxRpm;
    d.ops = m_ops;
    // Programdaki takımlar T numaralarıyla dosyada kalır; depo dosyaya karışmaz
    d.tools = m_tools;
    d.settings[QStringLiteral("activeTool")] = m_activeTool;
    if (m_modeler && !m_modeler->isEmpty()) d.settings[QStringLiteral("model")] = m_modeler->toJson();
    if (!m_modelerName.isEmpty()) d.settings[QStringLiteral("modelName")] = m_modelerName;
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
        QJsonArray xf;
        const float *mm = m_mesh.surfaceXf.constData();  // sütun sıralı
        for (int k = 0; k < 16; ++k) xf.append(double(mm[k]));
        d.settings[QStringLiteral("cadXf")] = xf;
    }
    return [data, cad = m_cadData, suffix = m_cadSuffix](const QString &path, QString *err) {
        if (!cad.isEmpty()) {
            // Asıl STEP/IGES yüzeyleri projede saklanır (sıkıştırılmış)
            data->settings[QStringLiteral("cadSuffix")] = suffix;
            data->settings[QStringLiteral("cadData")] = QString::fromLatin1(qCompress(cad, 6).toBase64());
        }
        return saveProject(path, *data, err);
    };
}

bool MainWindow::saveProjectTo(const QString &path) {
    QString err;
    if (!projectWriter()(path, &err)) {
        QMessageBox::warning(this, QStringLiteral("Proje kaydedilemedi"), err);
        return false;
    }
    m_projectPath = path;
    updateWindowTitle();
    QSettings().setValue(QStringLiteral("project/lastDir"), QFileInfo(path).absolutePath());
    statusBar()->showMessage(QStringLiteral("Proje kaydedildi: %1 (%2 işlem)").arg(QFileInfo(path).fileName()).arg(m_ops.size()), 6000);
    addRecent(path);
    if (m_guard) m_guard->markSaved();
    return true;
}

bool MainWindow::onSaveProject(bool saveAs) {
    if (m_modeler && !m_modeler->isSketching()) m_modeler->accept();  // açık ayar penceresi de kaydedilsin
    if (m_mesh.empty() && m_drawing.empty() && m_ops.empty() && (!m_modeler || m_modeler->isEmpty())) {
        QMessageBox::information(this, QStringLiteral("Proje"), QStringLiteral("Kaydedilecek bir şey yok: önce model ya da çizim açın."));
        return false;
    }
    QString path = m_projectPath;
    if (saveAs || path.isEmpty()) {
        QString base = !m_mesh.name.isEmpty() ? m_mesh.name : (!m_drawing.name.isEmpty() ? m_drawing.name : QStringLiteral("proje"));
        base = QFileInfo(base).completeBaseName();
        const QString dir = QSettings().value(QStringLiteral("project/lastDir")).toString();
        path = QFileDialog::getSaveFileName(this, QStringLiteral("Projeyi kaydet"), dir.isEmpty() ? base + QStringLiteral(".fcam") : dir + QLatin1Char('/') + base + QStringLiteral(".fcam"), kFilter);
        if (path.isEmpty()) return false;
        if (!path.endsWith(QStringLiteral(".fcam"), Qt::CaseInsensitive)) path += QStringLiteral(".fcam");
    }
    return saveProjectTo(path);
}

void MainWindow::onOpenProject() {
    if (m_guard && !m_guard->maybeSave()) return;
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
    // Takımlar: yalnız bu dosyadakiler. T numaraları her programın kendisinindir, depo ya da önceki iş karışmaz
    m_tools = std::move(d.tools);
    // Eski dosyalarda önceki takım (artık kaba) saklanmıyordu; o zamanki numara depodaki numaraydı
    for (const Operation &op : d.ops)
        for (int n : {op.p.toolNumber, op.type == OpType::RestRough ? op.p.refToolNumber : 0})
            if (n > 0 && !m_tools.find(n))
                if (const Tool *t = m_depot.find(n)) m_tools.tools.push_back(*t);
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
    if (!m_recovering) addRecent(path);
    m_viewer->setStock(m_stock.box(mb));
    m_viewer->setStockCylinder(m_stock.shape == 1, m_stock.shape == 1 ? m_stock.innerDiameter : 0.0);
    m_viewer->setOrigin(mb.valid ? m_stock.originPoint(mb) : QVector3D());
    m_viewer->setView(Viewer::View::Iso);
    refreshTree();
    refreshOverlay();
    updateInfo();
    m_projectPath = path;
    // Modelleme bölümünün çizimleri ve adımları
    const QJsonObject model = d.settings.value(QStringLiteral("model")).toObject();
    if (m_modeler) {
        m_modeler->load(model);
        m_modelerDirty = true;
        m_modelerName = d.settings.value(QStringLiteral("modelName")).toString();
    }
    const bool onlyModel = m_modeler && !model.isEmpty() && m_mesh.empty() && m_drawing.empty();
    updateWindowTitle();
    if (m_guard) m_guard->markSaved();
    if (onlyModel) openModeler();
    if (!m_recovering) QSettings().setValue(QStringLiteral("project/lastDir"), QFileInfo(path).absolutePath());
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

// Yüzey seçerek işleme: 3B ekranda yüzeye tıklama, seçimin işleme bağlanması
#include "FaceBar.h"
#include "ViewCard.h"
#include "FeatureMatch.h"
#include "MainWindow.h"
#include "RoughDialog.h"
#include "SurfaceSelect.h"
#include "TestParts.h"
#include "Viewer.h"

#include <QApplication>
#include <QCursor>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QStatusBar>
#include <QToolButton>


void MainWindow::startFaceSelect(int op) {
    if (m_mesh.empty()) {
        QMessageBox::information(this, QStringLiteral("Yüzey seç"), QStringLiteral("Önce bir model açın."));
        return;
    }
    if (m_showingSim) onShowModel();
    if (!m_faceBar) {
        m_faceBar = new FaceBar(m_viewer);
        connect(m_faceBar, &FaceBar::cancelled, this, &MainWindow::endFaceSelect);
        connect(m_faceBar, &FaceBar::clearAsked, this, [this] {
            std::fill(m_faces.mark.begin(), m_faces.mark.end(), 0);
            showFaceMarks();
        });
        connect(m_faceBar, &FaceBar::tangentsAsked, this, [this] {
            for (char kind : {char(1), char(2)})
                for (int f : facesel::tangents(m_mesh, m_faces.ids, markedFaces(kind)))
                    if (!m_faces.mark[size_t(f)]) m_faces.mark[size_t(f)] = kind;
            showFaceMarks();
        });
        connect(m_faceBar, &FaceBar::accepted, this, [this] {
            if (m_faces.op >= 0) {
                applyFacesToOp();
                return;
            }
            QMenu menu(this);
            for (auto [t, name] : std::initializer_list<std::pair<OpType, const char *>>{{OpType::ParallelFinish, "Paralel"},
                                                                                         {OpType::ZConstFinish, "Z seviye (dik yüzeyler)"},
                                                                                         {OpType::Scallop, "Sabit aralık"},
                                                                                         {OpType::SurfaceForm, "Yüzey formu (dik + yatık)"},
                                                                                         {OpType::FloorFinish, "Taban finiş (düz yüzeyler)"},
                                                                                         {OpType::CornerClean, "Köşe temizleme"},
                                                                                         {OpType::SpringPass, "Son paso"}})
                menu.addAction(QString::fromUtf8(name) + QStringLiteral("…"), this, [this, t = t] { onAddOperation(t); });
            menu.exec(m_faceBar->addButton()->mapToGlobal(QPoint(0, -menu.sizeHint().height() - 4)));
        });
    }
    std::fill(m_featSel.begin(), m_featSel.end(), 0);
    updateFeatureSelectionInTree();
    m_faces.on = true;
    m_faces.setup = m_setup;
    m_faces.op = op >= 0 && op < int(m_ops.size()) ? op : -1;
    m_faces.ids = facesel::faceIds(m_mesh);
    m_faces.mark.assign(m_faces.ids.empty() ? 0 : size_t(*std::max_element(m_faces.ids.begin(), m_faces.ids.end())) + 1, 0);
    double clear = OpParams().guardClear;
    if (m_faces.op >= 0) {
        const OpParams &p = m_ops[size_t(m_faces.op)].p;
        clear = p.guardClear;
        for (int f : p.faces)
            if (f >= 0 && f < int(m_faces.mark.size())) m_faces.mark[size_t(f)] = 1;
        for (int f : p.guardFaces)
            if (f >= 0 && f < int(m_faces.mark.size())) m_faces.mark[size_t(f)] = 2;
    }
    m_faceBar->open(clear, m_faces.op >= 0);
    showFaceMarks();
    refreshOverlay();
    updateViewCard();
}

void MainWindow::endFaceSelect() {
    if (!m_faces.on) return;
    m_faces = {};
    m_faceBar->hide();
    m_viewer->setFaceColors({});
    refreshOverlay();
    updateViewCard();
}

std::vector<int> MainWindow::markedFaces(char kind) const {
    std::vector<int> out;
    for (size_t k = 0; k < m_faces.mark.size(); ++k)
        if (m_faces.mark[k] == kind) out.push_back(int(k));
    return out;
}

void MainWindow::showFaceMarks() {
    std::vector<QVector3D> colors(m_faces.ids.size(), Viewer::kMeshColor);
    for (size_t k = 0; k < colors.size(); ++k) {
        const char m = m_faces.mark[size_t(m_faces.ids[k])];
        if (m) colors[k] = m == 1 ? facesel::kWorkColor : facesel::kGuardColor;
    }
    m_viewer->setFaceColors(std::move(colors));
    m_faceBar->setCounts(int(markedFaces(1).size()), int(markedFaces(2).size()));
}

void MainWindow::toggleFace(int triangle, bool guard) {
    if (!m_faces.on || triangle < 0 || size_t(triangle) >= m_faces.ids.size()) return;
    const char kind = guard ? 2 : 1;
    char &m = m_faces.mark[size_t(m_faces.ids[size_t(triangle)])];
    m = m == kind ? 0 : kind;
    showFaceMarks();
}

void MainWindow::applyFacesToOp() {
    const int idx = m_faces.op;
    if (idx < 0 || idx >= int(m_ops.size())) return endFaceSelect();
    UndoState before = snapshot(QStringLiteral("\"%1\" yüzeyleri").arg(m_ops[size_t(idx)].name));
    Operation op = m_ops[size_t(idx)];
    op.p.faces = markedFaces(1);
    op.p.guardFaces = markedFaces(2);
    op.p.guardClear = m_faceBar->guardClear();
    endFaceSelect();
    if (!backgroundOn()) computeOp(op, idx);
    commitUndo(std::move(before));
    m_ops[size_t(idx)] = std::move(op);
    if (backgroundOn()) queueCompute(size_t(idx));
    m_selectedOp = idx;
    refreshTree();
    refreshOverlay();
    updateInfo();
}

void MainWindow::remapFaces(const Mesh &before, const Mesh &after, std::vector<Operation> &ops) const {
    if (std::none_of(ops.begin(), ops.end(), [](const Operation &o) { return !o.p.faces.empty() || !o.p.guardFaces.empty(); })) return;
    const auto a = facesel::describe(before, facesel::faceIds(before)), b = facesel::describe(after, facesel::faceIds(after));
    for (Operation &o : ops) {
        o.p.faces = facesel::remap(o.p.faces, a, b);
        o.p.guardFaces = facesel::remap(o.p.guardFaces, a, b);
    }
}

void MainWindow::faceDemo(bool guard) {
    // Tanıtım / sınama: en büyük çukur taban ve ona teğet yüzeyler; istenirse çevre duvarlar korunur
    startFaceSelect();
    const auto info = facesel::describe(m_mesh, m_faces.ids);
    const float top = m_mesh.bounds().max.z();
    int best = -1;
    for (size_t k = 0; k < info.size(); ++k)
        if (info[k].normal.z() > 0.99f && info[k].center.z() < top - 0.5f && (best < 0 || info[k].area > info[size_t(best)].area)) best = int(k);
    if (best < 0) return;
    m_faces.mark[size_t(best)] = 1;
    if (guard)
        for (size_t k = 0; k < info.size(); ++k)
            if (std::abs(info[k].normal.z()) < 0.01f && std::abs(info[k].box.min.z() - info[size_t(best)].center.z()) < 0.05f &&
                info[k].center.x() > info[size_t(best)].box.min.x() - 1 && info[k].center.x() < info[size_t(best)].box.max.x() + 1 &&
                info[k].center.y() > info[size_t(best)].box.min.y() - 1 && info[k].center.y() < info[size_t(best)].box.max.y() + 1)
                m_faces.mark[k] = 2;
    showFaceMarks();
    if (qEnvironmentVariable("FURCAM_FACES") == QLatin1String("2")) {  // seçimle hesaplanmış yol
        Operation op;
        op.type = OpType::ParallelFinish;
        op.name = QStringLiteral("Cep tabanı paralel");
        op.p = defaultParams(op.type, context());
        for (const Tool &t : m_tools.tools)
            if (t.type == ToolType::BallEndMill) op.p.toolNumber = t.number;
        op.p.stepOverPct = 25;
        m_ops.assign(1, op);
        m_faces.op = 0;
        applyFacesToOp();
    }
}

void MainWindow::faceSelfTest(int &failures) {
    auto check = [&](bool ok, const char *why) {
        if (ok) return;
        ++failures;
        fprintf(stderr, "SELFTEST yüzey seçimi: %s\n", why);
    };
    m_ops.clear();
    loadTestPart(3);
    resize(1400, 900);
    faceDemo(true);
    check(m_faces.on && markedFaces(1).size() == 1 && markedFaces(2).size() == 8, "yüzeyler bulunamadı");
    // Ekrandan tıklama: üstten bakışta cebin ortası
    m_viewer->setView(Viewer::View::Top);
    m_viewer->fitAll();
    const int floor = markedFaces(1).empty() ? -1 : markedFaces(1)[0];
    QVector3D hit;
    int tri = -1;
    for (int y = 10; y < m_viewer->height() && tri < 0; y += 6)
        for (int x = 10; x < m_viewer->width() && tri < 0; x += 6)
            if (m_viewer->pick(QPoint(x, y), hit, &tri) && (tri < 0 || m_faces.ids[size_t(tri)] != floor)) tri = -1;
    check(tri >= 0, "tıklanan yüzey bulunamadı");
    toggleFace(tri, false);
    check(markedFaces(1).empty(), "ikinci tıklama seçimi kaldırmadı");
    toggleFace(tri, false);
    check(markedFaces(1) == std::vector<int>{floor}, "tıklama yüzeyi seçmedi");
    Operation op;
    op.type = OpType::ParallelFinish;
    op.name = QStringLiteral("Cep tabanı");
    op.p = defaultParams(op.type, context());
    for (const Tool &t : m_tools.tools)
        if (t.type == ToolType::BallEndMill) op.p.toolNumber = t.number;
    op.p.stepOverPct = 20;
    op.p.faces = {-1};
    m_ops.push_back(op);
    check(!computeOp(m_ops[0]) && m_ops[0].path.empty(), "olmayan yüzeyde yol çıktı");
    m_faces.op = 0;
    applyFacesToOp();
    check(!m_faces.on && !m_ops[0].dirty && !m_ops[0].path.empty() && m_ops[0].p.faces == std::vector<int>{floor} && m_ops[0].p.guardFaces.size() == 8, "seçim işleme geçmedi");
    const double len = m_ops[0].path.feedLength();
    // Yeni sürümde cep derinleşti: yüzey yine bulunur, yol tüm modele yayılmaz
    const Mesh next = makeRevisedMoldPlate();
    const auto info = facesel::describe(next, facesel::faceIds(next));
    check(applyRevision(next, {}, {}, {}, false), "model yenilenemedi");
    check(m_ops[0].p.faces.size() == 1 && m_ops[0].p.faces[0] >= 0 && std::abs(info[size_t(m_ops[0].p.faces[0])].center.z() - 22.0f) < 0.1f, "yenilenen modelde yüzey bulunamadı");
    check(!m_ops[0].dirty && m_ops[0].path.feedLength() > 0.6 * len && m_ops[0].path.feedLength() < 1.6 * len, "yenilenen modelde yol");
    // Artık kaba, önceki işlem değişince eskir
    m_ops.clear();
    loadTestPart(3);
    Operation a;
    a.type = OpType::ZLevelRough;
    a.p = defaultParams(a.type, context());
    a.p.toolNumber = 1;
    a.p.stepDown = 3;
    m_ops.push_back(a);
    computeOp(m_ops[0]);
    Operation b = a;
    b.type = OpType::RestRough;
    b.p.toolNumber = 2;
    b.p.restSource = 1;
    m_ops.push_back(b);
    check(computeOp(m_ops[1]), "kalan malzemeden artık kaba");
    refreshTree();
    if (const QString dir = qEnvironmentVariable("FURCAM_DLGSHOT"); !dir.isEmpty()) {
        RoughDialog dlg(m_ops[1], context(), m_material, m_maxRpm, this);
        dlg.show();
        for (QToolButton *b : dlg.findChildren<QToolButton *>())
            if (b->text().trimmed() == QStringLiteral("Kütük")) b->click();
        QApplication::processEvents();
        dlg.grab().save(dir + QStringLiteral("/artik-kaba.png"));
    }
    check(!m_ops[1].dirty, "artık kaba boşuna eskidi");
    m_ops[0].p.stepDown = 4;
    computeOp(m_ops[0]);
    refreshTree();
    check(m_ops[1].dirty, "önceki işlem değişti, artık kaba eskimedi");
    m_ops.clear();
    refreshTree();
}

// Freze hesap süresi ölçümü: test parçalarında her 3D işlem varsayılan ayarlarla hesaplanır.
//   furcam_bench [sim] [işlem adı parçası]     ör. furcam_bench sim kaba
//   SOGUK=1   her işlem CL önbelleği boş başlar (tek işlemin gerçek süresi)
//   STEP=1    gerçek yüzeyli STEP kalıpta ölç (OpenCASCADE ile üretilir)
//   ESKI=1    bitirme işlemlerinde eski motor (pencere motoru yerine)
//   RESIM=klasör  simülasyondan kalan malzeme haritası (png);  YOLCSV=klasör  takım yolu dökümü (csv)
#include "HeightMap.h"
#include "Operations.h"
#include "Simulation.h"
#include "TestParts.h"
#include "CadImport.h"
#ifdef FURCAM_HAVE_OCCT
#include <BRepAlgoAPI_Cut.hxx>
#include <BRepAlgoAPI_Fuse.hxx>
#include <BRepPrimAPI_MakeBox.hxx>
#include <BRepPrimAPI_MakeCone.hxx>
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <BRepPrimAPI_MakeSphere.hxx>
#include <STEPControl_Writer.hxx>
#include <gp_Ax2.hxx>
#endif
#include "Tool.h"
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QImage>
#include <QColor>
#include <cstdio>
#include <cstring>
#include <cmath>

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    ToolLibrary lib = ToolLibrary::defaults();
    const bool sim = argc > 1 && std::strcmp(argv[1], "sim") == 0;
    const char *only = argc > 2 ? argv[2] : nullptr;
    struct O { OpType t; int tool; int strat; const char *name; };
    std::vector<O> ops = {{OpType::ZLevelRough, 1, 1, "kaba-paralel"}, {OpType::ZLevelRough, 1, 0, "kaba-forma"},
                          {OpType::AdaptiveRough, 1, 1, "adaptif"}, {OpType::RestRough, 13, 1, "artik"},
                          {OpType::ParallelFinish, 3, 1, "paralel"}, {OpType::ZConstFinish, 3, 1, "zsabit"},
                          {OpType::Scallop, 3, 1, "sabitaralik"}, {OpType::SurfaceForm, 3, 1, "yuzeyformu"},
                          {OpType::FloorFinish, 2, 1, "taban"}, {OpType::CornerClean, 4, 1, "kose"}};
    double total = 0;
    std::vector<int> parts = {0, 1, 2, 3, 4};
    Mesh stepMesh;
#ifdef FURCAM_HAVE_OCCT
    if (qEnvironmentVariableIsSet("STEP")) {
        // Gerçek yüzeyli (STEP) kalıp: küresel boşluk, silindirik cep, konik maça
        TopoDS_Shape sh = BRepPrimAPI_MakeBox(gp_Pnt(0, 0, 0), 160, 120, 40).Shape();
        sh = BRepAlgoAPI_Cut(sh, BRepPrimAPI_MakeSphere(gp_Pnt(50, 60, 58), 35).Shape()).Shape();
        sh = BRepAlgoAPI_Cut(sh, BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(120, 90, 28), gp_Dir(0, 0, 1)), 14, 20).Shape()).Shape();
        sh = BRepAlgoAPI_Fuse(sh, BRepPrimAPI_MakeCone(gp_Ax2(gp_Pnt(120, 35, 40), gp_Dir(0, 0, 1)), 18, 6, 12).Shape()).Shape();
        const QString path = QDir::tempPath() + QStringLiteral("/furcam_bench.step");
        STEPControl_Writer w;
        w.Transfer(sh, STEPControl_AsIs);
        w.Write(path.toUtf8().constData());
        QString err;
        if (!cadimport::load(path, stepMesh, 0.01, &err)) std::printf("STEP okunamadı: %s\n", qPrintable(err));
        parts = {100};
    }
#endif
    for (int pi : parts) {
        const TestPart part = TestPart(pi);
        const Mesh m = pi == 100 ? stepMesh : makeTestPart(part, 0.5);
        MachiningContext ctx;
        ctx.mesh = &m;
        ctx.tools = &lib;
        ctx.model = m.bounds();
        Stock s;
        s.offsetXY = 2;
        s.offsetTop = 1;
        ctx.stock = s.box(ctx.model);
        std::printf("== %s (%zu üçgen)\n", pi == 100 ? "STEP kalıp" : qPrintable(testPartNames().value(int(part))), m.triangles.size());
        for (const O &o : ops) {
            if (only && !std::strstr(o.name, only)) continue;
            Operation op;
            op.type = o.t;
            op.p = defaultParams(o.t, ctx);
            op.p.toolNumber = o.tool;
            op.p.roughStrategy = o.strat;
            if (o.t == OpType::RestRough) op.p.refToolNumber = 1;
            // İşlem pencereleri (EdgeCAM düzeni) bu işlemlerde yeni motoru açar
            if (!qEnvironmentVariableIsSet("ESKI") && (o.t == OpType::ParallelFinish || o.t == OpType::ZConstFinish || o.t == OpType::Scallop || o.t == OpType::FloorFinish))
                op.p.ecLinks = true;
            if (o.t == OpType::AdaptiveRough) op.p.stepDown = 20;
            if (qEnvironmentVariableIsSet("SOGUK")) clearClMapCache();  // her işlem soğuk başlar
            QElapsedTimer tm;
            tm.start();
            const bool ok = computeOperation(op, ctx);
            const double sec = tm.elapsed() / 1000.0;
            total += sec;
            std::printf("  %-12s %6.2f s  %7zu hareket  %s\n", o.name, sec, op.path.moves.size(), ok ? "" : qPrintable(op.warnings.join("; ")));
            if (ok && qEnvironmentVariableIsSet("YOLCSV")) {
                // Takım yolu dökümü (tip,x,y,z,ilerleme%)
                const QString fn = QStringLiteral("%1/%2-%3.csv").arg(qEnvironmentVariable("YOLCSV")).arg(int(part)).arg(o.name);
                FILE *f = std::fopen(qPrintable(fn), "w");
                for (const Move &mv : op.path.moves) std::fprintf(f, "%d,%.3f,%.3f,%.3f,%.0f\n", int(mv.type), mv.p.x(), mv.p.y(), mv.p.z(), mv.feedPct);
                std::fclose(f);
            }
            if (sim && ok) {
                std::vector<const Operation *> l{&op};
                QElapsedTimer t2;
                t2.start();
                SimResult r = simulate(l, ctx, 0.25, 0.35);
                std::printf("      sim %.2fs gouge %.3f (%d) kalan %.2f hizliCarp %d plunge? \n", t2.elapsed() / 1000.0, r.maxGouge, r.gougeCells, r.maxRemaining, r.rapidCollisions);
                for (const QString &msg : r.messages) std::printf("        %s\n", qPrintable(msg));
                if (qEnvironmentVariableIsSet("RESIM")) {
                    // Kalan malzeme haritası: yeşil <= pay+0.2, sarı < 1.2 mm, turuncu < 3, kırmızı daha fazla; mavi = oyma
                    const HeightMap &st = r.stock;
                    const HeightMap hm = HeightMap::fromMesh(m, st.res, 2.0, ctx.model.min.z());
                    // İdeal zarf: takım (payla büyütülmüş) her yere inseydi bırakacağı yüzey (açma = CL'nin takım profiliyle aşındırılması)
                    const Tool *tl = nullptr;
                    for (const Tool &t : lib.tools) if (t.number == op.p.toolNumber) tl = &t;
                    const HeightMap hmw = HeightMap::fromMesh(m, st.res, 30.0, ctx.model.min.z());
                    HeightMap clw = computeClMap(hmw, *tl, op.p.allowance);
                    HeightMap neg = clw;
                    for (float &v : neg.z) v = -v;
                    neg.floorZ = -1e9;
                    HeightMap env = computeClMap(neg, *tl, op.p.allowance);
                    for (float &v : env.z) v = -v;
                    QImage img(st.nx, st.ny, QImage::Format_RGB32);
                    int bigCells = 0;
                    for (int j = 0; j < st.ny; ++j)
                        for (int i = 0; i < st.nx; ++i) {
                            const double x = st.xAt(i), y = st.yAt(j);
                            const bool inM = x >= ctx.model.min.x() && x <= ctx.model.max.x() && y >= ctx.model.min.y() && y <= ctx.model.max.y();
                            const double mz = inM ? hm.sample(x, y) : ctx.model.min.z();
                            const int ei = int(std::lround((x - env.x0) / env.res)), ej = int(std::lround((y - env.y0) / env.res));
                            const double ez = std::max<double>(mz, env.inside(ei, ej) ? env.at(ei, ej) : mz);
                            const double d = st.at(i, j) - std::min<double>(ez, ctx.stock.max.z());
                            const double sd = op.p.stepDown;
                            QColor c = st.at(i, j) - mz < -0.05 ? QColor(0, 0, 255) : d <= 0.2 ? QColor(40, 170, 40) : d < sd + 0.2 ? QColor(230, 220, 0) : d < 3 * sd ? QColor(255, 140, 0) : QColor(220, 0, 0);
                            if (d >= sd + 0.2 && inM) ++bigCells;
                            img.setPixelColor(i, st.ny - 1 - j, c);
                        }
                    const QString fn = QStringLiteral("%1/%2-%3.png").arg(qEnvironmentVariable("RESIM")).arg(int(part)).arg(o.name);
                    img.save(fn);
                    std::printf("      paso+0.2 üstü fazla hücre: %d  -> %s\n", bigCells, qPrintable(fn));
                }
            }
        }
    }
    std::printf("TOPLAM %.2f s\n", total);
}

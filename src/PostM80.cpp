#include "PostM80.h"
#include "PathFit.h"

#include <QDateTime>
#include <QRegularExpression>
#include <QTextStream>
#include <algorithm>
#include <cmath>

namespace {

// Türkçe karakterleri G-code yorumlarında güvenli ASCII karşılıklarına çevir
QString asciiComment(QString s) {
    static const std::pair<QChar, QChar> map[] = {{u'ç', u'c'}, {u'Ç', u'C'}, {u'ğ', u'g'}, {u'Ğ', u'G'}, {u'ı', u'i'}, {u'İ', u'I'},
                                                  {u'ö', u'o'}, {u'Ö', u'O'}, {u'ş', u's'}, {u'Ş', u'S'}, {u'ü', u'u'}, {u'Ü', u'U'},
                                                  {u'×', u'x'}, {u'Ø', u'D'}, {u'°', u' '}};
    for (const auto &[a, b] : map) s.replace(a, b);
    s.replace('(', '[').replace(')', ']');
    QString out;
    for (QChar c : s)
        if (c.unicode() >= 32 && c.unicode() < 127) out += c.toUpper();
    return out.trimmed();
}

class Writer {
public:
    Writer(const PostOptions &o) : opt(o) {}
    QString text;
    const PostOptions &opt;

    void line(const QString &s) { text += s + QLatin1Char('\n'); }
    QString num(double v) const {
        if (std::abs(v) < 0.5 * std::pow(10.0, -opt.decimals)) v = 0;
        QString s = QString::number(v, 'f', opt.decimals);
        // Gereksiz sıfırları at ama ondalık noktayı koru (Mitsubishi'de "10." = 10 mm)
        while (s.contains('.') && s.endsWith('0')) s.chop(1);
        return s;
    }

    // Modal durum
    int gMotion = -1;
    double lastF = -1;
    bool hasPos = false;
    QVector3D pos;

    double aPos = 0;  // 4. eksen A (derece)
    bool aClamped = false;  // A freni sıkılı
    bool invTime = false;   // G93 ters zaman ilerlemesi açık
    void unclampA() {
        if (opt.aClamp && aClamped) line(opt.aUnclampCode);
        aClamped = false;
    }
    void clampA() {
        if (opt.aClamp && !aClamped) line(opt.aClampCode);
        aClamped = opt.aClamp;
    }
    void setInverse(bool on) {
        if (on == invTime) return;
        line(on ? QStringLiteral("G93") : QStringLiteral("G94"));
        invTime = on;
        lastF = -1;
    }
    void move(int g, const QVector3D &p, double f, const double *a = nullptr) {
        QStringList words;
        if (g != gMotion) words << QStringLiteral("G%1").arg(g);
        bool any = false;
        auto axis = [&](char a, double v, double prev) {
            if (!hasPos || std::abs(v - prev) > 0.5 * std::pow(10.0, -opt.decimals)) {
                words << QLatin1Char(a) + num(v);
                any = true;
            }
        };
        axis('X', p.x(), pos.x());
        axis('Y', p.y(), pos.y());
        axis('Z', p.z(), pos.z());
        if (a && std::abs(*a - aPos) > 0.5 * std::pow(10.0, -opt.decimals)) {
            words << QLatin1Char('A') + num(*a);
            aPos = *a;
            any = true;
        }
        if (!any) return;
        if (g != 0 && (invTime || std::abs(f - lastF) > 1e-6)) {
            // G93'te F her blokta yazılır (1/dk, ondalıklı)
            words << (invTime ? QStringLiteral("F%1").arg(num(f)) : QStringLiteral("F%1").arg(static_cast<int>(std::lround(f))));
            lastF = f;
        }
        gMotion = g;
        pos = p;
        hasPos = true;
        line(words.join(QLatin1Char(' ')));
    }
    // G2/G3 yay (XY düzlemi, G17). I/J merkezin başlangıca göre artımsal konumu.
    void arc(bool ccw, const QVector3D &p, const QVector3D &center, double f) {
        const int g = ccw ? 3 : 2;
        QStringList words;
        if (g != gMotion) words << QStringLiteral("G%1").arg(g);
        const double eps = 0.5 * std::pow(10.0, -opt.decimals);
        if (std::abs(p.x() - pos.x()) > eps) words << QLatin1Char('X') + num(p.x());
        if (std::abs(p.y() - pos.y()) > eps) words << QLatin1Char('Y') + num(p.y());
        if (std::abs(p.z() - pos.z()) > eps) words << QLatin1Char('Z') + num(p.z());
        words << QLatin1Char('I') + num(center.x() - pos.x()) << QLatin1Char('J') + num(center.y() - pos.y());
        if (std::abs(f - lastF) > 1e-6) {
            words << QStringLiteral("F%1").arg(static_cast<int>(std::lround(f)));
            lastF = f;
        }
        gMotion = g;
        pos = p;
        line(words.join(QLatin1Char(' ')));
    }
    void resetModal() {
        gMotion = -1;
        lastF = -1;
        hasPos = false;
    }
};

}  // namespace

QString postMitsubishiM80(const std::vector<const Operation *> &ops, const ToolLibrary &tools, const PostOptions &options, QStringList *warnings) {
    PostOptions opt = options;  // bağlama değişince iş sıfırı ve döner eksen değişir
    const bool multi = opt.setups.size() > 1 && opt.setupOf.size() == ops.size();
    int setup = -1;
    auto useSetup = [&](int i) {
        setup = i;
        const PostSetup &s = opt.setups[size_t(i)];
        opt.wcs = s.wcs; opt.workOrigin = s.origin; opt.aAxis = s.aAxis; opt.aY = s.aY; opt.aZ = s.aZ;
    };
    if (multi && !ops.empty()) useSetup(std::clamp(opt.setupOf.front(), 0, int(opt.setups.size()) - 1));
    Writer w(opt);
    const QVector3D &o = opt.workOrigin;
    auto toWork = [&](const QVector3D &p) { return p - o; };

    // Program başı: EdgeCAM "Mitsubishi 3 Eksen" postuyla aynı düzen
    w.line(QStringLiteral("%"));
    w.line(QStringLiteral("O%1").arg(opt.programNumber, 4, 10, QLatin1Char('0')));
    w.line(QStringLiteral("(%1)").arg(asciiComment(opt.programName)));
    if (!opt.shopName.trimmed().isEmpty()) w.line(QStringLiteral("( %1 )").arg(asciiComment(opt.shopName)));
    const QDateTime now = QDateTime::currentDateTime();
    w.line(QStringLiteral("( TARIH: %1 - SAAT: %2 )").arg(now.toString(QStringLiteral("dd.MM.yyyy")), now.toString(QStringLiteral("HH:mm"))));
    if (opt.cycleMinutes >= 0) w.line(QStringLiteral("(CEVRIM SURESI:%1 DAKIKA)").arg(static_cast<int>(std::ceil(opt.cycleMinutes))));
    if (!opt.startNote.isEmpty()) w.line(QStringLiteral("(*** %1 ***)").arg(asciiComment(opt.startNote)));
    // Kullanılan takım listesi (her takım bir kez)
    {
        std::vector<int> listed;
        for (const Operation *op : ops) {
            if (std::find(listed.begin(), listed.end(), op->p.toolNumber) != listed.end()) continue;
            for (const Tool &t : tools.tools)
                if (t.number == op->p.toolNumber) {
                    w.line(QStringLiteral("(T%1 D%2 R%3 - %4)").arg(t.number).arg(w.num(t.diameter), w.num(t.cornerRadius), asciiComment(t.name)));
                    listed.push_back(t.number);
                    break;
                }
        }
    }
    // Sabit satırlar (PostTemplate): next < 0 sıradaki takım yok
    auto fixed = [&](const Tool *t, int next) {
        QHash<QString, QString> v{{QStringLiteral("SIFIR"), QString::number(opt.wcs)}, {QStringLiteral("PROGRAM"), asciiComment(opt.programName)},
                                  {QStringLiteral("NO"), QStringLiteral("%1").arg(opt.programNumber, 4, 10, QLatin1Char('0'))}};
        if (t) {
            v[QStringLiteral("T")] = QString::number(t->number);
            v[QStringLiteral("TAKIM")] = asciiComment(t->name).isEmpty() ? QStringLiteral("T%1").arg(t->number) : asciiComment(t->name);
            v[QStringLiteral("CAP")] = w.num(t->diameter);
            v[QStringLiteral("H")] = QString::number(t->hOffset());
        }
        if (next >= 0) v[QStringLiteral("SONRAKI")] = QString::number(next);
        if (opt.highSpeed) v[QStringLiteral("HIZLI_MOD")] = QStringLiteral("G5 P10000");
        return v;
    };
    auto writeFixed = [&](int block, const QHash<QString, QString> &v) {
        for (const QString &l : opt.tpl.lines(block, v)) w.line(l);
    };
    writeFixed(PostTemplate::Start, fixed(nullptr, -1));
    if (opt.aAxis) {
        w.line(QStringLiteral("(4. EKSEN A - G%1 Y0 Z0 DONER EKSEN MERKEZINDE)").arg(opt.wcs));
        bool anyVar = false;
        for (const Operation *op : ops)
            for (const Move &m : op->path.moves)
                if (!op->path.moves.empty() && std::abs(m.a - op->path.moves.front().a) > 1e-6f) {
                    anyVar = true;
                    break;
                }
        if (anyVar) w.line(QStringLiteral("(SUREKLI A: #8213 DONME EKSENI TIPI 0 VEYA 1 OLMALI, A 360 USTU YAZILIR)"));
        if (warnings && (std::abs(opt.aY - o.y()) > 0.01 || std::abs(opt.aZ - o.z()) > 0.01))
            *warnings << QStringLiteral("4. eksen: G54 Y/Z döner eksen merkezinde değil (G54'e göre Y%1 Z%2). Endeksli işlemler için G54'ü eksen merkezine alın.")
                             .arg(opt.aY - o.y(), 0, 'f', 3).arg(opt.aZ - o.z(), 0, 'f', 3);
    }

    // Yazılabilir (hesaplanmış, takımı bulunan) işlemler; bir sonraki takımı önceden hazırlamak için gerekli
    std::vector<std::pair<const Operation *, const Tool *>> jobs;
    std::vector<int> jobSetup;
    for (size_t oi = 0; oi < ops.size(); ++oi) {
        const Operation *opp = ops[oi];
        if (opp->path.empty()) {
            if (warnings) *warnings << QStringLiteral("%1 hesaplanmamış, programa eklenmedi.").arg(opp->name);
            continue;
        }
        const Tool *tool = nullptr;
        for (const Tool &t : tools.tools)
            if (t.number == opp->p.toolNumber) tool = &t;
        if (!tool) {
            if (warnings) *warnings << QStringLiteral("%1: T%2 bulunamadı.").arg(opp->name).arg(opp->p.toolNumber);
            continue;
        }
        jobs.emplace_back(opp, tool);
        jobSetup.push_back(multi ? std::clamp(opt.setupOf[oi], 0, int(opt.setups.size()) - 1) : 0);
    }

    if (multi) {
        for (size_t i = 0; i < opt.setups.size(); ++i)
            if (std::find(jobSetup.begin(), jobSetup.end(), int(i)) != jobSetup.end())
                w.line(QStringLiteral("(BAGLAMA %1: G%2 - %3)").arg(i + 1).arg(opt.setups[i].wcs).arg(asciiComment(opt.setups[i].name)));
        if (!jobSetup.empty()) useSetup(jobSetup.front());
    }
    auto copiesOf = [&](size_t idx) -> const PostSetup & { return multi ? opt.setups[size_t(jobSetup[idx])] : opt.single; };
    for (size_t i = 0; i < (multi ? opt.setups.size() : size_t(1)); ++i) {
        const PostSetup &s = multi ? opt.setups[i] : opt.single;
        if (s.copies.size() < 2) continue;
        if (multi ? s.aAxis : opt.aAxis) {
            if (warnings) *warnings << QStringLiteral("4. eksende çoklu parça yazılmaz: program tek parça için.");
            continue;
        }
        w.line(QStringLiteral("(TABLADA %1)").arg(asciiComment(s.copyNote)));
        if (s.copyRestore.startsWith(QStringLiteral("G52"))) w.line(s.copyRestore);  // yarıda kesilen programdan kayma kalmasın
    }
    int currentTool = -1, spindleTool = -1;  // spindleTool: bağlama değişince de iş milinde kalan takım
    bool coolantOn = false, highSpeedOn = false;
    QString subText;  // Yerel altprogramlar (M98 H), M30'dan sonra
    for (size_t idx = 0; idx < jobs.size(); ++idx) {
        const Operation &op = *jobs[idx].first;
        const Tool *tool = jobs[idx].second;
        int rpm = op.p.rpm;
        if (rpm > opt.maxRpm) {
            if (warnings) *warnings << QStringLiteral("%1: devir %2 makine sınırına (%3) düşürüldü.").arg(op.name).arg(rpm).arg(opt.maxRpm);
            rpm = opt.maxRpm;
        }

        if (multi && jobSetup[idx] != setup) {
            // Parça çevrilecek: takım yukarı, tabla öne, program durur
            w.line(QString());
            if (highSpeedOn) w.line(QStringLiteral("G5 P0"));
            highSpeedOn = false;
            w.line(QStringLiteral("M9"));
            w.line(QStringLiteral("G28 G91 Z0"));
            w.line(QStringLiteral("M5"));
            if (opt.aAxis && std::abs(w.aPos) > 1e-6) {
                w.unclampA();
                w.line(QStringLiteral("G90 G0 A0."));
                w.aPos = 0;
            }
            w.line(QStringLiteral("G28 G91 Y0"));
            w.line(QStringLiteral("G90"));
            useSetup(jobSetup[idx]);
            w.line(QStringLiteral("(*** BAGLAMA %1: %2 - SIFIR G%3 ***)").arg(setup + 1).arg(asciiComment(opt.setups[size_t(setup)].name)).arg(opt.wcs));
            w.line(QStringLiteral("M00 (PARCAYI CEVIR, G%1 SIFIRINI AL)").arg(opt.wcs));
            currentTool = -1;
            coolantOn = false;
            w.resetModal();
        }
        w.line(QString());
        w.line(ncOpHeader(op));
        // Açıklama (işlem penceresi > Genel > Açıklama): her satır ayrı yorum
        for (const QString &cl : op.p.comment.split(QLatin1Char('\n'), Qt::SkipEmptyParts))
            if (!asciiComment(cl).isEmpty()) w.line(QStringLiteral("(%1)").arg(asciiComment(cl)));
        for (const QString &nt : op.path.notes)
            if (!asciiComment(nt).isEmpty()) w.line(QStringLiteral("(%1)").arg(asciiComment(nt)));
        const bool toolChange = tool->number != currentTool;
        if (toolChange) {
            if (currentTool < 0) {
                // İlk takım değişimi
                writeFixed(PostTemplate::First, fixed(tool, -1));
            } else {
                // Takım değişimine dönüş
                if (highSpeedOn) {
                    w.line(QStringLiteral("G5 P0"));
                    highSpeedOn = false;
                }
                writeFixed(PostTemplate::Leave, fixed(jobs[idx - 1].second, -1));
                coolantOn = false;
            }
            int next = -1;  // sıradaki farklı takım magazinde hazırlanır
            for (size_t k = idx + 1; opt.toolPrestage && next < 0 && k < jobs.size(); ++k)
                if (jobs[k].second->number != tool->number) next = jobs[k].second->number;
            const QStringList change = opt.tpl.lines(PostTemplate::Change, fixed(tool, next));
            static const QRegularExpression m6(QStringLiteral("M0*6(?![0-9])"));
            for (const QString &l : change) {
                if (tool->number == spindleTool && l.contains(m6)) w.line(QStringLiteral("(T%1 IS MILINDE)").arg(tool->number));
                else w.line(l);
                highSpeedOn = highSpeedOn || l.startsWith(QStringLiteral("G5 P10000"));
            }
            spindleTool = tool->number;
            currentTool = tool->number;
        }
        const bool hadPos = w.hasPos;
        const QVector3D prevPos = w.pos;
        w.resetModal();
        // İlk konuma git: önce XY, sonra boy telafisiyle Z
        const Move *first = nullptr;
        for (const Move &m : op.path.moves) {
            first = &m;
            break;
        }
        QVector3D start;
        if (first) start = toWork(first->p);
        else if (!op.path.cycles.empty() && !op.path.cycles.front().holes.empty()) {
            const DrillCycle &c = op.path.cycles.front();
            start = QVector3D(c.holes.front().x() - o.x(), c.holes.front().y() - o.y(), c.topZ + std::max(c.rPlane, 5.0) - o.z());
        }
        // 4. eksen: işlemin A açısı (ilk hareket). Dönmeden önce takım Z'de referansa çıkar
        double opA = 0;
        bool varA = false;
        if (op.path.moves.empty() && op.p.axis4Mode == 1) opA = op.p.indexA;  // endeksli delik çevrimi: hareket yok
        if (!op.path.moves.empty()) {
            opA = op.path.moves.front().a;
            for (const Move &m : op.path.moves) varA = varA || std::abs(m.a - op.path.moves.front().a) > 1e-6f;
        }
        if ((std::abs(opA) > 1e-9 || varA) && !opt.aAxis && warnings)
            *warnings << QStringLiteral("%1: 4. eksen (A) hareketi var ama post ayarında 4. eksen kapalı.").arg(op.name);
        if (opt.aAxis && std::abs(opA - w.aPos) > 1e-6) {
            if (!toolChange) w.line(QStringLiteral("G91 G28 Z0"));
            w.unclampA();
            w.line(QStringLiteral("G90 G0 A%1").arg(w.num(opA)));
            w.aPos = opA;
            w.hasPos = false;
        }
        if (opt.aAxis) {
            if (varA) w.unclampA();  // sürekli A: fren açık
            else w.clampA();         // endeksli: konumda sık
        }
        w.line(QStringLiteral("S%1 %2").arg(rpm).arg(tool->spindleCCW && tool->type != ToolType::Tap ? QStringLiteral("M4") : QStringLiteral("M3")));
        w.line(QStringLiteral("G17"));
        // Önceki işlem "Yerinde kal" ile bitmişse önce Z'de yüksel (XY hızlı hareketi alçakta yapılmaz)
        if (!toolChange && hadPos && prevPos.z() < start.z() - 1e-4) w.line(QStringLiteral("G0 Z%1").arg(w.num(start.z())));
        const PostSetup &cp = copiesOf(idx);
        const bool many = cp.copies.size() > 1 && !opt.aAxis;
        if (many) {
            // Parçalar arası geçiş bütün hareketlerin ve kütüğün üstünde
            double top = std::max(double(start.z()), cp.clearZ - o.z());
            for (const Move &m : op.path.moves) top = std::max(top, double(m.p.z() - o.z()));
            start.setZ(float(top));
            if (!toolChange && hadPos && prevPos.z() < start.z() - 1e-4) w.line(QStringLiteral("G0 Z%1").arg(w.num(start.z())));
            w.line(cp.copies.front());
        }
        w.line(QStringLiteral("G0 X%1 Y%2").arg(w.num(start.x()), w.num(start.y())));
        if (toolChange) {
            w.line(QStringLiteral("G43 Z%1 H%2%3").arg(w.num(start.z())).arg(tool->hOffset()).arg(op.p.coolant ? QStringLiteral(" M8") : QString()));
            coolantOn = op.p.coolant;
        } else {
            w.line(QStringLiteral("Z%1").arg(w.num(start.z())));
            if (op.p.coolant && !coolantOn) w.line(QStringLiteral("M8"));
            if (!op.p.coolant && coolantOn) w.line(QStringLiteral("M9"));
            coolantOn = op.p.coolant;
        }
        w.gMotion = 0;
        w.pos = start;
        w.hasPos = true;
        QString mainText;
        if (many) {  // işlemin gövdesi altprograma yazılır, her parçada çağrılır
            mainText.swap(w.text);
            w.gMotion = -1;
            w.lastF = -1;
        }

        if (!op.path.cycles.empty()) {
            // Delik çevrimleri
            for (const DrillCycle &c : op.path.cycles) {
                const double zBottom = c.depthZ - o.z();
                const double rPlane = c.topZ + c.rPlane - o.z();
                // İşlem sonunda: emniyet (G98, başlangıç seviyesine) / yerinde kal (G99, R düzlemine)
                const QString g9x = c.retractToR ? QStringLiteral("G99") : QStringLiteral("G98");
                bool firstHole = true;
                QString subBody;  // Altprogram: ilk delikten sonraki konumlar
                const bool useSub = c.sub && c.holes.size() > 1;
                const int fInt = static_cast<int>(std::lround(op.p.feed));
                for (const QPointF &h : c.holes) {
                    const double x = h.x() - o.x(), y = h.y() - o.y();
                    if (firstHole) {
                        QString s;
                        switch (c.kind) {
                        case DrillCycle::Spot:
                            s = QStringLiteral("%1 G81 X%2 Y%3 Z%4 R%5").arg(g9x, w.num(x), w.num(y), w.num(zBottom), w.num(rPlane));
                            if (c.dwell > 0) s = QStringLiteral("%1 G82 X%2 Y%3 Z%4 P%5 R%6").arg(g9x, w.num(x), w.num(y), w.num(zBottom)).arg(static_cast<int>(c.dwell * 1000)).arg(w.num(rPlane));
                            s += QStringLiteral(" F%1").arg(static_cast<int>(std::lround(op.p.feed)));
                            break;
                        case DrillCycle::Peck:
                            s = QStringLiteral("%1 G83 X%2 Y%3 Z%4 Q%5 R%6 F%7")
                                    .arg(g9x, w.num(x), w.num(y), w.num(zBottom), w.num(c.peck), w.num(rPlane))
                                    .arg(static_cast<int>(std::lround(op.p.feed)));
                            break;
                        case DrillCycle::ChipBreak:
                            s = QStringLiteral("%1 G73 X%2 Y%3 Z%4 Q%5 R%6 F%7").arg(g9x, w.num(x), w.num(y), w.num(zBottom), w.num(c.peck), w.num(rPlane)).arg(fInt);
                            break;
                        case DrillCycle::Ream:
                            s = QStringLiteral("%1 G85 X%2 Y%3 Z%4 R%5 F%6").arg(g9x, w.num(x), w.num(y), w.num(zBottom), w.num(rPlane)).arg(fInt);
                            if (c.dwell > 0) s = QStringLiteral("%1 G89 X%2 Y%3 Z%4 R%5 P%6 F%7").arg(g9x, w.num(x), w.num(y), w.num(zBottom), w.num(rPlane)).arg(static_cast<int>(c.dwell * 1000)).arg(fInt);
                            break;
                        case DrillCycle::Bore:
                            s = QStringLiteral("%1 G86 X%2 Y%3 Z%4 R%5 F%6").arg(g9x, w.num(x), w.num(y), w.num(zBottom), w.num(rPlane)).arg(fInt);
                            if (c.dwell > 0) s += QStringLiteral(" P%1").arg(static_cast<int>(c.dwell * 1000));
                            break;
                        case DrillCycle::Tap: {
                            // Kılavuz: F = diş adımı (M10 için F1.5; Furkan 2026-12-24 doğruladı, EdgeCAM postu da böyle); sol el G74
                            const double f = tool->pitch * std::clamp(c.tapFeedPct, 1.0, 200.0) / 100.0;
                            s = QStringLiteral("%1 %2 X%3 Y%4 Z%5 R%6 F%7")
                                    .arg(g9x, c.tapLeft ? QStringLiteral("G74") : QStringLiteral("G84"), w.num(x), w.num(y), w.num(zBottom), w.num(rPlane), w.num(f));
                            // Gagalı kılavuz: Q her seferinde girilen boy (geri çıkma #8018 G84/G74 n)
                            if (c.tapPeck > 1e-6) s.replace(QStringLiteral(" F"), QStringLiteral(" Q%1 F").arg(w.num(c.tapPeck)));
                            if (c.tapRigid == 1 || (c.tapRigid < 0 && opt.synchronousTap)) s += QStringLiteral(" ,R1");
                            if (c.dwell > 0) s += QStringLiteral(" P%1").arg(static_cast<int>(c.dwell * 1000));
                            break;
                        }
                        }
                        w.line(s);
                        firstHole = false;
                    } else if (useSub) {
                        subBody += QStringLiteral("X%1 Y%2\n").arg(w.num(x), w.num(y));
                    } else {
                        w.line(QStringLiteral("X%1 Y%2").arg(w.num(x), w.num(y)));
                    }
                }
                if (useSub) {
                    // Delik konumları yerel altprogramda; çevrim modal kalır
                    const int label = 9500 + static_cast<int>(idx) * 10 + static_cast<int>(&c - &op.path.cycles.front());
                    w.line(QStringLiteral("M98 H%1").arg(label));
                    subText += QStringLiteral("N%1 (%2 DELIK KONUMLARI)\n").arg(label).arg(asciiComment(op.name)) + subBody + QStringLiteral("M99\n");
                }
                w.line(QStringLiteral("G80"));
                w.lastF = -1;  // çevrimin F'si (kılavuzda adım) sonraki kesmeye taşınmaz
                if (c.returnStart && c.holes.size() > 1)
                    w.line(QStringLiteral("G0 X%1 Y%2").arg(w.num(c.holes.front().x() - o.x()), w.num(c.holes.front().y() - o.y())));
                if (!c.holes.empty()) {
                    const QPointF lh = c.holes.back();
                    w.pos = QVector3D(float(lh.x() - o.x()), float(lh.y() - o.y()), c.retractToR ? float(rPlane) : std::max(w.pos.z(), float(rPlane)));
                }
            }
        } else {
            // Ardışık G1 noktaları aynı ilerlemeyle gruplanır ve sadeleştirilir:
            // doğrusal noktalar tek G1, yaya oturanlar G2/G3 olur. NC çıktı tipi işlem başına seçilebilir.
            FitOptions fo;
            fo.tolerance = opt.tolerance;
            fo.arcs = op.p.ncOutput == 1 ? false : op.p.ncOutput >= 2 ? true : opt.arcs;
            if (op.p.ncOutput == 2 && fo.tolerance <= 0) fo.tolerance = 0.01;
            if (op.p.ncOutput == 3) fo.tolerance = fo.tolerance > 0 ? std::min(fo.tolerance, 0.005) : 0.005;  // Spline: sıkı toleransla yay oturtma
            if (varA) fo.tolerance = 0;  // silindire sarma: her nokta A ile yazılır
            std::vector<QVector3D> run;
            double runFeed = -1;
            QVector3D last = w.pos;  // ham (sadeleştirilmemiş) son nokta
            int curS = rpm;
            // Radyus telafisi (G41 sol / G42 sağ, D = takım no): yol takım merkezidir, makinedeki D değeri aşınma düzeltmesi olarak eklenir
            const int comp = std::clamp(op.p.radiusComp, 0, 2);
            bool compOn = false;
            // Yay ilerlemesini ayarla: içbükey yaylarda temas noktası merkezden hızlı döner, merkez ilerlemesi r / (r + R) ile düşer
            const double toolR = tool->diameter / 2.0;
            const bool concaveCCW = op.p.cutDir != 1;  // aynı yönlü: malzeme sağda, sola dönen (G3) yay içbükey
            auto flush = [&]() {
                if (run.empty()) return;
                if (comp && !compOn) {
                    w.line(QStringLiteral("%1 D%2").arg(comp == 1 ? QStringLiteral("G41") : QStringLiteral("G42")).arg(op.p.compRegister > 0 ? op.p.compRegister : tool->number));
                    compOn = true;
                }
                if (fo.tolerance <= 0) {
                    for (const QVector3D &q : run) w.move(1, q, runFeed);
                } else {
                    for (const FitSegment &sg : fitPath(w.pos, run, fo)) {
                        if (sg.kind == FitSegment::Line) {
                            w.move(1, sg.end, runFeed);
                            continue;
                        }
                        const bool ccw = sg.kind == FitSegment::ArcCCW;
                        double f = runFeed;
                        if (op.p.arcFeedAdjust && ccw == concaveCCW) {
                            const double r = std::hypot(sg.end.x() - sg.center.x(), sg.end.y() - sg.center.y());
                            if (r > 1e-6) f = std::max(1.0, std::round(runFeed * std::max(0.1, r / (r + toolR))));
                        }
                        w.arc(ccw, sg.end, sg.center, f);
                    }
                }
                run.clear();
            };
            auto feedFor = [&](const Move &m, const QVector3D &p, const QVector3D &prev) {
                double f = op.p.feed;
                if (m.type == Move::Plunge) {
                    f = op.p.plungeFeed;
                } else {
                    // Aşağı yönlü dik hareketler dalma ilerlemesiyle
                    const bool down = (p.z() < prev.z() - 1e-4) && std::hypot(p.x() - prev.x(), p.y() - prev.y()) < 1e-4;
                    if (down) f = op.p.plungeFeed;
                }
                // Hareket başına ilerleme yüzdesi (giriş / çıkış / bağlantı / kavrama)
                if (std::abs(m.feedPct - 100.f) > 1e-3f) f = std::max(1.0, std::round(f * m.feedPct / 100.0));
                return f;
            };
            auto rpmFor = [&](const Move &m) {
                if (std::abs(m.rpmPct - 100.f) < 1e-3f) return rpm;
                return std::clamp(static_cast<int>(std::lround(rpm * m.rpmPct / 100.0)), 1, opt.maxRpm);
            };
            // Hareketlerden önce yazılacak NC satırları (iş mili / soğutma / bekleme)
            std::vector<std::pair<size_t, QString>> codes = op.path.codes;
            std::stable_sort(codes.begin(), codes.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
            size_t codeAt = 0;
            auto emitRange = [&](size_t from, size_t to) {
                for (size_t mi = from; mi < to; ++mi) {
                    while (codeAt < codes.size() && codes[codeAt].first < mi) ++codeAt;
                    if (codeAt < codes.size() && codes[codeAt].first == mi) {
                        flush();
                        while (codeAt < codes.size() && codes[codeAt].first == mi) w.line(codes[codeAt++].second);
                    }
                    const Move &m = op.path.moves[mi];
                    const QVector3D p = toWork(m.p);
                    const int sNeed = rpmFor(m);
                    if (sNeed != curS) {
                        flush();
                        w.line(QStringLiteral("S%1").arg(sNeed));
                        curS = sNeed;
                    }
                    if (m.type == Move::Rapid) {
                        flush();
                        if (compOn) {
                            w.line(QStringLiteral("G40"));
                            compOn = false;
                        }
                        if (varA && opt.aAxis) {
                            const double a = m.a;
                            w.move(0, p, 0, &a);
                        } else
                            w.move(0, p, 0);
                        last = p;
                        continue;
                    }
                    if (varA && opt.aAxis) {  // A ile birlikte doğrudan yaz
                        flush();
                        const double a = m.a;
                        double f = feedFor(m, p, last);
                        const double da = mi > 0 ? std::abs(a - op.path.moves[mi - 1].a) : 0.0;
                        const double d = (p - last).length();
                        // Takım ucunun parça yüzeyindeki yolu: doğrusal + A yayı (ortalama yarıçapta)
                        const double r0 = std::hypot(last.y() - (opt.aY - o.y()), last.z() - (opt.aZ - o.z()));
                        const double r1 = std::hypot(p.y() - (opt.aY - o.y()), p.z() - (opt.aZ - o.z()));
                        const double surf = std::hypot(d, 0.5 * (r0 + r1) * da * 3.14159265358979 / 180.0);
                        if (opt.inverseTime) {
                            // G93: F = 1 / süre (dk). Kontrol her bloğu tam bu sürede bitirir, A ve XYZ birlikte
                            w.setInverse(true);
                            if (surf > 1e-6) f = std::clamp(f / surf, 0.001, 99999.0);
                        } else if (da > 1e-6 && surf > 1e-6) {
                            // G94'te kontrol A derecesini mm gibi bileşke hıza katar; parça yüzeyindeki gerçek hız F olsun diye düzelt
                            f = std::clamp(std::round(f * std::hypot(d, da) / surf * 10.0) / 10.0, 1.0, 99999.0);
                        }
                        w.move(1, p, f, &a);
                        last = p;
                        continue;
                    }
                    const double f = feedFor(m, p, last);
                    if (f != runFeed) {
                        flush();
                        runFeed = f;
                    }
                    run.push_back(p);
                    last = p;
                }
                flush();
            };
            // Altprogram: aynı tekrar eden Z seviyeleri (gövdesi artımsal olarak aynı) M98 H yerel altprogramla
            struct Blk {
                size_t b = 0, a = 0, e = 0;
                int label = 0;
            };
            std::vector<Blk> blks;
            const auto &mvv = op.path.moves;
            if (op.p.useSubprogram && op.path.levelStarts.size() >= 2) {
                const auto &ls = op.path.levelStarts;
                for (size_t k = 0; k < ls.size(); ++k) {
                    Blk bk;
                    bk.b = std::min(ls[k], mvv.size());
                    bk.e = k + 1 < ls.size() ? std::min(ls[k + 1], mvv.size()) : mvv.size();
                    bk.a = bk.b;
                    while (bk.a < bk.e && mvv[bk.a].type == Move::Rapid) ++bk.a;
                    if (bk.e > bk.b) blks.push_back(bk);
                }
                auto same = [&](const Blk &x, const Blk &y) {
                    if (x.a == 0 || y.a == 0 || x.a >= x.e || y.a >= y.e || x.e - x.a != y.e - y.a) return false;
                    const QVector3D px = mvv[x.a - 1].p, py = mvv[y.a - 1].p;
                    for (size_t q = 0; q < x.e - x.a; ++q) {
                        const Move &m1 = mvv[x.a + q], &m2 = mvv[y.a + q];
                        if (m1.type != m2.type || std::abs(m1.feedPct - m2.feedPct) > 1e-3f || std::abs(m1.rpmPct - m2.rpmPct) > 1e-3f) return false;
                        if (((m1.p - px) - (m2.p - py)).length() > 1e-4f) return false;
                    }
                    return true;
                };
                int nextLabel = 9001 + static_cast<int>(idx) * 10;
                // Aynı gövdeli seviyeler (ardışık olmaları gerekmez) tek altprogramı çağırır
                std::vector<size_t> reps;
                std::vector<int> repOf(blks.size(), -1), count(blks.size(), 0);
                for (size_t k = 0; k < blks.size(); ++k) {
                    for (size_t r : reps)
                        if (same(blks[r], blks[k])) {
                            repOf[k] = static_cast<int>(r);
                            break;
                        }
                    if (repOf[k] < 0) {
                        repOf[k] = static_cast<int>(k);
                        reps.push_back(k);
                    }
                    ++count[static_cast<size_t>(repOf[k])];
                }
                for (size_t r : reps) {
                    if (count[r] < 2) continue;
                    for (size_t q = 0; q < blks.size(); ++q)
                        if (repOf[q] == static_cast<int>(r)) blks[q].label = nextLabel;
                    {
                        const Blk &bk = blks[r];
                        // Altprogram gövdesi (G91 artımsal): program sonuna yazılır
                        subText += QStringLiteral("N%1 (%2 ALTPROGRAM)\n").arg(nextLabel).arg(asciiComment(op.name));
                        subText += QStringLiteral("G91\n");
                        QVector3D prev = toWork(mvv[bk.a - 1].p);
                        int g = -1;
                        double lf = -1;
                        int sCur = -1;
                        for (size_t q = bk.a; q < bk.e; ++q) {
                            const Move &m = mvv[q];
                            const QVector3D p = toWork(m.p);
                            const QVector3D d = p - prev;
                            const int sNeed = rpmFor(m);
                            if (sNeed != sCur && (sCur >= 0 || sNeed != rpm)) {
                                subText += QStringLiteral("S%1\n").arg(sNeed);
                            }
                            sCur = sNeed;
                            QStringList words;
                            const int gm = m.type == Move::Rapid ? 0 : 1;
                            if (gm != g) words << QStringLiteral("G%1").arg(gm);
                            bool any = false;
                            const double eps = 0.5 * std::pow(10.0, -opt.decimals);
                            if (std::abs(d.x()) > eps) words << QLatin1Char('X') + w.num(d.x()), any = true;
                            if (std::abs(d.y()) > eps) words << QLatin1Char('Y') + w.num(d.y()), any = true;
                            if (std::abs(d.z()) > eps) words << QLatin1Char('Z') + w.num(d.z()), any = true;
                            if (!any) continue;
                            if (gm == 1) {
                                const double f = feedFor(m, p, prev);
                                if (std::abs(f - lf) > 1e-6) {
                                    words << QStringLiteral("F%1").arg(static_cast<int>(std::lround(f)));
                                    lf = f;
                                }
                            }
                            g = gm;
                            subText += words.join(QLatin1Char(' ')) + QLatin1Char('\n');
                            // Yuvarlama birikmesin: artımlar yazılan değerden izlenir
                            prev += QVector3D(float(w.num(d.x()).toDouble()), float(w.num(d.y()).toDouble()), float(w.num(d.z()).toDouble()));
                        }
                        subText += QStringLiteral("G90\nM99\n");
                    }
                    nextLabel++;
                }
                int called = 0;
                for (const Blk &bk : blks) called += bk.label ? 1 : 0;
                if (called == 0 && warnings)
                    *warnings << QStringLiteral("%1: altprogram için aynı tekrar eden seviye bulunamadı, normal yazıldı.").arg(op.name);
            }
            size_t cursor = 0;
            for (const Blk &bk : blks) {
                if (!bk.label) continue;
                emitRange(cursor, bk.a);
                w.line(QStringLiteral("M98 H%1").arg(bk.label));
                // Altprogram dönüşü: konum bloğun sonu, modal durum bilinmiyor
                w.gMotion = -1;
                w.lastF = -1;
                runFeed = -1;
                w.pos = toWork(mvv[bk.e - 1].p);
                last = w.pos;
                for (size_t q = bk.a; q < bk.e; ++q) curS = rpmFor(mvv[q]);
                cursor = bk.e;
            }
            emitRange(cursor, mvv.size());
            w.setInverse(false);
            if (compOn) w.line(QStringLiteral("G40"));
            for (; codeAt < codes.size(); ++codeAt) w.line(codes[codeAt].second);
        }
        if (many) {
            const int label = 8001 + static_cast<int>(idx);
            subText += QStringLiteral("N%1 (%2)\n").arg(label).arg(asciiComment(op.name)) + w.text + QStringLiteral("M99\n");
            w.text.swap(mainText);
            for (size_t k = 0; k < cp.copies.size(); ++k) {
                if (k) {
                    w.line(cp.copies[k]);
                    w.line(QStringLiteral("G0 X%1 Y%2").arg(w.num(start.x()), w.num(start.y())));
                    w.line(QStringLiteral("Z%1").arg(w.num(start.z())));
                }
                w.line(QStringLiteral("M98 H%1 (PARCA %2)").arg(label).arg(k + 1));
                w.line(QStringLiteral("G0 Z%1").arg(w.num(start.z())));
            }
            w.line(cp.copyRestore);
            w.pos = start;
            w.hasPos = true;
        }
    }

    w.line(QString());
    if (highSpeedOn) w.line(QStringLiteral("G5 P0"));
    {
        QHash<QString, QString> v = fixed(nullptr, -1);
        // Sürekli dönüşten sonra A çok turlu olabilir: en kısa yoldan 0'a (dönme ekseni tipi #8213 kısa yol açıksa)
        if (opt.aAxis && std::abs(w.aPos) > 1e-9) v[QStringLiteral("A_SIFIR")] = (opt.aClamp && w.aClamped ? opt.aUnclampCode + QLatin1Char('\n') : QString()) + QStringLiteral("G90 G0 A0");
        writeFixed(PostTemplate::End, v);
    }
    if (!subText.isEmpty()) {
        w.line(QString());
        w.text += subText;
    }
    w.line(QStringLiteral("%"));
    return w.text;
}

QString ncOpHeader(const Operation &op) { return QStringLiteral("(%1 - %2)").arg(asciiComment(op.name), asciiComment(op.typeName())); }

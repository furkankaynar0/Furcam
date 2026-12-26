#include "NcReader.h"

#include <QHash>
#include <QMap>
#include <QRegularExpression>
#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>

namespace nc {

namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr size_t kMaxSteps = 4000000;
constexpr int kMaxLines = 3000000;  // yürütülen satır (döngüler dahil)

struct Word {
    char k = 0;
    double v = 0;
    bool dot = false;  // ondalık noktası yazılmış (ya da ifade / değişken)
};

struct Pt {
    double x = 0, y = 0, z = 0;
};

class Reader {
public:
    Reader(const QString &code, Dialect d, const Options &o) : m_d(d), opt(o) {
        out.dialect = d;
        QString c = code;
        c.remove(QLatin1Char('\r'));
        m_lines = c.split(QLatin1Char('\n'));
        out.lines = int(m_lines.size());
        x = y = z = a = kNaN;
        c0 = u = v = 0;
        if (d == Dialect::Wire) z = 0, a = 0;
        if (d == Dialect::Lathe) y = 0, a = 0, perRev = true;
        static const QRegularExpression def(QStringLiteral("^\\s*\\(\\s*T(\\d+)\\s+D([\\d.]+)\\s+R([\\d.]+)\\s*-?\\s*([^)]*)\\)"));
        for (int i = 0; i < out.lines; ++i) {
            if (d == Dialect::Mill && m_lines[i].contains(QLatin1Char('(')))
                if (const auto m = def.match(m_lines[i]); m.hasMatch())
                    out.toolDefs.push_back({m.captured(1).toInt(), m.captured(2).toDouble(), m.captured(3).toDouble(), m.captured(4).trimmed()});
            const QString s = strip(m_lines[i]);
            if (s.startsWith(QLatin1Char('N'))) {
                int k = 1;
                while (k < s.size() && s[k].isDigit()) ++k;
                if (k > 1) m_labels.insert(s.mid(1, k - 1).toInt(), i);
            } else if (s.startsWith(QLatin1Char('O'))) {
                int k = 1;
                while (k < s.size() && s[k].isDigit()) ++k;
                if (k > 1) m_programs.insert(s.mid(1, k - 1).toInt(), i);
            }
        }
    }

    Program out;

    void run() {
        int pc = 0;
        int executed = 0;
        while (pc >= 0 && pc < out.lines && !m_end) {
            if (++executed > kMaxLines || out.steps.size() > kMaxSteps) {
                out.truncated = true;
                add(Issue::Error, pc, QStringLiteral("trunc"), QStringLiteral("Program çok uzun ya da döngü bitmiyor, okuma burada kesildi"));
                break;
            }
            m_next = pc + 1;
            m_line = pc;
            block(strip(m_lines[pc]));
            pc = m_next;
        }
        if (!m_end && !out.truncated) add(Issue::Warning, out.lines - 1, QStringLiteral("noend"), QStringLiteral("Program sonu yok (M30 / M02 / M99)"));
        if (m_comp) add(Issue::Warning, m_line, QStringLiteral("compend"), QStringLiteral("Program sonunda radyus telafisi açık (G40 yok)"));
        closeTool();
        for (const Step &s : out.steps) {
            out.seconds += double(s.seconds);
            const double L = double((s.to - s.from).length());
            if (s.type == Step::Rapid) {
                out.rapidLength += L;
                continue;
            }
            out.feedLength += L;
            out.cutBounds.expand(s.from);
            out.cutBounds.expand(s.to);
        }
        out.seconds += m_dwell + opt.toolChangeSec * double(out.tools.size());
        // Aynı uyarının tekrarları tek satırda toplanır
        for (Issue &i : out.issues) {
            const int n = m_count.value(m_keyOf.value(int(&i - out.issues.data())), 1);
            if (n > 1) i.text += QStringLiteral(" (%1 yerde)").arg(n);
        }
        std::stable_sort(out.issues.begin(), out.issues.end(), [](const Issue &p, const Issue &q) { return p.level != q.level ? p.level > q.level : p.line < q.line; });
    }

private:
    Dialect m_d;
    const Options opt;
    QStringList m_lines;
    QHash<int, int> m_labels, m_programs;
    QHash<QString, int> m_count;
    QHash<int, QString> m_keyOf;
    QHash<int, double> m_vars;
    struct Loop {
        int start = 0;
        int n = 0;
    };
    QMap<int, Loop> m_loops;  // DO numarası
    std::vector<int> m_calls;
    int m_line = 0, m_next = 0;
    bool m_end = false;

    // Modal durum. Torna: x = Z, z = yarıçap (r), c0 = C açısı
    double x, y, z, a, c0, u, v;
    int g = -1;
    bool inc = false, perRev = false, invTime = false, css = false;
    double feed = 0, rpm = 0, vc = 0, cap = 0, m_dwell = 0;
    bool cLock = false;  // torna: C ekseni frenli (kama kanalı vurma iş mili dönmeden keser)
    bool spindle = false, live = false, lengthOn = false, needLength = false, toolCalled = false;
    int m_comp = 0, plane = 17, tool = 0;
    bool polar = false;
    double polarX = 0, polarY = 0;
    double cyl = 0;  // G07.1 yarıçapı
    // Delik çevrimi
    int cyc = 0;
    double cycZ = 0, cycR = 0, cycInit = 0, cycX = 0;
    bool g99 = false;
    // Torna tek satır çevrimleri (G90 / G94 / G92)
    int box = 0;
    double boxX = 0, boxZ = 0;
    struct Cycle1 {
        double d = 1, r = 0.5, w = 0;
        int n = 1;
    } m_c1;  // G71 / G72 / G73 / G74 / G75 ilk satır
    std::vector<Step> *m_capture = nullptr;

    // ---- Yardımcılar ----
    static QString strip(const QString &raw) {
        QString s;
        s.reserve(raw.size());
        int depth = 0;
        for (const QChar ch : raw) {
            if (ch == QLatin1Char('(')) ++depth;
            else if (ch == QLatin1Char(')')) depth = std::max(0, depth - 1);
            else if (depth == 0) {
                if (ch == QLatin1Char(';')) break;
                if (!ch.isSpace()) s += ch.toUpper();
            }
        }
        if (s.startsWith(QLatin1Char('/'))) s.remove(0, 1);
        return s;
    }
    static QString commentOf(const QString &raw) {
        const int i = int(raw.indexOf(QLatin1Char('('))), j = int(raw.indexOf(QLatin1Char(')'), i));
        return i >= 0 && j > i ? raw.mid(i + 1, j - i - 1).trimmed() : QString();
    }
    void add(Issue::Level l, int line, const QString &key, const QString &text) {
        if (int &n = m_count[key]; ++n > 1) return;
        m_keyOf.insert(int(out.issues.size()), key);
        out.issues.push_back({l, line, text});
    }
    void addEach(Issue::Level l, int line, const QString &key, const QString &text) {
        add(l, line, key + QString::number(line), text);
    }

    // ---- İfadeler: #100, [#101+1], SIN[..] ----
    const QString *m_s = nullptr;
    int m_i = 0;
    QChar at(int k = 0) const { return m_i + k < m_s->size() ? (*m_s)[m_i + k] : QChar(); }
    bool eat(const char *t) {
        const QLatin1String q(t);
        if (QStringView(*m_s).mid(m_i).startsWith(q)) {
            m_i += int(q.size());
            return true;
        }
        return false;
    }
    double atom(bool *dot = nullptr) {
        if (dot) *dot = true;
        if (eat("-")) return -atom(dot);
        if (eat("+")) return atom(dot);
        if (eat("[")) {
            const double r = logic();
            eat("]");
            return r;
        }
        if (eat("#")) {
            const int n = int(at() == QLatin1Char('[') ? atom() : number(nullptr));
            return m_vars.value(n, 0);
        }
        static const char *fn[] = {"SIN", "COS", "TAN", "ATAN", "SQRT", "ABS", "ROUND", "FIX", "FUP"};
        for (int k = 0; k < 9; ++k)
            if (eat(fn[k])) {
                const double q = atom();
                switch (k) {
                case 0: return std::sin(q * kPi / 180);
                case 1: return std::cos(q * kPi / 180);
                case 2: return std::tan(q * kPi / 180);
                case 3: return (eat("/") ? std::atan2(q, atom()) : std::atan(q)) * 180 / kPi;
                case 4: return std::sqrt(std::max(0.0, q));
                case 5: return std::abs(q);
                case 6: return std::round(q);
                case 7: return std::trunc(q);
                default: return q >= 0 ? std::ceil(q) : std::floor(q);
                }
            }
        return number(dot);
    }
    double number(bool *dot) {
        const int st = m_i;
        bool d = false;
        while (at().isDigit() || at() == QLatin1Char('.')) {
            d = d || at() == QLatin1Char('.');
            ++m_i;
        }
        if (dot) *dot = d;
        return QStringView(*m_s).mid(st, m_i - st).toDouble();
    }
    double term() {
        double r = atom();
        for (;;) {
            if (eat("*")) r *= atom();
            else if (eat("/")) {
                const double q = atom();
                r = std::abs(q) > 1e-12 ? r / q : 0;
            } else if (eat("MOD")) {
                const double q = atom();
                r = std::abs(q) > 1e-12 ? std::fmod(r, q) : 0;
            } else return r;
        }
    }
    double sum() {
        double r = term();
        for (;;) {
            if (eat("+")) r += term();
            else if (eat("-")) r -= term();
            else return r;
        }
    }
    double compare() {
        const double r = sum();
        if (eat("EQ")) return std::abs(r - sum()) < 1e-9;
        if (eat("NE")) return std::abs(r - sum()) >= 1e-9;
        if (eat("GE")) return r >= sum();
        if (eat("GT")) return r > sum();
        if (eat("LE")) return r <= sum();
        if (eat("LT")) return r < sum();
        return r;
    }
    double logic() {
        double r = compare();
        for (;;) {
            if (eat("AND")) { const double q = compare(); r = r != 0 && q != 0; }
            else if (eat("OR")) { const double q = compare(); r = r != 0 || q != 0; }
            else return r;
        }
    }

    void jump(int label) {
        const auto it = m_labels.constFind(label);
        if (it == m_labels.constEnd()) add(Issue::Error, m_line, QStringLiteral("goto%1").arg(label), QStringLiteral("GOTO %1: N%1 satırı yok").arg(label));
        else m_next = it.value();
    }
    bool assign() {  // #n = ifade
        const int keep = m_i;
        if (!eat("#")) return false;
        const int n = int(at() == QLatin1Char('[') ? atom() : number(nullptr));
        if (!eat("=")) {
            m_i = keep;
            return false;
        }
        m_vars[n] = sum();
        return true;
    }
    // Makro satırı (değişken, IF, WHILE, END, GOTO). İşlendiyse true
    bool macro(const QString &s) {
        m_s = &s;
        m_i = 0;
        if (at() == QLatin1Char('N')) {
            ++m_i;
            number(nullptr);
        }
        if (assign()) return true;
        if (eat("GOTO")) {
            jump(int(atom()));
            return true;
        }
        if (eat("IF")) {
            const bool ok = atom() != 0;
            if (eat("GOTO")) {
                const int l = int(atom());
                if (ok) jump(l);
            } else if (eat("THEN")) {
                if (ok) assign();
            }
            return true;
        }
        if (eat("WHILE")) {
            const bool ok = atom() != 0;
            eat("DO");
            const int n = int(number(nullptr));
            Loop &lp = m_loops[n];
            if (lp.start != m_line) lp = {m_line, 0};
            if (ok) {
                ++lp.n;
                return true;
            }
            m_loops.remove(n);
            const QString end = QStringLiteral("END%1").arg(n);
            for (int i = m_line + 1; i < out.lines; ++i)
                if (strip(m_lines[i]).endsWith(end)) {
                    m_next = i + 1;
                    return true;
                }
            add(Issue::Error, m_line, QStringLiteral("end"), QStringLiteral("WHILE döngüsünün END%1 satırı yok").arg(n));
            return true;
        }
        if (eat("END")) {
            const int n = int(number(nullptr));
            if (m_loops.contains(n)) m_next = m_loops[n].start;
            else add(Issue::Error, m_line, QStringLiteral("while"), QStringLiteral("END%1 var ama WHILE yok").arg(n));
            return true;
        }
        return false;
    }

    std::vector<Word> words(const QString &s) {
        std::vector<Word> w;
        m_s = &s;
        m_i = 0;
        while (m_i < s.size()) {
            const QChar ch = at();
            if (ch == QLatin1Char(',')) {  // ,R1 senkron kılavuz / ,C ,R köşe
                ++m_i;
                const char k = at().toLatin1();
                ++m_i;
                atom();
                if (m_d == Dialect::Lathe && (k == 'R' || k == 'C')) add(Issue::Warning, m_line, QStringLiteral("corner"), QStringLiteral(",%1 köşe kırma / yuvarlatma okunmadı, köşe keskin çizildi").arg(QLatin1Char(k)));
                continue;
            }
            if (!ch.isLetter()) {
                if (ch != QLatin1Char('%')) add(Issue::Warning, m_line, QStringLiteral("char%1").arg(ch), QStringLiteral("Anlaşılmayan karakter: %1").arg(ch));
                ++m_i;
                continue;
            }
            ++m_i;
            Word q;
            q.k = ch.toLatin1();
            const int st = m_i;
            q.v = atom(&q.dot);
            if (m_i == st) {
                if (m_d != Dialect::Wire) addEach(Issue::Warning, m_line, QStringLiteral("empty"), QStringLiteral("%1 harfinden sonra sayı yok").arg(ch));
                continue;
            }
            w.push_back(q);
        }
        return w;
    }

    // ---- Hareketler ----
    void closeTool() {
        if (!out.tools.empty()) out.tools.back().lastStep = out.steps.size();
    }
    double secondsFor(Step::Type t, double len, double r) {
        if (t == Step::Rapid) return len / opt.rapid * 60;
        double mmMin = feed;
        if (invTime) return feed > 0 ? 60 / feed : 0;
        if (perRev) {
            double n = rpm;
            if (css) n = vc * 1000 / (kPi * std::max(1.0, 2 * std::abs(r)));
            if (cap > 0) n = std::min(n, cap);
            mmMin = feed * std::max(1.0, n);
        }
        return mmMin > 1e-9 ? len / mmMin * 60 : 0;
    }
    int loopNo() const {
        int n = 0;
        for (const Loop &l : m_loops) n = std::max(n, l.n - 1);
        return n;
    }
    void emitStep(Step::Type t, const QVector3D &p, const QVector3D &q, double a0, double a1) {
        Step s;
        s.type = t;
        s.line = m_line;
        s.from = p;
        s.to = q;
        s.a0 = float(a0);
        s.a = float(a1);
        s.tool = tool;
        s.live = live;
        s.loop = loopNo();
        double len = double((q - p).length());
        if (m_d == Dialect::Mill && std::abs(a1 - a0) > 1e-9) len = std::hypot(len, 0.5 * (std::hypot(p.y(), p.z()) + std::hypot(q.y(), q.z())) * std::abs(a1 - a0) * kPi / 180);
        s.seconds = float(secondsFor(t, len, m_d == Dialect::Lathe ? 0.5 * (p.z() + q.z()) : 0));
        (m_capture ? *m_capture : out.steps).push_back(s);
    }
    void checkCut(Step::Type t) {
        if (t == Step::Rapid || m_d == Dialect::Wire || m_capture) return;
        if (feed <= 0) add(Issue::Error, m_line, QStringLiteral("nof"), QStringLiteral("F yazılmadan ilerleme hareketi"));
        if (!spindle && !live && !(cLock && !perRev)) add(Issue::Error, m_line, QStringLiteral("nospindle"), QStringLiteral("İş mili dönmeden kesme hareketi (M03 / M04 yok)"));
        if (m_d == Dialect::Mill && needLength && !lengthOn) {
            needLength = false;
            addEach(Issue::Error, m_line, QStringLiteral("nog43"), QStringLiteral("T%1 takım boyu telafisi açılmadan kesiyor (G43 H yok)").arg(tool));
        }
        if (m_d == Dialect::Lathe && perRev && feed > 5) add(Issue::Error, m_line, QStringLiteral("fbig"), QStringLiteral("F%1 mm/dev çok büyük: G98 (mm/dk) unutulmuş olabilir").arg(feed));
        if (m_d == Dialect::Lathe && !perRev && feed > 0 && feed < 2) add(Issue::Warning, m_line, QStringLiteral("fsmall"), QStringLiteral("F%1 mm/dk çok küçük: G99 (mm/dev) unutulmuş olabilir").arg(feed));
    }
    // Freze / tel: doğrusal
    void lineTo(Step::Type t, double nx, double ny, double nz, double na) {
        const bool known = !std::isnan(x) && !std::isnan(y) && !std::isnan(z);
        const bool target = !std::isnan(nx) && !std::isnan(ny) && !std::isnan(nz);
        const double oldA = std::isnan(a) ? 0 : a, newA = std::isnan(na) ? 0 : na;
        checkCut(t);
        if (t != Step::Rapid && !known) add(Issue::Error, m_line, QStringLiteral("unknown"), QStringLiteral("Takımın yeri belli olmadan kesme hareketi (önce G00 ile X Y Z verilmeli)"));
        if (known && target) {
            const QVector3D p{float(x), float(y), float(z)}, q{float(nx), float(ny), float(nz)};
            if (p != q || std::abs(oldA - newA) > 1e-9) emitStep(t, p + m_shift, q + m_shift, oldA, newA);
        }
        x = nx;
        y = ny;
        z = nz;
        a = na;
    }
    // Yay: (p, q) düzleminde; w üçüncü eksen
    void arcPoints(double p0, double q0, double p1, double q1, double cp, double cq, bool cw, const std::function<void(double, double, double)> &pt) {
        const double r = std::hypot(p0 - cp, q0 - cq);
        double s = std::atan2(q0 - cq, p0 - cp), e = std::atan2(q1 - cq, p1 - cp);
        double sw = cw ? s - e : e - s;
        while (sw <= 1e-7) sw += 2 * kPi;
        while (sw > 2 * kPi + 1e-7) sw -= 2 * kPi;
        const double step = r > opt.chord ? 2 * std::acos(1 - opt.chord / r) : 1;
        const int n = std::clamp(int(std::ceil(sw / std::max(step, 0.01))), 2, 720);
        for (int i = 1; i <= n; ++i) {
            if (i == n) {
                pt(p1, q1, 1);
                break;
            }
            const double k = s + (cw ? -1 : 1) * sw * i / n;
            pt(cp + r * std::cos(k), cq + r * std::sin(k), double(i) / n);
        }
    }
    // R ile yay merkezi. Yarıçap yetmiyorsa false
    static bool centerFromR(double p0, double q0, double p1, double q1, double R, bool cw, double &cp, double &cq) {
        const double dx = p1 - p0, dy = q1 - q0, d = std::hypot(dx, dy);
        if (d < 1e-9 || std::abs(R) < 1e-9) return false;
        double h2 = R * R - d * d / 4;
        const bool ok = h2 > -0.02 * std::abs(R);
        const double h = std::sqrt(std::max(0.0, h2));
        const double side = (cw ? -1 : 1) * (R > 0 ? 1 : -1);
        cp = (p0 + p1) / 2 - side * h * dy / d;
        cq = (q0 + q1) / 2 + side * h * dx / d;
        return ok;
    }
    void arcCheck(double r0, double r1) {
        if (std::abs(r0 - r1) > 0.02) addEach(Issue::Error, m_line, QStringLiteral("arc"), QStringLiteral("Yay hatalı: başlangıç yarıçapı %1, bitiş yarıçapı %2 (tezgah alarm verir)").arg(r0, 0, 'f', 3).arg(r1, 0, 'f', 3));
    }

    // ---- Torna noktaları ----
    QVector3D lp(double zz, double r, double c) const {
        if (!live && !polar && cyl <= 0) return QVector3D(float(zz), 0, float(r));
        const double k = c * kPi / 180;
        return QVector3D(float(zz), float(r * std::sin(k)), float(r * std::cos(k)));
    }
    void latheTo(Step::Type t, double nz, double r, double c) {
        checkCut(t);
        const bool known = !std::isnan(x) && !std::isnan(z);
        if (known && !std::isnan(nz) && !std::isnan(r)) {
            const double dc = c - c0;
            const int n = (live || cyl > 0) ? std::clamp(int(std::ceil(std::abs(dc) / 4)), 1, 720) : 1;
            QVector3D p = lp(x, z, c0);
            for (int i = 1; i <= n; ++i) {
                const double k = double(i) / n;
                const QVector3D q = lp(x + (nz - x) * k, z + (r - z) * k, c0 + dc * k);
                if (p != q) emitStep(t, p, q, c0 + dc * (i - 1) / n, c0 + dc * k);
                p = q;
            }
        }
        if (t != Step::Rapid && !known) add(Issue::Error, m_line, QStringLiteral("unknown"), QStringLiteral("Takımın yeri belli olmadan kesme hareketi (önce G00 ile X Z verilmeli)"));
        x = nz;
        z = r;
        c0 = c;
    }
    void polarTo(Step::Type t, double px, double py) {
        checkCut(t);
        const auto P = [&](double q, double w) { return QVector3D(float(x), float(w), float(q)); };
        const QVector3D p = P(polarX, polarY), q = P(px, py);
        if (p != q) emitStep(t, p, q, std::atan2(polarY, polarX) * 180 / kPi, std::atan2(py, px) * 180 / kPi);
        polarX = px;
        polarY = py;
        z = std::hypot(px, py);
        c0 = std::atan2(py, px) * 180 / kPi;
    }

    // Profil bloğu (P ns .. Q nf): noktaları (z, r) olarak verir
    std::vector<QPointF> contour(int ns, int nf, int *last) {
        std::vector<QPointF> pts;
        const auto s = m_labels.constFind(ns), e = m_labels.constFind(nf);
        if (s == m_labels.constEnd() || e == m_labels.constEnd() || e.value() < s.value()) {
            addEach(Issue::Error, m_line, QStringLiteral("pq"), QStringLiteral("Çevrimin profil satırları bulunamadı (P%1 Q%2)").arg(ns).arg(nf));
            return pts;
        }
        const double kx = x, kz = z, kf = feed;
        const int kl = m_line, kn = m_next, kg = g;
        std::vector<Step> tmp;
        m_capture = &tmp;
        for (int i = s.value(); i <= e.value(); ++i) {
            m_line = i;
            m_next = i + 1;
            block(strip(m_lines[i]));
        }
        m_capture = nullptr;
        for (const Step &st : tmp) pts.emplace_back(double(st.to.x()), double(st.to.z()));
        x = kx;
        z = kz;
        feed = kf;
        g = kg;
        m_line = kl;
        m_next = kn;
        *last = e.value();
        return pts;
    }

    // Tek satır torna çevrimi (G90 boyuna, G94 alın, G92 diş)
    void boxCycle(double ex, double er) {
        const double sx = x, sz = z;
        const Step::Type t = box == 92 ? Step::Thread : Step::Feed;
        if (box == 94) {
            latheTo(Step::Rapid, ex, sz, c0);
            latheTo(t, ex, er, c0);
            latheTo(Step::Feed, sx, er, c0);
            latheTo(Step::Rapid, sx, sz, c0);
        } else {
            latheTo(Step::Rapid, sx, er, c0);
            latheTo(t, ex, er, c0);
            latheTo(box == 92 ? Step::Rapid : Step::Feed, ex, sz, c0);
            latheTo(Step::Rapid, sx, sz, c0);
        }
    }

    // ---- Blok ----
    void block(const QString &s) {
        if (s.isEmpty() || s == QLatin1String("%")) return;
        if (m_d == Dialect::Wire) {
            // Koşul / telafi tabloları, "L/" ve yükseklik satırları hareket değildir
            if (s.contains(QLatin1Char('=')) || s.startsWith(QLatin1String("L/"))) return;
            // Sodick yükseklikleri: solda yazılan profil TP düzlemindedir
            static const QRegularExpression height(QStringLiteral("^(?:N\\d+)?T([PN])(-?[0-9.]+)$"));
            if (const auto h = height.match(s); h.hasMatch()) {
                (h.captured(1) == QLatin1String("P") ? m_tp : m_tn) = h.captured(2).toDouble();
                return;
            }
            // Sodick tel takma: önünde G00 yoksa tel program sıfırında takılıdır (EdgeCAM'in tek delikli programları)
            static const QRegularExpression thread(QStringLiteral("^(?:N\\d+)?T91$"));
            if (std::isnan(x) && std::isnan(y) && thread.match(s).hasMatch()) { x = y = 0; return; }
            if (const int c = int(s.indexOf(QLatin1Char(':'))); c > 0) { dual(s.left(c), s.mid(c + 1)); return; }
        } else if ((s.contains(QLatin1Char('#')) || s.contains(QLatin1String("GOTO")) || s.contains(QLatin1String("END")) || s.contains(QLatin1String("WHILE"))) && macro(s)) {
            return;
        }
        if (s.startsWith(QLatin1Char('O')) && s.size() > 1 && s[1].isDigit()) return;
        const std::vector<Word> w = words(s);
        double V[26];
        bool H[26] = {};
        std::vector<int> gs, ms;  // onda biri: G12.1 = 121
        for (const Word &q : w) {
            if (q.k == 'G') gs.push_back(int(std::lround(q.v * 10)));
            else if (q.k == 'M') ms.push_back(int(std::lround(q.v)));
            else if (q.k >= 'A' && q.k <= 'Z') {
                V[q.k - 'A'] = q.v;
                H[q.k - 'A'] = true;
            }
        }
        const auto has = [&](char k) { return H[k - 'A']; };
        const auto val = [&](char k) { return V[k - 'A']; };
        const auto hasG = [&](int n) { return std::find(gs.begin(), gs.end(), n * 10) != gs.end(); };
        const auto hasM = [&](int n) { return std::find(ms.begin(), ms.end(), n) != ms.end(); };
        if (m_d == Dialect::Wire && (hasG(29) || hasG(104) || hasG(105) || hasG(149) || hasG(249))) return;  // Sodick köşe stratejisi: X hareket değil, değerdir
        // Ondalık noktası: "X10" M80 / Fanuc'ta 0.010 mm okunabilir
        if (!(hasG(4) || hasG(10)))
            for (const Word &q : w)
                if (!q.dot && std::abs(q.v) > 1e-9 && QByteArrayLiteral("XYZUVWIJKR").contains(q.k) && !(hasG(71) || hasG(72) || hasG(73)))
                    add(Issue::Warning, m_line, QStringLiteral("dot"), QStringLiteral("%1%2: ondalık noktası yok, tezgah mikron okuyabilir").arg(QLatin1Char(q.k)).arg(q.v));

        if (has('F')) feed = val('F');
        if (has('S') && !hasG(50)) (hasG(96) || (css && !hasG(97)) ? vc : rpm) = val('S');
        for (int m : ms) {
            if (m_d == Dialect::Wire) {
                if (m == 2 || m == 30) m_end = true;
                continue;
            }
            switch (m) {
            case 3: case 4: spindle = true; break;
            case 5: spindle = false; break;
            case 29: if (!live) spindle = true; break;  // rijit kılavuz: iş milini G84 çevrimi döndürür
            case 13: case 14: if (m_d == Dialect::Lathe) live = true; else spindle = true; break;
            case 15: if (m_d == Dialect::Lathe) live = false; break;
            case 67: cLock = false; break;
            case 68: cLock = m_d == Dialect::Lathe; break;
            case 2: case 30: m_end = true; break;
            default: break;
            }
        }
        if (spindle && has('S') && opt.maxRpm > 0 && !css && val('S') > opt.maxRpm && !hasG(50) && !hasG(96))
            add(Issue::Warning, m_line, QStringLiteral("smax"), QStringLiteral("S%1 tezgahın devir sınırını (%2) aşıyor").arg(val('S')).arg(opt.maxRpm));

        if (m_d == Dialect::Mill) mill(V, H, gs, hasG, hasM);
        else if (m_d == Dialect::Lathe) lathe(V, H, gs, hasG);
        else wire(V, H, gs, hasG);

        if (m_d != Dialect::Wire) {
            if (hasM(98)) call(has('P') ? int(val('P')) : 0, has('H') ? int(val('H')) : 0, has('L') ? int(val('L')) : 1);
            else if (hasM(99)) {
                if (m_calls.empty()) m_end = true;
                else {
                    m_next = m_calls.back();
                    m_calls.pop_back();
                }
            }
        }
    }

    void call(int p, int h, int times) {
        int to = -1;
        if (h > 0 && m_labels.contains(h)) to = m_labels.value(h);
        else if (p > 0 && m_programs.contains(p)) to = m_programs.value(p) + 1;
        if (to < 0) {
            add(Issue::Warning, m_line, QStringLiteral("sub%1/%2").arg(p).arg(h), QStringLiteral("Altprogram bu dosyada yok (M98 %1), çizilmedi").arg(h > 0 ? QStringLiteral("H%1").arg(h) : QStringLiteral("P%1").arg(p)));
            return;
        }
        if (m_calls.size() > 200) {
            add(Issue::Error, m_line, QStringLiteral("recur"), QStringLiteral("Altprogramlar kendini çağırıyor"));
            m_end = true;
            return;
        }
        m_calls.push_back(m_next);
        for (int i = 1; i < std::clamp(times, 1, 1000); ++i) m_calls.push_back(to);
        m_next = to;
    }

    void toolCall(int n) {
        closeTool();
        tool = n;
        ToolUse t;
        t.number = n;
        t.line = m_line;
        t.comment = commentOf(m_lines[m_line]);
        t.firstStep = t.lastStep = out.steps.size();
        out.tools.push_back(t);
        const bool defined = std::any_of(out.toolDefs.begin(), out.toolDefs.end(), [n](const ToolDef &q) { return q.number == n; });
        if (!defined && !opt.knownTools.empty() && std::find(opt.knownTools.begin(), opt.knownTools.end(), n) == opt.knownTools.end())
            add(Issue::Warning, m_line, QStringLiteral("tool%1").arg(n), QStringLiteral("T%1 açık projenin takımları arasında yok, talaş kaldırmada hesaba katılmadı").arg(n));
    }
    void unknownG(int g10) {
        const QString n = g10 % 10 ? QStringLiteral("%1.%2").arg(g10 / 10).arg(g10 % 10) : QString::number(g10 / 10);
        add(Issue::Warning, m_line, QStringLiteral("g") + n, QStringLiteral("G%1 okunmadı, etkisi çizime yansımaz").arg(n));
    }

    template <class G, class M>
    void mill(double *V, bool *H, const std::vector<int> &gs, G hasG, M hasM) {
        const auto has = [&](char k) { return H[k - 'A']; };
        const auto val = [&](char k) { return V[k - 'A']; };
        bool newCycle = false;
        for (int q : gs) {
            switch (q) {
            case 0: case 10: case 20: case 30: g = q / 10; cyc = 0; break;
            case 170: case 180: case 190: plane = q / 10; break;
            case 900: inc = false; break;
            case 910: inc = true; break;
            case 930: invTime = true; break;
            case 940: invTime = false; perRev = false; break;
            case 950: invTime = false; perRev = true; break;
            case 980: g99 = false; break;
            case 990: g99 = true; break;
            case 800: cyc = 0; break;
            case 400: m_comp = 0; break;
            case 410: case 420: m_comp = q / 10; break;
            case 430: lengthOn = true; needLength = false; break;
            case 490: lengthOn = false; break;
            case 730: case 740: case 760: case 810: case 820: case 830: case 840: case 850: case 860: case 870: case 880: case 890:
                newCycle = cyc == 0;
                cyc = q / 10;
                break;
            case 540: case 550: case 560: case 570: case 580: case 590:
                if (m_wcs && m_wcs != q) add(Issue::Info, m_line, QStringLiteral("wcs%1").arg(q), QStringLiteral("G%1 iş koordinatına geçiyor; çizimde bütün sıfırlar üst üste gösterilir").arg(q / 10));
                m_wcs = q;
                break;
            case 541: {  // G54.1 Pn: ek iş sıfırı
                const int k = 1000 + (has('P') ? int(val('P')) : 0);
                if (m_wcs && m_wcs != k) add(Issue::Info, m_line, QStringLiteral("wcs%1").arg(k), QStringLiteral("G54.1 P%1 iş koordinatına geçiyor; çizimde bütün sıfırlar üst üste gösterilir").arg(k - 1000));
                m_wcs = k;
                break;
            }
            case 520: break;
            case 40: case 50: case 51: case 90: case 210: case 280: case 300: case 501: case 640: case 611: case 610: case 690: case 150: break;
            case 200: add(Issue::Error, m_line, QStringLiteral("inch"), QStringLiteral("G20: program inç ölçüsünde")); break;
            default: unknownG(q);
            }
        }
        if (hasG(4)) {
            m_dwell += has('P') ? val('P') / 1000 : has('X') ? val('X') : 0;
            return;
        }
        if (hasM(6)) {
            if (has('T')) m_staged = int(val('T'));
            toolCall(m_staged);
            lengthOn = false;
            needLength = true;
            m_staged = 0;
            return;
        }
        if (has('T')) m_staged = int(val('T'));
        if (hasG(28) || hasG(30)) {  // referansa: o eksenin yeri artık iş koordinatında bilinmez
            if (has('X')) x = kNaN;
            if (has('Y')) y = kNaN;
            if (has('Z')) z = kNaN;
            if (has('A')) a = 0;
            return;
        }
        if (hasG(52)) {  // yerel kaydırma: tezgah kıpırdamaz, takımın koordinatı değişir
            if (has('X')) x += m_shift.x() - val('X'), m_shift.setX(float(val('X')));
            if (has('Y')) y += m_shift.y() - val('Y'), m_shift.setY(float(val('Y')));
            if (has('Z')) z += m_shift.z() - val('Z'), m_shift.setZ(float(val('Z')));
            return;
        }
        if (hasG(10) || hasG(92) || hasG(53) || hasG(65)) return;
        const bool any = has('X') || has('Y') || has('Z') || has('A');
        const auto axis = [&](char k, double cur) { return has(k) ? (inc ? (std::isnan(cur) ? kNaN : cur + val(k)) : val(k)) : cur; };
        if (cyc) {
            const double nx = axis('X', x), ny = axis('Y', y);
            if (newCycle) cycInit = z;
            if (has('R')) cycR = inc ? cycInit + val('R') : val('R');
            if (has('Z')) cycZ = inc ? cycR + val('Z') : val('Z');
            if (!(has('X') || has('Y') || has('Z') || has('R'))) return;
            if (has('P')) m_dwell += val('P') / 1000;
            const int n = std::clamp(has('K') ? int(val('K')) : has('L') ? int(val('L')) : 1, 0, 1000);
            double px = nx, py = ny;
            for (int i = 0; i < n; ++i) {
                if (i && inc) px += has('X') ? val('X') : 0, py += has('Y') ? val('Y') : 0;
                lineTo(Step::Rapid, px, py, z, a);
                lineTo(Step::Rapid, px, py, cycR, a);
                if (cycZ > cycR + 1e-6) addEach(Issue::Error, m_line, QStringLiteral("cycz"), QStringLiteral("Delik dibi (Z%1) R düzleminin (%2) üstünde").arg(cycZ).arg(cycR));
                lineTo(Step::Feed, px, py, cycZ, a);
                // Kılavuzda F = diş adımı: süre için mm/dk'ya çevrilir
                const double cycF = feed;
                if ((cyc == 84 || cyc == 74) && !perRev) {
                    if (feed > 8) addEach(Issue::Warning, m_line, QStringLiteral("tapF"), QStringLiteral("Kılavuzda F%1 yazılmış: M80'de F diş adımı olmalı (M10 için F1.5)").arg(feed));
                    else feed *= std::max(1.0, rpm);
                }
                const bool slow = cyc == 84 || cyc == 74 || cyc == 85 || cyc == 89;
                if (slow) lineTo(Step::Feed, px, py, cycR, a);
                lineTo(Step::Rapid, px, py, g99 || std::isnan(cycInit) ? cycR : cycInit, a);
                feed = cycF;
            }
            return;
        }
        if (!any && !(g >= 2 && (has('I') || has('J') || has('K')))) return;
        const double nx = axis('X', x), ny = axis('Y', y), nz = axis('Z', z), na = axis('A', std::isnan(a) ? 0 : a);
        if (g < 0) {
            add(Issue::Warning, m_line, QStringLiteral("nog"), QStringLiteral("G00 / G01 yazılmadan koordinat verilmiş, hızlı hareket sayıldı"));
            g = 0;
        }
        if (g <= 1) {
            lineTo(g == 0 ? Step::Rapid : Step::Feed, nx, ny, nz, na);
            return;
        }
        // Yay
        if (std::isnan(x) || std::isnan(y) || std::isnan(z)) {
            lineTo(Step::Feed, nx, ny, nz, na);
            return;
        }
        const bool cw = g == 2;
        const Pt p{x, y, z}, q{nx, ny, nz};
        // (birinci, ikinci, üçüncü) eksen: G17 XY Z, G18 ZX Y, G19 YZ X
        const auto pick = [&](const Pt &t) { return plane == 18 ? Pt{t.z, t.x, t.y} : plane == 19 ? Pt{t.y, t.z, t.x} : t; };
        const Pt P = pick(p), Q = pick(q);
        double cp, cq;
        if (has('R')) {
            if (!centerFromR(P.x, P.y, Q.x, Q.y, val('R'), cw, cp, cq)) {
                addEach(Issue::Error, m_line, QStringLiteral("arcR"), QStringLiteral("Yay hatalı: R%1 iki noktaya yetmiyor").arg(val('R')));
                lineTo(Step::Feed, nx, ny, nz, na);
                return;
            }
        } else {
            const double i = has('I') ? val('I') : 0, j = has('J') ? val('J') : 0, k = has('K') ? val('K') : 0;
            const Pt o = pick({i, j, k});
            cp = P.x + o.x;
            cq = P.y + o.y;
            arcCheck(std::hypot(P.x - cp, P.y - cq), std::hypot(Q.x - cp, Q.y - cq));
        }
        arcPoints(P.x, P.y, Q.x, Q.y, cp, cq, cw, [&](double e, double f, double t) {
            const double h = P.z + (Q.z - P.z) * t;
            if (plane == 18) lineTo(Step::Feed, f, h, e, na);
            else if (plane == 19) lineTo(Step::Feed, h, e, f, na);
            else lineTo(Step::Feed, e, f, h, na);
        });
    }
    int m_wcs = 0, m_staged = 0;
    QVector3D m_shift;  // G52

    template <class G>
    void lathe(double *V, bool *H, const std::vector<int> &gs, G hasG) {
        const auto has = [&](char k) { return H[k - 'A']; };
        const auto val = [&](char k) { return V[k - 'A']; };
        int one = 0;  // tek seferlik çevrim
        bool drillNew = false;
        for (int q : gs) {
            switch (q) {
            case 0: case 10: case 20: case 30: case 320: g = q / 10; box = 0; cyc = 0; break;
            case 121: polar = true; polarX = std::isnan(z) ? 0 : z; polarY = 0; break;
            case 131: polar = false; break;
            case 71: if (has('C')) cyl = val('C'); break;
            case 960: css = true; break;
            case 970: css = false; break;
            case 980: perRev = false; break;
            case 990: perRev = true; break;
            case 500: if (has('S')) cap = val('S'); break;
            case 400: m_comp = 0; break;
            case 410: case 420: m_comp = q / 10; break;
            case 700: case 710: case 720: case 730: case 740: case 750: case 760: one = q / 10; break;
            case 800: cyc = 0; break;
            case 810: case 830: case 840: case 850: case 870: case 880: case 890: drillNew = cyc == 0; cyc = q / 10; break;
            case 900: case 920: case 940: box = q / 10; break;
            case 40: case 100: case 180: case 170: case 210: case 280: case 300: case 530: case 540: case 550: case 560: case 570: case 580: case 590: case 690: break;
            case 512: case 502: break;  // poligon tornalama aç / kapat: hareketi değiştirmez
            case 200: add(Issue::Error, m_line, QStringLiteral("inch"), QStringLiteral("G20: program inç ölçüsünde")); break;
            default: unknownG(q);
            }
        }
        if (css && cap <= 0 && hasG(96)) add(Issue::Error, m_line, QStringLiteral("nog50"), QStringLiteral("G96 sabit kesme hızı var, G50 S devir sınırı yok"));
        if (hasG(4)) {
            m_dwell += has('P') ? val('P') / 1000 : has('X') ? val('X') : has('U') ? val('U') : 0;
            return;
        }
        if (has('T')) {
            const int t = int(val('T')), st = t >= 100 ? t / 100 : t;
            if (st != tool && st > 0) {
                if (tool > 0 && !std::isnan(x) && !std::isnan(z) && !out.steps.empty() && x < maxCutZ() + 20 && z < maxCutR() + 10)
                    addEach(Issue::Error, m_line, QStringLiteral("tnear"), QStringLiteral("T%1 takımı parçanın dibinde çağrılıyor (X%2 Z%3): taret dönerken çarpar").arg(st).arg(2 * z, 0, 'f', 1).arg(x, 0, 'f', 1));
                toolCall(st);
            }
            if (t >= 100 && t % 100 != st && t % 100 != 0) addEach(Issue::Warning, m_line, QStringLiteral("toff"), QStringLiteral("T%1: takım %2, ofset %3 farklı").arg(t, 4, 10, QLatin1Char('0')).arg(st).arg(t % 100));
        }
        if (hasG(28) || hasG(30) || hasG(53)) {
            if (has('U') || has('X')) z = kNaN;
            if (has('W') || has('Z')) x = kNaN;
            if (has('H') || has('C')) c0 = 0;
            return;
        }
        if (hasG(10) || hasG(50) || std::find(gs.begin(), gs.end(), 71) != gs.end()) return;  // G07.1 C: yarıçap, hareket değil
        const double nz = has('Z') ? val('Z') : has('W') ? x + val('W') : x;
        const double nr = has('X') ? val('X') / 2 : has('U') ? z + val('U') / 2 : z;
        const double nc = polar ? c0 : has('C') ? val('C') : has('H') ? c0 + val('H') : c0;
        const bool any = has('X') || has('Z') || has('U') || has('W') || has('C') || has('H');

        if (one) {
            multiCycle(one, V, H, nz, nr);
            return;
        }
        if (cyc) {
            const bool side = cyc >= 87;
            if (drillNew) {
                cycInit = side ? z : x;
                cycR = cycInit;
            }
            if (has('R')) cycR = cycInit + (side ? val('R') / 2 : val('R'));
            if (side ? has('X') || has('U') : has('Z') || has('W')) cycZ = side ? nr : nz;
            if (!any) return;
            const double px = side ? nz : x, pr = side ? z : nr;
            latheTo(Step::Rapid, side ? px : cycInit, side ? cycInit : pr, nc);
            if (side) {
                latheTo(Step::Rapid, px, cycR, nc);
                latheTo(Step::Feed, px, cycZ, nc);
                latheTo(Step::Rapid, px, cycInit, nc);
            } else {
                latheTo(Step::Rapid, cycR, pr, nc);
                latheTo(Step::Feed, cycZ, pr, nc);
                latheTo(Step::Rapid, cycInit, pr, nc);
            }
            return;
        }
        if (!any) return;
        if (box) {
            if (has('X') || has('U')) boxX = nr;
            else if (!has('Z') && !has('W')) return;
            if (has('Z') || has('W')) boxZ = nz;
            boxCycle(boxZ, boxX);
            return;
        }
        if (g < 0) {
            add(Issue::Warning, m_line, QStringLiteral("nog"), QStringLiteral("G00 / G01 yazılmadan koordinat verilmiş, hızlı hareket sayıldı"));
            g = 0;
        }
        const Step::Type t = g == 0 ? Step::Rapid : g == 32 ? Step::Thread : Step::Feed;
        if (polar) {
            if (g == 0) add(Issue::Error, m_line, QStringLiteral("g121g0"), QStringLiteral("G12.1 içinde G00 yazılamaz (tezgah alarm verir)"));
            if (g == 2 || g == 3) add(Issue::Warning, m_line, QStringLiteral("g121arc"), QStringLiteral("G12.1 içindeki yay düz çizildi"));
            if (has('Z') || has('W')) {
                const QVector3D p{float(x), float(polarY), float(polarX)}, q{float(nz), float(polarY), float(polarX)};
                checkCut(t);
                if (p != q && !std::isnan(x)) emitStep(t, p, q, c0, c0);
                x = nz;
            }
            if (has('X') || has('U') || has('C')) polarTo(t, has('X') ? val('X') / 2 : polarX, has('C') ? val('C') : polarY);
            return;
        }
        if (g != 2 && g != 3) {
            latheTo(t, nz, nr, nc);
            return;
        }
        if (std::isnan(x) || std::isnan(z)) {
            latheTo(t, nz, nr, nc);
            return;
        }
        // Düzlem (Z, X): arka taretli tezgahta G03 saatin tersine (Z sağa, X yukarı)
        const bool cw = g == 2;
        double cp, cq;
        if (has('R')) {
            if (!centerFromR(x, z, nz, nr, val('R'), cw, cp, cq)) {
                addEach(Issue::Error, m_line, QStringLiteral("arcR"), QStringLiteral("Yay hatalı: R%1 iki noktaya yetmiyor").arg(val('R')));
                latheTo(Step::Feed, nz, nr, nc);
                return;
            }
        } else {
            cp = x + (has('K') ? val('K') : 0);
            cq = z + (has('I') ? val('I') : 0);
            arcCheck(std::hypot(x - cp, z - cq), std::hypot(nz - cp, nr - cq));
        }
        arcPoints(x, z, nz, nr, cp, cq, cw, [&](double e, double f, double) { latheTo(Step::Feed, e, f, nc); });
    }
    double m_maxZ = -1e30, m_maxR = -1e30;
    size_t m_seen = 0;
    void seeCuts() {
        for (; m_seen < out.steps.size(); ++m_seen) {
            const Step &s = out.steps[m_seen];
            if (s.type == Step::Rapid) continue;
            m_maxZ = std::max({m_maxZ, double(s.from.x()), double(s.to.x())});
            m_maxR = std::max({m_maxR, std::hypot(double(s.from.y()), double(s.from.z())), std::hypot(double(s.to.y()), double(s.to.z()))});
        }
    }
    double maxCutZ() { seeCuts(); return m_maxZ; }
    double maxCutR() { seeCuts(); return m_maxR; }

    void multiCycle(int one, double *V, bool *H, double nz, double nr) {
        const auto has = [&](char k) { return H[k - 'A']; };
        const auto val = [&](char k) { return V[k - 'A']; };
        const double sx = x, sr = z;  // başlangıç noktası (Z, yarıçap)
        if (one == 70 || one == 71 || one == 72 || one == 73) {
            if (!has('P')) {  // birinci satır
                m_c1 = {one == 72 ? (has('W') ? val('W') : 1) : has('U') ? val('U') : 1, has('R') ? val('R') : 0.5, has('W') ? val('W') : 0, has('R') ? std::max(1, int(val('R'))) : 1};
                return;
            }
            if (std::isnan(sx) || std::isnan(sr)) return;
            int last = m_line;
            std::vector<QPointF> c = contour(int(val('P')), int(val('Q')), &last);
            if (one != 70 && last > m_line) m_next = last + 1;  // profil satırları çevrimin içinde
            if (c.empty()) return;
            // Kapsama: seçilen profil dışarıdan mı içeriden mi yaklaşılıyor
            double cmax = -1e30;
            for (const QPointF &p : c) cmax = std::max(cmax, p.y());
            const bool outside = sr >= cmax - 1e-6;
            if (one == 70) {
                latheTo(Step::Rapid, c[0].x(), c[0].y(), c0);
                for (size_t i = 1; i < c.size(); ++i) latheTo(Step::Feed, c[i].x(), c[i].y(), c0);
                latheTo(Step::Rapid, c.back().x(), sr, c0);
                latheTo(Step::Rapid, sx, sr, c0);
                return;
            }
            for (QPointF &p : c) p += QPointF(has('W') ? val('W') : 0, has('U') ? val('U') / 2 : 0);
            const double sg = outside ? 1 : -1, d = std::max(0.02, std::abs(m_c1.d)), e = std::abs(m_c1.r);
            if (one == 73) {
                for (int k = 0; k < m_c1.n; ++k) {
                    const double f = m_c1.n > 1 ? 1.0 - double(k) / (m_c1.n - 1) : 0;
                    const QPointF o(m_c1.w * f, m_c1.d * f);
                    latheTo(Step::Rapid, c[0].x() + o.x(), c[0].y() + o.y(), c0);
                    for (size_t i = 1; i < c.size(); ++i) latheTo(Step::Feed, c[i].x() + o.x(), c[i].y() + o.y(), c0);
                    latheTo(Step::Rapid, sx, sr, c0);
                }
                return;
            }
            // Profilin bu seviyeye ilk ulaştığı yer
            const auto reach = [&](double lev, bool face) {
                for (size_t i = 1; i < c.size(); ++i) {
                    const double v0 = face ? c[i - 1].x() : sg * c[i - 1].y(), v1 = face ? c[i].x() : sg * c[i].y();
                    if (v0 <= lev + 1e-9 && v1 > lev + 1e-9) {
                        const double k = (lev - v0) / (v1 - v0);
                        return face ? c[i - 1].y() + (c[i].y() - c[i - 1].y()) * k : c[i - 1].x() + (c[i].x() - c[i - 1].x()) * k;
                    }
                }
                return face ? c.back().y() : c.back().x();
            };
            if (one == 71) {
                const double end = sg * c[0].y();
                for (double lev = sg * sr - d; lev > end - d + 1e-6; lev -= d) {
                    const double l = std::max(lev, end), r = sg * l;
                    latheTo(Step::Rapid, sx, r, c0);
                    const double zz = reach(l, false);
                    latheTo(Step::Feed, zz, r, c0);
                    latheTo(Step::Feed, zz + e, r + sg * e, c0);
                    latheTo(Step::Rapid, sx, r + sg * e, c0);
                    if (l <= end) break;
                }
                latheTo(Step::Rapid, sx, c[0].y(), c0);
            } else {
                const double end = c[0].x();
                for (double lev = sx - d; lev > end - d + 1e-6; lev -= d) {
                    const double l = std::max(lev, end);
                    latheTo(Step::Rapid, l, sr, c0);
                    const double rr = reach(l, true);
                    latheTo(Step::Feed, l, rr, c0);
                    latheTo(Step::Feed, l + e, rr + sg * e, c0);
                    latheTo(Step::Rapid, l + e, sr, c0);
                    if (l <= end) break;
                }
                latheTo(Step::Rapid, c[0].x(), sr, c0);
            }
            for (const QPointF &p : c) latheTo(Step::Feed, p.x(), p.y(), c0);
            // Son pasodan da 45° geri çekilir, sonra başlangıca döner
            latheTo(Step::Feed, c.back().x() + e, c.back().y() + sg * e, c0);
            latheTo(Step::Rapid, one == 71 ? c.back().x() + e : sx, one == 71 ? sr : c.back().y() + sg * e, c0);
            latheTo(Step::Rapid, sx, sr, c0);
            return;
        }
        if (!(has('X') || has('Z') || has('U') || has('W'))) return;  // R0.5 / P.. Q.. R.. ilk satırı
        if (std::isnan(sx) || std::isnan(sr)) return;
        if (one == 76) {
            const double h = has('P') ? val('P') / 1000 : 0.5, q = has('Q') ? std::max(0.02, val('Q') / 1000) : 0.2;
            const double sg = nr < sr ? 1 : -1;  // dış diş: +, iç diş: -
            const double top = nr + sg * h, taper = has('R') ? val('R') : 0;  // konik diş: başlangıç ile son arasındaki yarıçap farkı
            const int n = std::clamp(int(std::ceil(h / q * h / q)), 1, 60);
            for (int k = 1; k <= n; ++k) {
                const double r = top - sg * std::min(h, q * std::sqrt(double(k)));
                latheTo(Step::Rapid, sx, r + taper, c0);
                latheTo(Step::Thread, nz, r, c0);
                latheTo(Step::Rapid, nz, sr, c0);
                latheTo(Step::Rapid, sx, sr, c0);
            }
            return;
        }
        // G74 (alından, Z'de gagalar) / G75 (kanal, X'te gagalar)
        const bool g75 = one == 75;
        const double step = std::abs(g75 ? (has('Q') ? val('Q') : 0) : (has('P') ? val('P') : 0)) / 1000;
        const double span = g75 ? nz - sx : nr - sr;
        const int n = step > 1e-6 ? std::clamp(int(std::ceil(std::abs(span) / step - 1e-6)), 0, 2000) : 0;
        for (int k = 0; k <= n; ++k) {
            const double o = n ? (k == n ? span : (span > 0 ? 1 : -1) * step * k) : (std::abs(span) > 1e-9 && k ? span : 0);
            if (g75) {
                latheTo(Step::Rapid, sx + o, sr, c0);
                latheTo(Step::Feed, sx + o, nr, c0);
                latheTo(Step::Rapid, sx + o, sr, c0);
            } else {
                latheTo(Step::Rapid, sx, sr + o, c0);
                latheTo(Step::Feed, nz, sr + o, c0);
                latheTo(Step::Rapid, sx, sr + o, c0);
            }
        }
        latheTo(Step::Rapid, sx, sr, c0);
    }

    // Sodick 4 eksen: "TP düzlemindeki hareket : TN düzlemindeki hareket", her yanın G kodu ve koordinatı kendinde kalır
    struct Side { int g = 1; double x = NAN, y = NAN; };
    Side m_side[2];
    double m_tp = 0, m_tn = 0;
    void dual(const QString &a, const QString &b) {
        std::vector<QPointF> pts[2];
        for (int k = 0; k < 2; ++k) {
            Side &d = m_side[k];
            if (std::isnan(d.x)) d.x = x, d.y = y;
            double nx = d.x, ny = d.y, i = 0, j = 0;
            for (const Word &w : words(k ? b : a)) {
                if (w.k == 'G' && w.v <= 3) d.g = int(w.v);
                else if (w.k == 'X') nx = w.v;
                else if (w.k == 'Y') ny = w.v;
                else if (w.k == 'I') i = w.v;
                else if (w.k == 'J') j = w.v;
            }
            pts[k].push_back(QPointF(d.x, d.y));
            if (d.g >= 2) {
                arcCheck(std::hypot(i, j), std::hypot(nx - d.x - i, ny - d.y - j));
                arcPoints(d.x, d.y, nx, ny, d.x + i, d.y + j, d.g == 2, [&](double e, double f, double) { pts[k].push_back(QPointF(e, f)); });
            } else {
                pts[k].push_back(QPointF(nx, ny));
            }
            d.x = nx;
            d.y = ny;
        }
        const size_t n = std::max(pts[0].size(), pts[1].size()) - 1;
        const auto at = [&](int k, size_t m) {
            const double u = double(m) / double(n) * double(pts[k].size() - 1);
            const size_t q = std::min(size_t(u), pts[k].size() - 2);
            return pts[k][q] + (pts[k][q + 1] - pts[k][q]) * (u - double(q));
        };
        const int up = m_tp >= m_tn ? 0 : 1;
        for (size_t m = 1; m <= n; ++m) {
            const QPointF p = at(1 - up, m), w0 = at(up, m - 1) - at(1 - up, m - 1), w1 = at(up, m) - p;
            if (m == 1 && !std::isnan(x)) x = at(1 - up, 0).x(), y = at(1 - up, 0).y();
            lineTo(Step::Feed, p.x(), p.y(), 0, 0);
            out.steps.back().uvFrom = QVector2D(float(w0.x()), float(w0.y()));
            out.steps.back().uvTo = QVector2D(float(w1.x()), float(w1.y()));
        }
    }

    template <class G>
    void wire(double *V, bool *H, const std::vector<int> &gs, G hasG) {
        const auto has = [&](char k) { return H[k - 'A']; };
        const auto val = [&](char k) { return V[k - 'A']; };
        for (int q : gs) {
            switch (q) {
            case 0: case 10: case 20: case 30: g = q / 10; break;
            case 900: inc = false; break;
            case 910: inc = true; break;
            case 400: m_comp = 0; break;
            case 410: case 420: m_comp = q / 10; break;
            case 1400: case 1410: case 1420: m_side[0] = m_side[1] = Side(); break;  // 4 eksen telafisi
            case 500: case 510: case 520: case 540: case 550: case 560: case 570: case 580: case 590: case 740: case 750: case 920: case 40: case 210: break;
            default: unknownG(q);
            }
        }
        if (hasG(4)) return;
        if (hasG(92)) {
            if (has('X')) x = val('X');
            if (has('Y')) y = val('Y');
            return;
        }
        if (!(has('X') || has('Y') || has('U') || has('V') || has('I') || has('J')) || g < 0) return;
        const auto axis = [&](char k, double cur) { return has(k) ? (inc ? cur + val(k) : val(k)) : cur; };
        const double nx = axis('X', x), ny = axis('Y', y), nu = has('U') ? val('U') : u, nv = has('V') ? val('V') : v;
        const size_t from = out.steps.size();
        if (g <= 1 || std::isnan(x) || std::isnan(y)) {
            lineTo(g == 0 ? Step::Rapid : Step::Feed, nx, ny, 0, 0);
        } else {
            double cp, cq;
            const bool cw = g == 2;
            bool ok = true;
            if (has('R')) ok = centerFromR(x, y, nx, ny, val('R'), cw, cp, cq);
            else {
                cp = x + (has('I') ? val('I') : 0);
                cq = y + (has('J') ? val('J') : 0);
                arcCheck(std::hypot(x - cp, y - cq), std::hypot(nx - cp, ny - cq));
            }
            if (ok) arcPoints(x, y, nx, ny, cp, cq, cw, [&](double e, double f, double) { lineTo(Step::Feed, e, f, 0, 0); });
            else lineTo(Step::Feed, nx, ny, 0, 0);
        }
        const size_t n = out.steps.size() - from;
        for (size_t i = 0; i < n; ++i) {
            const auto uv = [&](double k) { return QVector2D(float(u + (nu - u) * k), float(v + (nv - v) * k)); };
            out.steps[from + i].uvFrom = uv(double(i) / double(n));
            out.steps[from + i].uvTo = uv(double(i + 1) / double(n));
        }
        u = nu;
        v = nv;
    }
};

}  // namespace

int Program::count(Issue::Level l) const {
    return int(std::count_if(issues.begin(), issues.end(), [l](const Issue &i) { return i.level == l; }));
}

int Program::stepAtLine(int line) const {
    int best = -1, bestLine = -1;
    for (int i = 0; i < int(steps.size()); ++i) {
        const int l = steps[size_t(i)].line;
        if (l == line) {
            // o satırın ilk yürütülüşündeki son hareket
            while (i + 1 < int(steps.size()) && steps[size_t(i + 1)].line == line) ++i;
            return i;
        }
        if (l < line && l >= bestLine) {
            best = i;
            bestLine = l;
        }
    }
    return best;
}

Program read(const QString &code, Dialect d, const Options &opt) {
    Reader r(code, d, opt);
    r.run();
    return std::move(r.out);
}

}  // namespace nc

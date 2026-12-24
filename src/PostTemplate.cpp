#include "PostTemplate.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSettings>

namespace {
const char *const kKeys[] = {"bas", "ilk", "takimOnce", "takim", "son"};

QString code(const QString &line) {  // yorumsuz, büyük harf, boşluksuz
    QString s = line;
    s.remove(QRegularExpression(QStringLiteral("\\([^)]*\\)")));
    return s.toUpper().remove(QLatin1Char(' '));
}
bool word(const QString &c, const QString &w) {  // M6 aranırken M06 da bulunur, M60 bulunmaz
    return QRegularExpression(QStringLiteral("%1(?![0-9.])").arg(QString(w).insert(1, QStringLiteral("0*")))).match(c).hasMatch();
}
bool retracts(const QString &block) {
    for (const QString &l : block.split(QLatin1Char('\n'))) {
        const QString c = code(l);
        if ((word(c, QStringLiteral("G28")) || word(c, QStringLiteral("G30")) || word(c, QStringLiteral("G53"))) && c.contains(QLatin1Char('Z'))) return true;
    }
    return false;
}
// Bölüm bitince G90 mı G91 mi açık (-1: dokunulmadı)
int distanceMode(const QString &block) {
    int m = -1;
    for (const QString &l : block.split(QLatin1Char('\n'))) {
        const QString c = code(l);
        if (word(c, QStringLiteral("G91"))) m = 91;
        if (word(c, QStringLiteral("G90"))) m = 90;
    }
    return m;
}
}  // namespace

PostTemplate::PostTemplate() {
    text[Start] = QStringLiteral("G21 G49 G80 G90 G40");
    text[First] = QStringLiteral("G28 G91 Z0 H0\nG28 X0 Y0");
    text[Leave] = QStringLiteral("M9\nG28 G91 Z0\nM5");
    text[Change] = QStringLiteral("G90 G94\nT{T} M06 ({TAKIM})\nG{SIFIR}\nT{SONRAKI}\n{HIZLI_MOD}\nG49");
    text[End] = QStringLiteral("M9\nM5\nG28 G91 Z0\n{A_SIFIR}\nG28 G91 Y0\nM30");
}

QString PostTemplate::title(int b) {
    switch (b) {
    case Start: return QStringLiteral("Program başı");
    case First: return QStringLiteral("İlk takımdan önce");
    case Leave: return QStringLiteral("Takım bırakılırken");
    case Change: return QStringLiteral("Takım değişimi");
    default: return QStringLiteral("Program sonu");
    }
}

QString PostTemplate::hint(int b) {
    switch (b) {
    case Start: return QStringLiteral("Program adı ve takım listesinden sonra bir kez yazılır.");
    case First: return QStringLiteral("İlk takım çağrılmadan önce bir kez yazılır: eksenler referansa gider.");
    case Leave: return QStringLiteral("Her takım değişiminden önce, eski takım iş milindeyken yazılır.");
    case Change: return QStringLiteral("Her takımda yazılır. Ardından devir, ilk konum ve G43 boy telafisi gelir.");
    default: return QStringLiteral("Son işlemden sonra bir kez yazılır.");
    }
}

QStringList PostTemplate::names(int b) {
    QStringList l;
    if (b == Change || b == Leave) l << QStringLiteral("T") << QStringLiteral("TAKIM") << QStringLiteral("CAP") << QStringLiteral("H");
    if (b == Change) l << QStringLiteral("SONRAKI") << QStringLiteral("HIZLI_MOD");
    if (b == End) l << QStringLiteral("A_SIFIR");
    l << QStringLiteral("SIFIR") << QStringLiteral("PROGRAM") << QStringLiteral("NO");
    return l;
}

QString PostTemplate::meaning(const QString &n) {
    static const QHash<QString, QString> m{
        {QStringLiteral("T"), QStringLiteral("Takım numarası")},
        {QStringLiteral("TAKIM"), QStringLiteral("Takım adı")},
        {QStringLiteral("CAP"), QStringLiteral("Takım çapı")},
        {QStringLiteral("H"), QStringLiteral("Boy telafi numarası")},
        {QStringLiteral("SONRAKI"), QStringLiteral("Sıradaki takımın numarası. Son takımda satır yazılmaz")},
        {QStringLiteral("HIZLI_MOD"), QStringLiteral("Yüksek hız modu açıksa G5 P10000, kapalıysa satır yazılmaz")},
        {QStringLiteral("A_SIFIR"), QStringLiteral("4. eksen döndüyse A sıfıra döner, dönmediyse satır yazılmaz")},
        {QStringLiteral("SIFIR"), QStringLiteral("İş sıfırı: 54, 55...")},
        {QStringLiteral("PROGRAM"), QStringLiteral("Program adı")},
        {QStringLiteral("NO"), QStringLiteral("Program numarası")}};
    return m.value(n);
}

QStringList PostTemplate::lines(int block, const QHash<QString, QString> &values) const {
    static const QRegularExpression re(QStringLiteral("\\{([^{}]*)\\}"));
    QStringList out;
    for (QString l : text[size_t(block)].split(QLatin1Char('\n'))) {
        l = l.trimmed();
        if (l.isEmpty()) continue;
        QString r;
        int at = 0;
        bool drop = false;
        for (auto it = re.globalMatch(l); it.hasNext();) {
            const auto m = it.next();
            const QString v = values.value(m.captured(1).trimmed().toUpper());
            drop = drop || v.isEmpty();
            r += l.mid(at, m.capturedStart() - at) + v;
            at = int(m.capturedEnd());
        }
        if (!drop) out << (r + l.mid(at)).split(QLatin1Char('\n'));
    }
    return out;
}

PostTemplate::Check PostTemplate::check() const {
    Check c;
    static const QRegularExpression re(QStringLiteral("\\{([^{}]*)\\}"));
    for (int b = 0; b < Count; ++b) {
        const QStringList ls = text[size_t(b)].split(QLatin1Char('\n'));
        for (int i = 0; i < ls.size(); ++i) {
            const QString where = QStringLiteral("%1, satır %2: ").arg(title(b)).arg(i + 1);
            QString rest = ls[i];
            for (auto it = re.globalMatch(ls[i]); it.hasNext();) {
                const QString n = it.next().captured(1).trimmed().toUpper();
                if (!names(b).contains(n)) c.errors << where + (meaning(n).isEmpty() ? QStringLiteral("{%1} tanınmıyor").arg(n) : QStringLiteral("{%1} bu bölümde kullanılamaz").arg(n));
            }
            rest.remove(re);
            if (rest.contains(QLatin1Char('{')) || rest.contains(QLatin1Char('}'))) c.errors << where + QStringLiteral("süslü parantez kapanmamış");
            if (rest.count(QLatin1Char('(')) != rest.count(QLatin1Char(')'))) c.errors << where + QStringLiteral("yorum parantezi kapanmamış");
            for (const QChar ch : rest)
                if (ch.unicode() > 126 || (ch.unicode() < 32 && ch != QLatin1Char('\t'))) {
                    c.errors << where + QStringLiteral("\"%1\" tezgahta okunmaz, Türkçe harf kullanmayın").arg(ch);
                    break;
                }
            if (rest.contains(QLatin1Char('%'))) c.errors << where + QStringLiteral("% işareti programı bitirir");
            const QString k = code(rest);
            if (word(k, QStringLiteral("G20"))) c.errors << where + QStringLiteral("G20 inç ölçüsüne geçirir, program milimetredir");
            if (b != End && (word(k, QStringLiteral("M30")) || word(k, QStringLiteral("M2")))) c.errors << where + QStringLiteral("program burada biter");
        }
    }
    const QString change = code(QString(text[Change]).replace(QLatin1Char('\n'), QLatin1Char(' ')));
    static const QRegularExpression wcs(QStringLiteral("G(\\{SIFIR\\}|5[4-9])"));
    if (!wcs.match(code(text[Change])).hasMatch()) c.errors << QStringLiteral("Takım değişimi: iş sıfırı yok. G{SIFIR} satırı olmalı");
    else if (!text[Change].toUpper().contains(QStringLiteral("{SIFIR}"))) c.warnings << QStringLiteral("Takım değişimi: iş sıfırı sabit yazılmış, ikinci bağlamada da aynı sıfır kullanılır");
    if (distanceMode(text[Change]) == 91 || (distanceMode(text[Change]) < 0 && (distanceMode(text[Leave]) == 91 || distanceMode(text[First]) == 91 || distanceMode(text[Start]) != 90)))
        c.errors << QStringLiteral("Takım değişimi: G91 açık kalıyor, takım yanlış yere gider. Bölüme G90 ekleyin");
    if (!change.contains(QStringLiteral("T{T}")) || !word(change, QStringLiteral("M6"))) c.warnings << QStringLiteral("Takım değişimi: T{T} M06 yok, takım çağrılmıyor");
    if (!retracts(text[First])) c.warnings << QStringLiteral("İlk takımdan önce: Z referansa çıkmıyor (G28 / G30 / G53)");
    if (!retracts(text[Leave])) c.warnings << QStringLiteral("Takım bırakılırken: Z yukarı çıkmıyor (G28 / G30 / G53)");
    if (!retracts(text[End])) c.warnings << QStringLiteral("Program sonu: Z yukarı çıkmıyor (G28 / G30 / G53)");
    bool ends = false, stops = false;
    for (const QString &l : text[End].split(QLatin1Char('\n'))) {
        const QString k = code(l);
        ends = ends || word(k, QStringLiteral("M30")) || word(k, QStringLiteral("M2")) || word(k, QStringLiteral("M99"));
        stops = stops || word(k, QStringLiteral("M5")) || word(k, QStringLiteral("M30"));
    }
    if (!ends) c.errors << QStringLiteral("Program sonu: M30 yok");
    if (!stops) c.warnings << QStringLiteral("Program sonu: iş mili durmuyor (M5)");
    if (!text[End].toUpper().contains(QStringLiteral("{A_SIFIR}"))) c.warnings << QStringLiteral("Program sonu: {A_SIFIR} yok, 4. eksen işinde A sıfıra dönmez");
    return c;
}

PostTemplate PostTemplate::load(QSettings &st) {
    PostTemplate t;
    const QJsonObject o = QJsonDocument::fromJson(st.value(QStringLiteral("post/satirlar")).toByteArray()).object();
    PostTemplate r = t;
    for (int b = 0; b < Count; ++b)
        if (const QJsonValue v = o[QLatin1String(kKeys[b])]; v.isString()) r.text[size_t(b)] = v.toString();
    return r.check().errors.isEmpty() ? r : t;  // bozuk ayar koda girmez
}

void PostTemplate::save(QSettings &st) const {
    const PostTemplate def;
    QJsonObject o;  // yalnız değiştirilenler: sonraki sürümde iyileşen satırlar gelir
    for (int b = 0; b < Count; ++b)
        if (text[size_t(b)] != def.text[size_t(b)]) o[QLatin1String(kKeys[b])] = text[size_t(b)];
    if (o.isEmpty()) st.remove(QStringLiteral("post/satirlar"));
    else st.setValue(QStringLiteral("post/satirlar"), QJsonDocument(o).toJson(QJsonDocument::Compact));
}

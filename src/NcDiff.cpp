#include "NcDiff.h"

#include <QHash>
#include <algorithm>

namespace ncdiff {
namespace {
struct Matcher {
    const std::vector<int> &a, &b;   // satır kimlikleri
    std::vector<int> &match;         // a satırı -> b satırı

    void run(int a0, int a1, int b0, int b1) {
        while (a0 < a1 && b0 < b1 && a[size_t(a0)] == b[size_t(b0)]) match[size_t(a0++)] = b0++;
        while (a0 < a1 && b0 < b1 && a[size_t(a1 - 1)] == b[size_t(b1 - 1)]) match[size_t(--a1)] = --b1;
        if (a0 >= a1 || b0 >= b1) return;
        if (qint64(a1 - a0) * (b1 - b0) <= 4000000) return table(a0, a1, b0, b1);
        // Büyük öbek: iki tarafta da bir kez geçen satırlar dayanak olur (sırası bozulmayan en uzun dizi)
        struct Seen { int na = 0, nb = 0, ia = 0, ib = 0; };
        QHash<int, Seen> seen;
        for (int i = a0; i < a1; ++i) { Seen &s = seen[a[size_t(i)]]; ++s.na; s.ia = i; }
        for (int i = b0; i < b1; ++i) { Seen &s = seen[b[size_t(i)]]; ++s.nb; s.ib = i; }
        std::vector<std::pair<int, int>> uniq;
        for (int i = a0; i < a1; ++i) {
            const Seen s = seen.value(a[size_t(i)]);
            if (s.na == 1 && s.nb == 1) uniq.push_back({i, s.ib});
        }
        if (uniq.empty()) return;  // ortak dayanak yok: öbek tümden değişmiş sayılır
        std::vector<int> tails, prev(uniq.size(), -1);
        for (int i = 0; i < int(uniq.size()); ++i) {
            const auto it = std::lower_bound(tails.begin(), tails.end(), uniq[size_t(i)].second, [&](int t, int v) { return uniq[size_t(t)].second < v; });
            if (it != tails.begin()) prev[size_t(i)] = *(it - 1);
            if (it == tails.end()) tails.push_back(i);
            else *it = i;
        }
        std::vector<std::pair<int, int>> chain;
        for (int i = tails.back(); i >= 0; i = prev[size_t(i)]) chain.push_back(uniq[size_t(i)]);
        std::reverse(chain.begin(), chain.end());
        int pa = a0, pb = b0;
        for (const auto &c : chain) {
            run(pa, c.first, pb, c.second);
            match[size_t(c.first)] = c.second;
            pa = c.first + 1;
            pb = c.second + 1;
        }
        run(pa, a1, pb, b1);
    }

    // En uzun ortak dizi
    void table(int a0, int a1, int b0, int b1) {
        const int n = a1 - a0, m = b1 - b0;
        std::vector<int> t(size_t(n + 1) * size_t(m + 1), 0);
        const auto at = [&](int i, int j) -> int & { return t[size_t(i) * size_t(m + 1) + size_t(j)]; };
        for (int i = n - 1; i >= 0; --i)
            for (int j = m - 1; j >= 0; --j)
                at(i, j) = a[size_t(a0 + i)] == b[size_t(b0 + j)] ? at(i + 1, j + 1) + 1 : std::max(at(i + 1, j), at(i, j + 1));
        for (int i = 0, j = 0; i < n && j < m;) {
            if (a[size_t(a0 + i)] == b[size_t(b0 + j)]) { match[size_t(a0 + i)] = b0 + j; ++i; ++j; }
            else if (at(i + 1, j) >= at(i, j + 1)) ++i;
            else ++j;
        }
    }
};
}  // namespace

QString normal(const QString &line, const Options &o) {
    QString s;
    int depth = 0;
    for (const QChar c : line) {
        if (o.ignoreComments) {
            if (c == QLatin1Char('(')) { ++depth; continue; }
            if (c == QLatin1Char(')')) { depth = std::max(0, depth - 1); continue; }
            if (depth) continue;
            if (c == QLatin1Char(';')) break;
        }
        if (!c.isSpace()) s += c.toUpper();
    }
    if (o.ignoreNumbers && s.startsWith(QLatin1Char('N'))) {
        int k = 1;
        while (k < s.size() && s[k].isDigit()) ++k;
        if (k > 1) s.remove(0, k);
    }
    return s;
}

Result compare(const QStringList &la, const QStringList &lb, const Options &o) {
    QHash<QString, int> ids;
    const auto keys = [&](const QStringList &l) {
        std::vector<int> k;
        k.reserve(size_t(l.size()));
        for (const QString &s : l) {
            const QString n = normal(s, o);
            auto it = ids.find(n);
            if (it == ids.end()) it = ids.insert(n, int(ids.size()));
            k.push_back(*it);
        }
        return k;
    };
    const std::vector<int> a = keys(la), b = keys(lb);
    std::vector<int> match(a.size(), -1);
    Matcher{a, b, match}.run(0, int(a.size()), 0, int(b.size()));

    Result r;
    int i = 0, j = 0;
    const int na = int(a.size()), nb = int(b.size());
    while (i < na || j < nb) {
        if (i < na && match[size_t(i)] == j) {
            r.rows.push_back({Row::Same, i++, j++});
            continue;
        }
        int i1 = i;
        while (i1 < na && match[size_t(i1)] < 0) ++i1;
        const int j1 = i1 < na ? match[size_t(i1)] : nb;
        r.blocks.push_back(int(r.rows.size()));
        // Öbekte karşılıklı satırlar "değişti", fazlası "eklendi" / "silindi"
        while (i < i1 || j < j1) {
            Row w;
            w.kind = i < i1 && j < j1 ? Row::Changed : i < i1 ? Row::Removed : Row::Added;
            if (i < i1) w.a = i++;
            if (j < j1) w.b = j++;
            (w.kind == Row::Changed ? r.changed : w.kind == Row::Added ? r.added : r.removed)++;
            r.rows.push_back(w);
        }
    }
    return r;
}

std::vector<Word> words(const QString &s) {
    std::vector<Word> out;
    const int n = int(s.size());
    for (int i = 0; i < n;) {
        if (s[i].isSpace()) { ++i; continue; }
        const int at = i;
        if (s[i] == QLatin1Char('(')) {
            while (i < n && s[i] != QLatin1Char(')')) ++i;
            i = std::min(n, i + 1);
        } else {
            ++i;
            while (i < n && !s[i].isSpace() && !s[i].isLetter() && s[i] != QLatin1Char('(')) ++i;
        }
        out.push_back({at, i - at});
    }
    return out;
}

void wordDiff(const QString &a, const QString &b, std::vector<Word> &onlyA, std::vector<Word> &onlyB) {
    const std::vector<Word> wa = words(a), wb = words(b);
    QHash<QString, int> ids;
    const auto keys = [&](const QString &s, const std::vector<Word> &w) {
        std::vector<int> k;
        for (const Word &q : w) {
            const QString t = s.mid(q.at, q.size).toUpper();
            auto it = ids.find(t);
            if (it == ids.end()) it = ids.insert(t, int(ids.size()));
            k.push_back(*it);
        }
        return k;
    };
    const std::vector<int> ka = keys(a, wa), kb = keys(b, wb);
    std::vector<int> match(ka.size(), -1);
    Matcher{ka, kb, match}.run(0, int(ka.size()), 0, int(kb.size()));
    onlyA.clear();
    onlyB.clear();
    std::vector<bool> used(kb.size(), false);
    for (size_t i = 0; i < ka.size(); ++i) {
        if (match[i] < 0) onlyA.push_back(wa[i]);
        else used[size_t(match[i])] = true;
    }
    for (size_t i = 0; i < kb.size(); ++i)
        if (!used[i]) onlyB.push_back(wb[i]);
}
}  // namespace ncdiff

#pragma once
// İki NC programını satır satır karşılaştırır (ekran NcCompareDialog'da)
#include <QString>
#include <QStringList>
#include <vector>

namespace ncdiff {

struct Options {
    bool ignoreNumbers = true;    // N10, N20...
    bool ignoreComments = true;   // (...) ve ; sonrası
};
struct Row {
    enum Kind { Same, Changed, Added, Removed } kind = Same;
    int a = -1, b = -1;           // eski / yeni programdaki satır (0'dan), yoksa -1
};
struct Result {
    std::vector<Row> rows;
    int changed = 0, added = 0, removed = 0;
    std::vector<int> blocks;      // her değişiklik öbeğinin ilk satırı (rows)
    bool same() const { return blocks.empty(); }
};
// Karşılaştırılan hali: boşluksuz, büyük harf, ayara göre N numarasız ve açıklamasız
QString normal(const QString &line, const Options &o);
Result compare(const QStringList &a, const QStringList &b, const Options &o = {});
// Satırın sözcükleri (G1, X12.5, (açıklama)): başlangıç, uzunluk
struct Word { int at = 0, size = 0; };
std::vector<Word> words(const QString &line);
// Değişen satırda karşılığı olmayan sözcükler
void wordDiff(const QString &a, const QString &b, std::vector<Word> &onlyA, std::vector<Word> &onlyB);

}  // namespace ncdiff

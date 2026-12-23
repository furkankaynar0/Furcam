#pragma once
// Tezgah başı kağıdı: bir bağlama = bir A4 sayfa. Resim, sıfır yeri, bağlama, takımlar (bağlama boyu), işlemler ve süre.
#include <QColor>
#include <QDialog>
#include <QImage>
#include <QPainter>
#include <QPair>
#include <QString>
#include <QStringList>
#include <vector>

class Mesh;
struct Bounds;
class QVector3D;

namespace sheet {

struct ToolLine {
    QString t, name, detail, stick;  // T01, ad, çap / uç, bağlama boyu
};
struct OpLine {
    QString name, t, speed, feed, time;
};
struct Page {
    QString title;                               // "Bağlama 1 · G54"
    QImage picture;                              // solda büyük resim
    QImage picture2;                             // sıfır yeri (üstten) ya da boş
    QString caption, caption2;
    std::vector<QPair<QString, QString>> info;
    std::vector<ToolLine> tools;
    std::vector<OpLine> ops;
    QString total;                               // toplam süre
    QStringList warnings;
};
struct Sheet {
    QString module;                              // "Freze" / "Torna"
    QString part, program, machine, date;
    QColor accent = QColor(0xE8, 0x6A, 0x17);
    QString stickTitle = QStringLiteral("Bağlama boyu");
    std::vector<Page> pages;
};

// Çizim 210 x 297 birimlik (mm) sayfaya yapılır. Uzun listeler devam sayfasına taşar.
int pageCount(const Sheet &s);
void paintPage(QPainter &p, const Sheet &s, int page);
bool writePdf(const Sheet &s, const QString &path);
QImage pageImage(const Sheet &s, int page, int width);

// Kağıda yazı (yükseklik mm); teklif kağıdı da kullanır
void label(QPainter &p, const QRectF &r, const QString &s, double mm, const QColor &c, bool bold, int align);

// Freze resimleri: kütük kutusu ve G5x sıfırı işaretli
QImage millPicture(const Mesh &mesh, const Bounds &stock, const QVector3D &zero, bool top, int size);

// Önizleme, PDF kaydet / aç
class Dialog : public QDialog {
    Q_OBJECT
public:
    Dialog(Sheet s, const QString &suggestedPath, QWidget *parent = nullptr);

private:
    QString save();
    Sheet m_s;
    QString m_path;
};

}  // namespace sheet

#pragma once
// Soldaki işlem listesi: takım başlığı (resim, T no, ad) ve altında işlem satırları (resim, sıra, ad, süre).
// Freze ve Torna aynı görünümü kullanır; satır bilgisi aşağıdaki rollerle verilir.
#include <QStyledItemDelegate>

class QTreeWidget;

namespace oplist {
enum Role {
    RoleKind = Qt::UserRole + 40,  // Kind
    RoleTag,                       // takım: "T9", işlem: "2."
    RoleRight,                     // sağdaki yazı (süre)
    RoleState,                     // State
    RoleActive                     // takım seçili mi (yeni işlem altına gelir)
};
enum Kind { Plain = 0, Tool = 1, Op = 2, Hint = 3 };
enum State { Ready = 0, Dirty = 1, Warning = 2, Busy = 3, Waiting = 4 };  // Busy: hesaplanıyor (RoleRight yüzde), Waiting: sırada

// Ağacı işlem listesi görünümüne getirir (başlık, girinti ve çerçeve kalkar)
void setup(QTreeWidget *tree);
// 2:10, 14:35, 1:04:20
QString shortTime(double seconds);
}  // namespace oplist

class OpListDelegate : public QStyledItemDelegate {
    Q_OBJECT
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    void paint(QPainter *p, const QStyleOptionViewItem &opt, const QModelIndex &ix) const override;
    QSize sizeHint(const QStyleOptionViewItem &opt, const QModelIndex &ix) const override;
};

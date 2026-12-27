#pragma once
// Açılan pencerelerde geri al / yinele (Ctrl+Z / Ctrl+Y, Ctrl+Shift+Z). Bütün programlar ortak kullanır.
// Pencere açılınca bütün alanlarının değeri alınır; her fare / klavye işinden sonra değişiklik varsa bir adım yazılır.
// Pencerelere tek tek kod yazmak gerekmez. Alanlarda görünmeyen bilgi (alt pencerede girilen ayar, liste) keep() ile eklenir.
// Parça özellikleri: "fcNoUndo" kapsam dışı (görünüm düğmesi, arama kutusu, NC düzenleyici: yazı kutusunun kendi geri alı çalışır),
// "fcKept" içeriği keep() ile izlenir. Pencerede "fcOnlyKept": yalnız keep() ile verilenler izlenir (depo, liste pencereleri).
#include <QByteArray>
#include <QStringList>

#include <functional>
#include <memory>

class QDialog;
class QKeyEvent;
class QWidget;

namespace dialogundo {

enum class Key { None, Undo, Redo };
Key keyOf(const QKeyEvent *e);

void install();              // program açılırken bir kez
bool undo(QDialog *d);       // geri alınacak adım yoksa false
bool redo(QDialog *d);
bool canUndo(QDialog *d);
void settle(QDialog *d);     // bekleyen değişikliği hemen adım olarak yazar

struct Extra {
    std::function<QByteArray()> key;                       // değişti mi
    std::function<std::shared_ptr<const void>()> get;      // kopyası
    std::function<void(const void *)> set;                 // geri koyar ve pencereyi yeniler
};
void addExtra(QDialog *d, Extra e);

// value pencerenin üyesi olmalı. before: alanlardaki yazıyı value'ya okur (isteğe bağlı), after: geri konunca pencereyi yeniler
template <class T>
void keep(QDialog *d, T *value, std::function<QByteArray()> key, std::function<void()> after = {}, std::function<void()> before = {}) {
    addExtra(d, {[key, before] { if (before) before(); return key(); }, [value] { return std::make_shared<const T>(*value); },
                 [value, after](const void *p) {
                     *value = *static_cast<const T *>(p);
                     if (after) after();
                 }});
}

// Sınama: her alanı değiştirir, gerçek Ctrl+Z / Ctrl+Y tuşuyla dener. Dönen liste: geri alınamayanlar
QStringList check(QDialog *d);
// act pencerede bir şey değiştirir (düğme, liste); geri al ve yinele denenir
QStringList checkAction(QDialog *d, const QString &what, const std::function<void()> &act);

}  // namespace dialogundo

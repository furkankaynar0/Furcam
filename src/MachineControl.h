#pragma once
// Tezgah kumandası: ekranı ve tuşları çizer, basılan tuşu işler (resources/tezgah/kumanda.js, QJSEngine).
// Program simülasyonla yürür; elle hareket, referans ve MDI kumandanın içinde yürür.
#include <QImage>
#include <QObject>
#include <QStringList>
#include <QVariantMap>
#include <memory>
#include <vector>

class MachineControl : public QObject {
    Q_OBJECT
public:
    enum Kind { Mill, Lathe, Wire };
    struct Setup {
        Kind kind = Mill;
        QVariantMap home;    // eksen -> yer (program koordinatı); eksen sırası axes
        QStringList axes;
        QVariantMap limit;   // eksen -> [en az, en çok]
        double rapid = 24000, jog = 3000, smax = 10000;
        QVariantMap machineZero;  // makina pozisyonu = eksen - bu
    };
    struct Seg {  // grafik ekranındaki yol (yatay, düşey eksen)
        bool rapid = false;
        double x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    };
    explicit MachineControl(const Setup &s, QObject *parent = nullptr);
    ~MachineControl() override;
    bool ok() const;
    void setLimits(const Setup &s);
    void setProgram(const QString &text, const QString &name, const std::vector<Seg> &path);
    void setTools(const QStringList &rows, const QList<int> &numbers);  // ofset sayfası
    // Simülasyonun durumu: ax (eksen -> değer), cur (satır), at (yolda sıra), part (0-1), F S T spin cool wire cutting rapid cyc
    void sync(const QVariantMap &state);
    void setRunning(bool on);
    bool tick(double seconds);          // elle hareket; bir şey yürüdüyse true
    void press(const QString &command);
    void release();                     // elle hareket tuşu bırakıldı
    QVariant value(const QString &name) const;
    double axis(const QString &name) const;
    bool manual() const;                // eksenler programın yerinde değil
    int version() const;                // değişince ekran yeniden çizilir
    QString signature() const;          // değişince tuşlar da yeniden çizilir
    // Yüzü çizer; basılabilen yerler regions'a yazılır
    struct Region {
        QRectF r;
        QString command;
    };
    QImage draw(const QString &face, QSizeF mm, double scale, std::vector<Region> &regions);

signals:
    void command(const QString &c);     // start, hold, reset, door

private:
    struct Impl;
    std::unique_ptr<Impl> d;
};

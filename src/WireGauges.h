#pragma once
// Tel simülasyonunun göstergeleri: tel kadranı (U V yönü), duvar kesiti, konum ve açı; renk açıklaması.
#include <QWidget>

class WireGauges : public QWidget {
public:
    struct State {
        double x = 0, y = 0, u = 0, v = 0;
        double angle = 0, most = 0;     // derece: şimdi ve bu pasoda en çok
        double full = 5;                // kadranın kenarı (derece)
        double lean = 0;                // üst uç parçaya doğru +, atığa doğru −
        double plane = 0, height = 1;   // ölçü düzlemi ve parça kalınlığı
        QString planeName;              // Sodick'te TP
    };
    explicit WireGauges(QWidget *parent = nullptr);
    void set(const State &s);
    const State &state() const { return m_s; }
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent *e) override;

private:
    State m_s;
};

class WireLegend : public QWidget {
public:
    explicit WireLegend(QWidget *parent = nullptr);
    void set(bool angle, double most, bool skims);
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent *e) override;

private:
    bool m_angle = false, m_skims = true;
    double m_most = 0;
};

namespace wiresim {
QColor roughColor();
QColor fineColor();
QColor angleColor(double part);  // 0 dik, 1 en yatık
}  // namespace wiresim

#pragma once
// Simülasyon ekranı öğeleri (Freze ve Torna): işlemlere bölünmüş zaman çubuğu, bilgi kartı, görünüm seçimi.
#include <QColor>
#include <QFrame>
#include <QList>
#include <QPair>
#include <QSlider>
#include <QString>
#include <vector>

class QHBoxLayout;
class QLabel;
class QToolButton;

// Zaman çubuğu: her işlem bir parça; biten yeşil, süren vurgu renginde. Tıklayınca / sürükleyince oraya gider.
class TimeBar : public QSlider {
    Q_OBJECT
public:
    struct Part {
        int from = 0, to = 0;  // çubuğun değer aralığında
        QString number, name;
        double seconds = 0;
    };
    explicit TimeBar(QWidget *parent = nullptr);
    void setParts(std::vector<Part> parts);
    // Parçaların altındaki renkli şerit (paso rengi) ve köşesindeki duruş işareti (M00)
    struct Band {
        int from = 0, to = 0;
        QColor color;
    };
    void setBands(std::vector<Band> bands, std::vector<int> stops);
    double totalSeconds() const;
    double secondsAt(double value) const;  // o konuma kadar geçen işleme süresi
    QSize sizeHint() const override { return {400, 40}; }
    QSize minimumSizeHint() const override { return {160, 40}; }

protected:
    void paintEvent(QPaintEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    bool event(QEvent *e) override;

private:
    double xOf(double value) const;
    int valueAt(double x) const;
    std::vector<Part> m_parts;
    std::vector<Band> m_bands;
    std::vector<int> m_stops;
};

// Görünümün köşesinde duran kart; görünüm boyutlanınca yerini korur
class CornerFrame : public QFrame {
    Q_OBJECT
public:
    CornerFrame(QWidget *view, Qt::Corner corner, int margin = 14);
    virtual void place();
    void setDrop(int px) { m_drop = px; }  // köşedeki başka bir kartın altında / üstünde durmak için

protected:
    bool eventFilter(QObject *o, QEvent *e) override;
    void showEvent(QShowEvent *e) override;

private:
    Qt::Corner m_corner;
    int m_margin, m_drop = 0;
};

class SimCard : public CornerFrame {
    Q_OBJECT
public:
    enum State { Plain, Good, Bad };
    SimCard(QWidget *view, Qt::Corner corner);
    void setInfo(State state, const QString &title, const QList<QPair<QString, QString>> &rows);

private:
    QLabel *m_icon, *m_title, *m_rows;
    int m_state = -1;
    int m_width = 0;
};

// Yan yana seçenekler (Tezgah / Takım / Kesit / Kalan talaş)
class ModeBar : public CornerFrame {
    Q_OBJECT
public:
    explicit ModeBar(QWidget *view);
    QToolButton *add(const QString &text, const QString &tip, bool checkable = true);
    void addPanel(QWidget *w);  // seçeneğin yanında açılan ayarlar
    void place() override;      // dar ekranda anahtarlar ikinci satıra iner

private:
    QHBoxLayout *m_row, *m_row2;
    QList<QWidget *> m_panels;
    bool m_split = false;
};

QToolButton *simButton(const QString &icon, const QString &tip);  // oynatma çubuğu düğmesi
QToolButton *simPlayButton();                                    // büyük, vurgu renginde
void setPlayIcon(QToolButton *b, bool playing);
QString simClock(double seconds);  // 4:05, 1:02:10

#pragma once
// 3B simülasyonda tezgahın tamamı: ayrıntılı gövde, kapılar, ışık, canlı kumanda. Freze, Torna ve Tel aynı sınıfı kullanır.
#include "MachineControl.h"
#include "Viewer.h"

#include <QElapsedTimer>
#include <QHash>
#include <QTimer>
#include <functional>

namespace machine { struct Body; struct BodyBase; }

class MachineStage : public QObject {
    Q_OBJECT
public:
    enum View { Inside, Whole, Panel };  // çalışma alanı, tüm tezgah, kumanda
    MachineStage(Viewer *view, const QString &body, const MachineControl::Setup &setup, QObject *parent);
    MachineControl &control() { return m_control; }
    bool ok() const;                         // gövde dosyası var
    // Görünüme eklenir: own programın kendi parçalarıdır (numaraları değişmez), gövde arkalarına gelir
    void attach(std::vector<Mesh> own);
    void detach();
    bool attached() const { return m_first >= 0; }
    // Birlikte yürüyen parçaların yeri (tezgah koordinatından görünüme)
    void move(const QString &group, const QMatrix4x4 &m);
    QVector3D groupOrigin(const QString &group) const { return m_groups.value(group).map(QVector3D()); }
    void hide(const QString &group, bool fromBack, bool fromBelow, bool fromLeft = false);  // yalnız çalışma alanı görünümünde
    void setShown(const QString &group, bool on);  // tezgahtan sökülebilen parça
    bool isShown(const QString &group) const { return !m_off.contains(group); }
    void setView(View v, bool fly = true);
    View view() const { return m_mode; }
    void setDoor(bool open);
    bool doorOpen() const { return m_doorTo > 0; }
    void setRunning(bool on);                // simülasyon oynuyor
    void sync(const QVariantMap &state);     // kumandanın durumu; elle hareket biter
    void refresh(bool now = false);          // değişen ekranları çizer
    double feedFactor() const;               // ilerleme düğmesi, 1 = %100
    bool single() const;
    // Sınama: kumandanın tuşuna ekranda fareyle basar (hold ms basılı tutar); tuş görünmüyorsa false
    bool click(const QString &command, int hold = 0);
    QStringList selfTest(const std::function<bool()> &playing, const std::function<double()> &position);
    std::function<void()> onManual;          // elle hareket: eksenler control().axis() ile okunur
    std::function<void()> onInside;          // çalışma alanına dönülünce kamera

signals:
    void command(const QString &c);          // start, hold, reset
    void doorChanged(bool open);
    void viewChanged(int v);

private:
    void place();
    void lamps();
    void step();
    bool press(Viewer::Press what, const QVector3D &o, const QVector3D &d);
    QString commandAt(const QVector3D &o, const QVector3D &d, bool solid) const;
    bool shown(const machine::BodyBase &b) const;
    QMatrix4x4 placeOf(const machine::BodyBase &b) const;
    Viewer *m_view;
    std::shared_ptr<const machine::Body> m_body;
    MachineControl m_control;
    int m_first = -1;
    View m_mode = Inside;
    float m_door = 1, m_doorTo = 1;
    QHash<QString, QMatrix4x4> m_groups;
    struct Hide { bool back = false, below = false, left = false; };
    QHash<QString, Hide> m_hide;
    QStringList m_off;
    std::vector<std::vector<MachineControl::Region>> m_regions;  // yüz sırası
    QString m_id, m_sig, m_lampKey, m_pressed;
    int m_seen = -1, m_flash = 0;
    QElapsedTimer m_clock, m_drawn;
    QTimer m_timer;
};

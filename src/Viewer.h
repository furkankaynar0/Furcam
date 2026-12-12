#pragma once
#include "Mesh.h"

#include <QMatrix4x4>
#include <QOpenGLBuffer>
#include <QOpenGLFunctions>
#include <QOpenGLShaderProgram>
#include <QOpenGLVertexArrayObject>
#include <QOpenGLWidget>
#include <QPoint>
#include <memory>
#include <vector>

// 3D görüntüleyici: model (gölgeli), ham parça (tel kafes), G54 eksenleri ve zemin ızgarası.
// Fare: sol tuş döndür, orta/sağ tuş kaydır, tekerlek yakınlaştır.
class Viewer : public QOpenGLWidget, protected QOpenGLFunctions {
    Q_OBJECT
public:
    enum class View { Iso, Top, Front, Right };

    // Takım yolu ve 2D çizim gibi ek çizgiler (renkli doğru parçaları)
    struct Segment {
        QVector3D a, b, color;
    };

    explicit Viewer(QWidget *parent = nullptr);
    ~Viewer() override;

    void setMesh(const Mesh &mesh);
    void setStock(const Bounds &stock);
    void setOrigin(const QVector3D &origin);
    void setStockVisible(bool v);
    void setOverlay(std::vector<Segment> segs);
    // Simülasyon için hareketli takım + tutucu modeli (uç noktası orijinde). Boş ağ = gizle.
    void setToolMesh(const Mesh &mesh);
    void setToolPosition(const QVector3D &tip);
    // Ağı değiştirir ama kamera / ızgara sınırlarını korur (oynatma sırasında)
    void replaceMesh(const Mesh &mesh);

signals:
    // Sol tuşla tıklama (sürüklemeden): modelin tıklanan noktası. additive: Ctrl basılı (seçime ekle)
    void pointPicked(QVector3D point, bool additive);
    // Boş alana tıklandı
    void emptyPicked(bool additive);

public slots:
    void setView(Viewer::View v);
    void fitAll();

protected:
    void initializeGL() override;
    void resizeGL(int w, int h) override;
    void paintGL() override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void wheelEvent(QWheelEvent *e) override;

private:
    struct LineVertex {
        QVector3D pos;
        QVector3D color;
    };

    void uploadMesh();
    int uploadTo(const Mesh &mesh, QOpenGLVertexArrayObject &vao, QOpenGLBuffer &vbo);
    void rebuildLines();
    QMatrix4x4 viewMatrix() const;
    QMatrix4x4 projMatrix() const;
    Bounds sceneBounds() const;
    bool pick(const QPoint &screen, QVector3D &hit) const;

    Mesh m_mesh;
    Mesh m_toolMesh;
    QVector3D m_toolPos;
    bool m_toolDirty = false;
    int m_toolVertexCount = 0;
    QOpenGLVertexArrayObject m_toolVao;
    QOpenGLBuffer m_toolVbo{QOpenGLBuffer::VertexBuffer};
    std::vector<Segment> m_overlay;
    Bounds m_stock;
    QVector3D m_origin;
    bool m_stockVisible = true;
    bool m_meshDirty = false;
    bool m_linesDirty = true;

    // Kamera (ortografik)
    float m_yaw = -45.0f;    // Z ekseni etrafında
    float m_pitch = 35.0f;   // Yatay düzlemden yukarı
    float m_scale = 150.0f;  // Görünen yarı yükseklik (mm)
    QVector3D m_target{0, 0, 0};
    QPoint m_lastPos;
    QPoint m_pressPos;
    bool m_dragged = false;

    std::unique_ptr<QOpenGLShaderProgram> m_meshProg;
    std::unique_ptr<QOpenGLShaderProgram> m_lineProg;
    QOpenGLVertexArrayObject m_meshVao, m_lineVao;
    QOpenGLBuffer m_meshVbo{QOpenGLBuffer::VertexBuffer};
    QOpenGLBuffer m_lineVbo{QOpenGLBuffer::VertexBuffer};
    int m_meshVertexCount = 0;
    int m_lineVertexCount = 0;
};

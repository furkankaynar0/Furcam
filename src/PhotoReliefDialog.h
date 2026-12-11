#pragma once
#include "ImageRelief.h"
#include "Tool.h"

#include <QDialog>
#include <QIcon>
#include <QImage>

class QLabel;
class QDoubleSpinBox;
class QCheckBox;
class QComboBox;
class QLineEdit;
class QTimer;

// Fotoğraftan kabartma penceresinin sonucu: model ayarları + eklenecek işlemler
struct PhotoReliefSetup {
    enum Mode { Relief, VLines, ModelOnly };
    QString path;
    QImage image;
    ReliefParams rp;
    Mode mode = Relief;
    int finishTool = 0;       // Bitirme takımı (T no)
    double stepMm = 0.3;      // Bitirme yan pasosu / gravür çizgi aralığı (mm)
    int direction = 0;        // 0: X boyunca, 1: Y boyunca
    bool crossPass = false;   // Kabartmada ikinci yönde de bitirme
    bool addRough = false;    // Önce Z-seviye kaba
    int roughTool = 0;
    bool fitStock = true;     // Kütük = kabartma (üst ve yan pay 0)
};

// Varsayılan kurulum: kütüphaneden uygun takımlar seçilir
PhotoReliefSetup defaultPhotoReliefSetup(const ToolLibrary &lib, PhotoReliefSetup::Mode mode);

class PhotoReliefDialog : public QDialog {
    Q_OBJECT
public:
    PhotoReliefDialog(const ToolLibrary &lib, const QString &imagePath, QWidget *parent = nullptr);
    PhotoReliefSetup setup() const { return m_s; }

private:
    void browse();
    bool loadImage(const QString &path);
    void modeChanged();
    void fillTools();
    void sync();            // alanlar -> m_s, önizleme gecikmeli
    void updatePreview();
    void heightFromWidth();

    const ToolLibrary &m_lib;
    PhotoReliefSetup m_s;
    QLineEdit *m_path = nullptr;
    QLabel *m_preview = nullptr, *m_info = nullptr;
    QComboBox *m_mode = nullptr, *m_tool = nullptr, *m_roughTool = nullptr, *m_dir = nullptr;
    QDoubleSpinBox *m_w = nullptr, *m_h = nullptr, *m_depth = nullptr, *m_base = nullptr, *m_frame = nullptr;
    QDoubleSpinBox *m_res = nullptr, *m_smooth = nullptr, *m_gamma = nullptr, *m_step = nullptr;
    QCheckBox *m_keep = nullptr, *m_invert = nullptr, *m_contrast = nullptr, *m_cross = nullptr, *m_rough = nullptr, *m_fit = nullptr;
    QTimer *m_timer = nullptr;
    bool m_busy = false;
};

// Şerit düğmesi simgesi: çerçeveli resim üzerinde kabartma dalgası
QIcon photoReliefIcon(int size = 32);

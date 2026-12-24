#pragma once
// Hata bildirme: açıklama, ekran görüntüsü, proje ve program kaydı tek zip dosyasında toplanır. Program hiçbir yere bir şey
// göndermez; dosyayı kullanıcı iletir.
#include <QDialog>
#include <QPixmap>
#include <QString>
#include <functional>

class QCheckBox;
class QPlainTextEdit;
class QMainWindow;

namespace bugreport {

struct Source {
    QString program;                                  // "FurCam Freze"
    QString suffix;                                   // fcam
    std::function<bool(const QString &)> project;     // projeyi yazar (iş yoksa boş)
    QPixmap screen;
    QString crash;                                    // çökme kaydı (varsa)
};
// Paketin içeriği; ekran kartı ve sürüm bilgisi bilgi.txt'de
QByteArray build(const Source &s, const QString &text, bool withProject, bool withScreen);

class Dialog : public QDialog {
    Q_OBJECT
public:
    explicit Dialog(Source s, QWidget *parent = nullptr);
    QByteArray data() const;

private:
    void save();
    Source m_s;
    QPlainTextEdit *m_text;
    QCheckBox *m_project, *m_screen;
};

void open(QMainWindow *window, const QString &program, const QString &suffix, std::function<bool(const QString &)> project, const QString &crash = QString());
// Açılışta: önceki oturum çöktüyse sorar, istenirse bildirimi hazırlar
void offerCrash(QMainWindow *window, const QString &program, const QString &crash);

}  // namespace bugreport

#pragma once
// Program başı, takım değişimi ve son satırlarını düzenleme: solda bölümler, ortada satırlar, sağda gerçek programda görünüşü
#include "PostTemplate.h"

#include <QDialog>
#include <functional>

class QLabel;
class QListWidget;
class QPlainTextEdit;
class QPushButton;
class QWidget;

class PostTemplateDialog : public QDialog {
    Q_OBJECT
public:
    // preview: verilen satırlarla kısaltılmış program
    PostTemplateDialog(const PostTemplate &t, std::function<QString(const PostTemplate &)> preview, QWidget *parent = nullptr);
    const PostTemplate &value() const { return m_t; }
    void select(int block);
    void setText(const QString &text);  // sınama: açık bölümün satırları

private:
    void refresh();
    PostTemplate m_t;
    std::function<QString(const PostTemplate &)> m_preview;
    int m_block = -1;
    QListWidget *m_list;
    QLabel *m_hint, *m_state;
    QWidget *m_chips;
    QPlainTextEdit *m_edit, *m_view;
    QPushButton *m_ok, *m_reset;
};

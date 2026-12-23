#pragma once
// Eski ve yeni NC programı yan yana: değişen satır ve sözcükler renkli. Üç programın ortak penceresi.
#include "NcDiff.h"

#include <QAbstractScrollArea>
#include <QDialog>

class QCheckBox;
class QLabel;
class QPushButton;

// İki sütunlu görünüm: karşılıklı satırlar hep aynı hizada durur
class NcDiffView : public QAbstractScrollArea {
    Q_OBJECT
public:
    explicit NcDiffView(QWidget *parent = nullptr);
    void setTexts(const QStringList &a, const QStringList &b, const ncdiff::Options &o);
    void setOnlyChanges(bool on);
    const ncdiff::Result &result() const { return m_r; }
    int block() const { return m_block; }
    void gotoBlock(int i);

signals:
    void blockChanged();

protected:
    void paintEvent(QPaintEvent *e) override;
    void resizeEvent(QResizeEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void changeEvent(QEvent *e) override;

private:
    void layoutRows();
    void updateBars();
    int rowHeight() const;
    void jumpTo(double y);
    QStringList m_a, m_b;
    ncdiff::Result m_r;
    std::vector<int> m_shown;   // görünen satırlar (rows sırası), -1: atlanan bölüm
    bool m_only = false;
    int m_block = -1;
};

class NcCompareDialog : public QDialog {
    Q_OBJECT
public:
    // code: projenin şu anki kodu (boş olabilir)
    NcCompareDialog(const QString &code, const QString &name, QWidget *parent = nullptr);
    bool openFile(int side, const QString &path);          // 0 eski, 1 yeni
    void setText(int side, const QString &text, const QString &name);
    NcDiffView *view() const { return m_view; }

private:
    void pick(int side);
    void refresh();
    void updateState();
    QString m_code, m_codeName;
    QStringList m_text[2];
    bool m_set[2] = {false, false};
    QLabel *m_name[2], *m_state;
    NcDiffView *m_view;
    QCheckBox *m_only, *m_strict;
    QPushButton *m_prev, *m_next;
};

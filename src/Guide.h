#pragma once
// Program içi kılavuz (F1): resources/kilavuz/kilavuz.txt konuları, arama, örnek iş. Üç programda ortak.
#include <QDialog>
#include <QString>
#include <QStringList>
#include <functional>
#include <vector>

class QLineEdit;
class QTextBrowser;
class QTreeWidget;
class QTreeWidgetItem;

namespace guide {

struct Topic {
    QString id, programs, group, title, keywords;
    QStringList pages;  // "F3": Freze'de 3. adımda F1 bu konuyu açar
    QStringList lines;
};
std::vector<Topic> parse(const QString &text);
const std::vector<Topic> &topics();
// Bütün sözcükler geçiyorsa puan (başlık en değerli), yoksa 0
int score(const Topic &t, const QString &query);
QString html(const Topic &t);

class Dialog : public QDialog {
    Q_OBJECT
public:
    Dialog(QChar program, std::function<void()> sample, QWidget *parent = nullptr);
    void showPage(int page);  // adımın konusu; yoksa ilk konu
    bool showTopic(const QString &id);
    void search(const QString &text);
    int listed() const;
    QString current() const { return m_current; }

private:
    void fill(const QString &query);
    QChar m_program;
    QString m_current;
    QLineEdit *m_search;
    QTreeWidget *m_tree;
    QTextBrowser *m_text;
};

// Penceresi açıksa öne getirir
Dialog *open(QWidget *window, QChar program, int page, std::function<void()> sample);

}  // namespace guide

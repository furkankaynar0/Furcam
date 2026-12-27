#pragma once
// Saklanan kesme değerleri ve işlem şablonları pencereleri (Freze ve Torna ortak)
#include "OpMemory.h"

#include <QDialog>
#include <functional>
#include <map>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
class QTableWidget;

// Devir ve ilerleme kullanıcının sakladığı değerlerden geldiyse kutulara yıldız konur
void markOwnCut(QWidget *rpm, QWidget *feed, bool mine);

// Kullanıcının sakladığı kesme değerleri: listele, düzelt, sil
class CutListDialog : public QDialog {
    Q_OBJECT
public:
    // useName: işlem türünün adı, liveTool: tornada tahrikli takım işlemi mi (birim mm/dk)
    CutListDialog(const QString &program, const QStringList &materials, std::function<QString(int)> useName,
                  std::function<bool(int)> liveTool, QWidget *parent = nullptr);
    void accept() override;

private:
    void removeRow();
    std::function<void()> m_fill;            // m_rows -> tablo
    QString m_program;
    std::vector<opmem::CutRecord> m_rows;
    std::function<bool(int)> m_live;
    QTableWidget *m_table;
    QLabel *m_note;
};

// Şablona girecek işlemler ve ad
class TemplateSaveDialog : public QDialog {
    Q_OBJECT
public:
    struct Row {
        QString op, tool, detail;
    };
    TemplateSaveDialog(const std::vector<Row> &rows, const QStringList &existing, const QString &suggested, QWidget *parent = nullptr);
    QString name() const;
    std::vector<int> selected() const;
    void accept() override;

private:
    void refresh();
    QStringList m_existing;
    QLineEdit *m_name;
    QTableWidget *m_table;
    QLabel *m_note;
    QPushButton *m_ok = nullptr;
};

// Şablonu yeni parçaya uygulama: hangi işlem nereye, takımların T numaraları
class TemplateApplyDialog : public QDialog {
    Q_OBJECT
public:
    struct Row {
        QString op, target, note;
        int tool = 0;           // şablondaki T
        bool ok = true;
    };
    struct ToolRow {
        int number = 0;         // şablondaki T
        int given = 0;          // önerilen T
        QString name;
        bool inProgram = false; // aynı takım programda var: numarası sabit
    };
    struct Preview {
        std::vector<Row> rows;
        std::vector<ToolRow> tools;
        int material = -1;      // şablonun malzemesi
    };
    TemplateApplyDialog(const QString &program, const QStringList &materials, int material, const std::map<int, QString> &usedNumbers,
                        std::function<Preview(const QJsonObject &)> preview, const QString &select, QWidget *parent = nullptr);
    QJsonObject current() const;
    std::vector<int> selected() const;
    std::map<int, int> numbers() const;      // şablondaki T -> verilen T
    bool recalcCutting() const;
    void accept() override;

private:
    void load();
    QString problem() const;
    void refresh();
    QString m_program;
    QStringList m_materials;
    int m_material;
    std::map<int, QString> m_used;
    std::function<Preview(const QJsonObject &)> m_make;
    std::vector<QJsonObject> m_list;
    Preview m_preview;
    QComboBox *m_combo;
    QTableWidget *m_ops, *m_tools;
    QCheckBox *m_recalc;
    QLabel *m_info, *m_note;
    QPushButton *m_ok = nullptr;
    std::vector<QSpinBox *> m_spins;
};

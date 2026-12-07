#pragma once
#include "Tool.h"

#include <QDialog>

class QTableWidget;

// Takım kütüphanesi düzenleyici: takım ekle, düzenle, sil, JSON dosyasına kaydet / dosyadan yükle.
class ToolLibraryDialog : public QDialog {
    Q_OBJECT
public:
    ToolLibraryDialog(const ToolLibrary &lib, QWidget *parent = nullptr);
    ToolLibrary library() const { return m_lib; }

private slots:
    void addTool();
    void editTool();
    void removeTool();
    void loadFile();
    void saveFile();

private:
    void refresh();
    bool editDialog(Tool &t, const QString &title);

    ToolLibrary m_lib;
    QTableWidget *m_table = nullptr;
};

#pragma once
#include "Material.h"
#include "Operations.h"

#include <QDialog>

// İşlem penceresi ortak arayüzü: genel işlem penceresi (OperationDialog) ve strateji başına EdgeCAM düzenindeki pencereler.
class OpDialogBase : public QDialog {
public:
    using QDialog::QDialog;
    virtual Operation result() const = 0;
    // "Kütüphane…" düğmesi için düzenlenebilir kütüphane (MainWindow'un m_tools'u). Verilmezse yalnız seçim yapılır.
    virtual void setToolLibrary(ToolLibrary *lib) = 0;
    virtual bool libraryChanged() const = 0;
    // Sınama için: sayfa / sekme sayısı
    virtual int pageCount() const = 0;
    virtual int tabCount() const = 0;
    virtual void showPage(int page, int tab = -1) = 0;
};

// Stratejiye uygun pencereyi oluşturur (EdgeCAM düzeninde özel penceresi olanlar için o, diğerlerine genel pencere).
OpDialogBase *createOpDialog(const Operation &op, const MachiningContext &ctx, MaterialGroup material, int maxRpm, QWidget *parent);

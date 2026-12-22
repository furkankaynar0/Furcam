#pragma once
#include "Material.h"
#include "Operations.h"

#include <QDialog>
#include <QIcon>

// İşlem penceresi ortak arayüzü: genel işlem penceresi (OperationDialog) ve stratejiye özel pencereler.
class OpDialogBase : public QDialog {
public:
    using QDialog::QDialog;
    virtual Operation result() const = 0;
    // Sınama için: sayfa / sekme sayısı
    virtual int pageCount() const = 0;
    virtual int tabCount() const = 0;
    virtual void showPage(int page, int tab = -1) = 0;
};

// Pencere başlığında bilgi olarak: "T9  Ø10 mm  D10 düz parmak". Takım burada seçilmez, soldaki işlem listesinden gelir
QIcon opTypePicture(int type);  // strateji kartındaki 3B resim (MainWindowRibbon.cpp)
QString opToolTitle(const MachiningContext &ctx, int number);

// Stratejiye uygun pencereyi oluşturur (özel penceresi olanlar için o, diğerlerine genel pencere).
OpDialogBase *createOpDialog(const Operation &op, const MachiningContext &ctx, MaterialGroup material, int maxRpm, QWidget *parent);

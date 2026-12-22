#pragma once
#include "Material.h"
#include "Operations.h"

#include <QDialog>
#include <functional>

// İşlem penceresi ortak arayüzü: genel işlem penceresi (OperationDialog) ve strateji başına EdgeCAM düzenindeki pencereler.
class OpDialogBase : public QDialog {
public:
    using QDialog::QDialog;
    virtual Operation result() const = 0;
    // "Takım Deposu…" düğmesi: depoyu açar, seçilen takımı kullanıcının verdiği T ile programa ekler.
    // Verilen T'yi döner, vazgeçilirse 0. Bağlam (ctx.tools) programdaki takımları gösterir.
    using ToolPicker = std::function<int(QWidget *, ToolCategory)>;
    void setToolPicker(ToolPicker p) { m_pickTool = std::move(p); }
    // Sınama için: sayfa / sekme sayısı
    virtual int pageCount() const = 0;
    virtual int tabCount() const = 0;
    virtual void showPage(int page, int tab = -1) = 0;

protected:
    ToolPicker m_pickTool;
};

// Stratejiye uygun pencereyi oluşturur (EdgeCAM düzeninde özel penceresi olanlar için o, diğerlerine genel pencere).
OpDialogBase *createOpDialog(const Operation &op, const MachiningContext &ctx, MaterialGroup material, int maxRpm, QWidget *parent);

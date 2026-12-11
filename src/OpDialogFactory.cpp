#include "OpDialogBase.h"

#include "FacingDialog.h"
#include "OperationDialog.h"

OpDialogBase *createOpDialog(const Operation &op, const MachiningContext &ctx, MaterialGroup material, int maxRpm, QWidget *parent) {
    switch (op.type) {
    case OpType::Facing: return new FacingDialog(op, ctx, material, maxRpm, parent);
    default: return new OperationDialog(op, ctx, material, maxRpm, parent);
    }
}

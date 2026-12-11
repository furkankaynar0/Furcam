#include "OpDialogBase.h"

#include "FacingDialog.h"
#include "OperationDialog.h"
#include "RoughDialog.h"
#include "ZLevelDialog.h"

OpDialogBase *createOpDialog(const Operation &op, const MachiningContext &ctx, MaterialGroup material, int maxRpm, QWidget *parent) {
    switch (op.type) {
    case OpType::Facing: return new FacingDialog(op, ctx, material, maxRpm, parent);
    case OpType::ZLevelRough:
    case OpType::RestRough:
    case OpType::AdaptiveRough: return new RoughDialog(op, ctx, material, maxRpm, parent);
    case OpType::ZConstFinish: return new ZLevelDialog(op, ctx, material, maxRpm, parent);
    default: return new OperationDialog(op, ctx, material, maxRpm, parent);
    }
}

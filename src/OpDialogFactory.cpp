#include "OpDialogBase.h"

#include "DrillDialog.h"
#include "FacingDialog.h"
#include "FloorDialog.h"
#include "SlotDialog.h"
#include "ChamferDialog.h"
#include "EngraveDialog.h"
#include "ParallelDialog.h"
#include "ScallopDialog.h"
#include "OperationDialog.h"
#include "RoughDialog.h"
#include "ZLevelDialog.h"
#include "RotaryDialog.h"

OpDialogBase *createOpDialog(const Operation &op, const MachiningContext &ctx, MaterialGroup material, int maxRpm, QWidget *parent) {
    switch (op.type) {
    case OpType::Facing: return new FacingDialog(op, ctx, material, maxRpm, parent);
    case OpType::Drilling:
    case OpType::GunDrill: return new DrillDialog(op, ctx, material, maxRpm, parent);
    case OpType::ZLevelRough:
    case OpType::RestRough:
    case OpType::AdaptiveRough: return new RoughDialog(op, ctx, material, maxRpm, parent);
    case OpType::ZConstFinish: return new ZLevelDialog(op, ctx, material, maxRpm, parent);
    case OpType::FloorFinish: return new FloorDialog(op, ctx, material, maxRpm, parent);
    case OpType::Slot: return new SlotDialog(op, ctx, material, maxRpm, parent);
    case OpType::Chamfer2D: return new ChamferDialog(op, ctx, material, maxRpm, parent);
    case OpType::Engrave:
    case OpType::TextEngrave: return new EngraveDialog(op, ctx, material, maxRpm, parent);
    case OpType::ParallelFinish: return new ParallelDialog(op, ctx, material, maxRpm, parent);
    case OpType::Scallop: return new ScallopDialog(op, ctx, material, maxRpm, parent);
    case OpType::RotaryRough:
    case OpType::RotaryFinish: return new RotaryDialog(op, ctx, material, maxRpm, parent);
    default: return new OperationDialog(op, ctx, material, maxRpm, parent);
    }
}

#pragma once
#include "Operations.h"

// Ek işleme stratejileri (EdgeCAM benzeri çevrim listesi). Her biri Operation::path alanını doldurur.
bool computeFloorFinish(Operation &op, const MachiningContext &ctx, const Tool &tool);   // Taban finiş
bool computeFloorFinishEc(Operation &op, const MachiningContext &ctx, const Tool &tool); // Taban finish (EdgeCAM penceresi)
bool computeSlotEc(Operation &op, const MachiningContext &ctx, const Tool &tool);        // Kanal işleme (EdgeCAM penceresi)
bool computeChamferEc(Operation &op, const MachiningContext &ctx, const Tool &tool);     // Pah (EdgeCAM penceresi)
bool computeEngraveEc(Operation &op, const MachiningContext &ctx, const Tool &tool);     // Gravür / yazı (EdgeCAM penceresi)
bool computeParallelEc(Operation &op, const MachiningContext &ctx, const Tool &tool);    // Paralel işleme (EdgeCAM penceresi)
bool computeScallopEc(Operation &op, const MachiningContext &ctx, const Tool &tool);     // Sabit aralıklı (EdgeCAM penceresi): 3D eş uzaklık halkaları
bool computeCornerClean(Operation &op, const MachiningContext &ctx, const Tool &tool);   // Köşe temizleme (kalem)
bool computeScallop(Operation &op, const MachiningContext &ctx, const Tool &tool);       // Sabit aralıklı (3D ofset)
bool computePlungeRough(Operation &op, const MachiningContext &ctx, const Tool &tool);   // Çürüterek (dalarak) kaba
bool computeThreadMill(Operation &op, const MachiningContext &ctx, const Tool &tool);    // Diş açma (helis)
bool computeProjected(Operation &op, const MachiningContext &ctx, const Tool &tool);     // Yansıtma stratejileri
bool computeUndercut(Operation &op, const MachiningContext &ctx);                        // Ters açı (T kanal, lolipop)
bool computeTextEngrave(Operation &op, const MachiningContext &ctx, const Tool &tool);   // Yazı (gravür)

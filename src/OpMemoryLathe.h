#pragma once
// Saklanan kesme değerleri ve şablonlar: Torna tarafı
#include "Lathe.h"
#include "LatheFeatures.h"
#include "OpMemory.h"

namespace opmem {

QString toolKey(const lathe::Tool &t);
CutRecord latheCut(const lathe::Operation &op, const lathe::Tool &t, const lathe::Job &job);
// Saklı değeri işleme yazar; yoksa false
bool applyCut(lathe::Operation &op, const lathe::Job &job);
bool usesLiveTool(lathe::OpKind k);

QJsonObject latheTemplate(const QString &name, const std::vector<const lathe::Operation *> &ops, const lathe::Job &job);
struct LatheRow {
    lathe::Operation op;
    QString target, note;
    bool ok = true;             // false: parçada karşılığı yok, kendiliğinden işaretlenmez
};
// job.tools içinde şablonun takımları bulunmalı (makeOperation takım arar)
std::vector<LatheRow> planLathe(const QJsonObject &tpl, const lathe::Job &job, const std::vector<lathe::LatheFeature> &features);
std::vector<lathe::Tool> latheTools(const QJsonObject &tpl);
bool sameTool(lathe::Tool a, const lathe::Tool &b);

}  // namespace opmem

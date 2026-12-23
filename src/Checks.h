#pragma once
#include "Mesh.h"
#include "Operations.h"
#include "Stock.h"

#include <QStringList>
#include <vector>

// İşlem süresi tahmini (saniye). İvme ve köşelerde yavaşlama hesaba katılır; takım değişimi dahil değil.
double estimateSeconds(const Toolpath &tp, const OpParams &p, const MachineLimits &m);

// Takımın kestiği süre (dakika): hızlı hareketler sayılmaz (takım ömrü için)
double cuttingMinutes(const Toolpath &tp, const OpParams &p);

// Programın toplam süresi: işlemler + takım değişimleri (ardışık aynı takımda değişim yok)
double estimateProgramSeconds(const std::vector<const Operation *> &ops, const MachineLimits &m);

// "1 sa 12 dk", "4 dk 30 sn" biçiminde süre
QString formatDuration(double seconds);

// Tutucu (ve sap) modele çarpar mı? Gerekirse en az kaç mm taşma boyu gerektiğini söyleyen uyarı döner.
// requiredStickout: gereken en az taşma boyu (çarpışma yoksa 0).
QStringList checkHolderClearance(const Toolpath &tp, const Mesh &mesh, const Tool &tool, double *requiredStickout = nullptr);

// Tüm takım yolları makine strokuna sığıyor mu (G54 sıfırına göre yayılım + takım boyu)
QStringList checkMachineTravel(const std::vector<const Operation *> &ops, const ToolLibrary &tools, const MachineLimits &m);

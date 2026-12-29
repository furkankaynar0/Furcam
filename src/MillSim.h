#pragma once
// Freze simülasyonundaki tezgahın durumu (MainWindowSim.cpp, MainWindowStage.cpp)
#include "MillMachine.h"
#include "NcTrack.h"

struct MillMachineHolder {
    machine::MillMachine m;
    NcTrack track;           // kumanda ekranındaki program
    bool tracked = false;    // program okundu
    double stopAt = -1;      // tek blok: bu konumda dur (mm)
    qint64 synced = -1000;   // ekranın son yenilendiği an
};

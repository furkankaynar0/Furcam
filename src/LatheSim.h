#pragma once
// Torna simülasyonundaki tezgahın durumu (LatheWorkspace.cpp, LatheStage.cpp)
#include "MachineModel.h"
#include "NcTrack.h"

struct LatheMachineHolder {
    machine::LatheMachine m;
    NcTrack track;         // kumanda ekranındaki program
    std::vector<int> ops;  // programdaki işlemler (iş listesindeki sıra)
    bool tracked = false;
};

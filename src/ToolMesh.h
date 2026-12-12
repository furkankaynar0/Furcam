#pragma once
#include "Mesh.h"
#include "Tool.h"

// Takım + tutucu 3D modeli (dönel profil). Uç noktası (0,0,0), eksen +Z.
// Kesici kısım altın, sap gümüş, tutucu gri renkte.
Mesh toolAssemblyMesh(const Tool &t, int segments = 32);

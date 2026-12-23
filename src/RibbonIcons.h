#pragma once
// Şerit menü ve panel düğmelerinin kendi çizdiğimiz simgeleri (dosya, kütük, tezgah, unsur, görünüm...).
#include <QIcon>

enum class Cmd {
    Open, ImportDxf, TestPart, SaveStl, SaveGcode, Exit, About,
    StockSetup, StockShow, StockDb, Fixture, PartCopies, Machine, Material, ToolLib, SetupPanel,
    Zero, PickPoint, RotCenter, Help,
    FindFeatures, FeatHole, FeatMill, FeatWire, FeatFlat, FeatOpen, FeatMixed, FeatSurface, FeatSpiral, FeatTurn, FeatGroupHoles,
    Refresh, SelectAll, ClearSel, ExpandAll, CollapseAll,
    Recompute, Simulate, SimUpTo, ShowModel, ProgramTime,
    ViewIso, ViewTop, ViewFront, ViewRight, Fit,
    Session, Setup, Part, Stock, Origin, Move, Rotate
};

QIcon cmdIcon(Cmd c);
// Sıfırlama ızgarası düğmesi: kapalı = boş daire, açık = sıfır noktası işareti
QIcon originRadioIcon();

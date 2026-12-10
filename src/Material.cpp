#include "Material.h"

#include <algorithm>
#include <cmath>

QStringList materialNames() {
    return {QStringLiteral("Kalıp çeliği, yumuşak (1.2738, 1.2311)"),
            QStringLiteral("Sertleştirilmiş çelik (1.2344, 1.2379, 45-55 HRC)"),
            QStringLiteral("Paslanmaz çelik (1.2083, 1.4301)"),
            QStringLiteral("Dökme demir (GG25, GGG40)"),
            QStringLiteral("Alüminyum (7075, 6061)"),
            QStringLiteral("Bakır (elektrot)"),
            QStringLiteral("Grafit (elektrot)"),
            QStringLiteral("Plastik (POM, PA, PE)")};
}

MaterialParams materialParams(MaterialGroup m) {
    switch (m) {
    case MaterialGroup::ToolSteelSoft: return {150, 0.005};
    case MaterialGroup::ToolSteelHard: return {90, 0.0035};
    case MaterialGroup::Stainless: return {100, 0.004};
    case MaterialGroup::CastIron: return {130, 0.005};
    case MaterialGroup::Aluminium: return {350, 0.008};
    case MaterialGroup::Copper: return {250, 0.006};
    case MaterialGroup::Graphite: return {300, 0.006};
    case MaterialGroup::Plastic: return {250, 0.01};
    }
    return {100, 0.004};
}

CuttingData suggestCutting(const Tool &t, MaterialGroup m, int maxRpm) {
    const MaterialParams p = materialParams(m);
    CuttingData c;
    const double d = std::max(t.diameter, 0.5);
    double vc = p.vc;
    const bool drillLike = t.type == ToolType::Drill || t.type == ToolType::CenterDrill || t.type == ToolType::Countersink;
    if (drillLike) vc *= 0.6;
    if (t.type == ToolType::Reamer) vc *= 0.35;
    if (t.type == ToolType::Boring) vc *= 0.8;
    if (t.type == ToolType::Tap) vc *= 0.15;
    c.rpm = static_cast<int>(std::lround(std::min<double>(maxRpm, vc * 1000.0 / (3.14159265358979 * d))));
    c.rpm = std::max(c.rpm, 100);
    if (t.type == ToolType::Tap) {
        c.feed = c.rpm * t.pitch;  // Kılavuzda ilerleme = devir × adım
        c.plungeFeed = c.feed;
    } else if (drillLike || t.type == ToolType::Reamer) {
        c.feed = c.rpm * std::min(0.02 * d, 0.3) * (p.fzPerD / 0.005);
        c.plungeFeed = c.feed;
    } else {
        const double fz = std::clamp(p.fzPerD * d, 0.01, 0.25);
        c.feed = c.rpm * std::max(1, t.flutes) * fz;
        c.plungeFeed = c.feed * 0.3;
    }
    c.feed = std::round(c.feed / 10.0) * 10.0;
    c.plungeFeed = std::max(10.0, std::round(c.plungeFeed / 10.0) * 10.0);
    // Takım kütüphanesinde (Spindle sekmesi) kendi kesme verisi girilmişse o kullanılır
    if (t.defaultRpm > 0) c.rpm = std::min(t.defaultRpm, maxRpm);
    if (t.defaultFeed > 0) c.feed = t.feedMode == FeedMode::PerRev ? std::round(t.defaultFeed * c.rpm) : t.defaultFeed;
    if (t.type == ToolType::Tap && t.defaultRpm > 0 && t.defaultFeed <= 0) c.feed = c.rpm * t.pitch;
    if (t.defaultPlunge > 0) c.plungeFeed = t.defaultPlunge;
    else if (t.type == ToolType::Tap || drillLike) c.plungeFeed = c.feed;
    return c;
}

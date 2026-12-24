#pragma once
#include "Operations.h"

// Tutma köprüsü: 2D konturda parça boşa çıkıp fırlamasın diye dipte birkaç yer kesilmeden bırakılır.
namespace tabs {
// Kontur yolu (takım merkezi) boyunca count köprü yeri: eşit aralıklı, mümkünse düz kenarda, giriş noktasından uzak.
// Sığmıyorsa daha az döner.
std::vector<Toolpath::Tab> place(const std::vector<QPointF> &ring, bool closed, int count, double width, double toolR, double reach, double top);
// Köprü üzerinden geçen kesme hareketlerini köprü üstüne kaldırır (path.tabs). Kaldırılan yer sayısını verir
int apply(Toolpath &path);
}  // namespace tabs

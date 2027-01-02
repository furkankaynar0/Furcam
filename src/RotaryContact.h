#pragma once
#include "Mesh.h"
#include "Tool.h"

#include <functional>
#include <memory>
#include <vector>

// Döner (4. eksen) işlemlerde takımın modele kesin değmesi. Takım A ekseninin üstünde dikey durur (Y = eksen), parça A
// kadar döner. Izgara yoktur: her (A, X) için üçgenlerin yüzü, kenarı ve köşesi, STEP modelde gerçek yüzey çözülür;
// böylece dik duvarda ızgara basamağı (tırtır) oluşmaz.
class RotaryContact {
public:
    // Küre uçlu, köşe radyuslu ve düz uçlu takımlar. Öbürleri için false.
    static bool supports(const Tool &tool, double allowance);
    RotaryContact(const Mesh &mesh, const Tool &tool, double allowance, double aY, double aZ, double x0, double x1);
    ~RotaryContact();
    // Takım ucunun eksenden uzaklığı; altında model yoksa o X'teki en yüksek değer. Aynı anda birçok iş parçacığından çağrılır.
    double at(double aDeg, double x) const;
    double rMax() const;  // X aralığında takım ucunun çıkabileceği en büyük uzaklık (üst sınır)

private:
    struct Impl;
    std::unique_ptr<Impl> d;
};

// Aynı kesin değme, dikey takım ve duran parça için (çok yüzlü 3+1): (x, y) noktasında takım ucunun inebileceği Z
class PlaneContact {
public:
    explicit PlaneContact(std::shared_ptr<const Mesh> mesh);
    ~PlaneContact();
    // low: daha kabaca bulunmuş alt sınır (bundan alçak üçgenlere bakılmaz). Takım RotaryContact::supports olmalı
    double at(const Tool &tool, double allowance, double x, double y, double low) const;

private:
    struct Impl;
    std::unique_ptr<Impl> d;
};

// Yolun köşeleri: (x, açı) düzleminde doğru parçaları
struct RotaryKnot {
    double x = 0, a = 0, r = 0;
};
// Köşeler arasını f(açı, x) yüzeyinde izler: doğru parçası ile yüzey arasındaki fark tol'ü geçmeyecek kadar bölünür.
// İptalde boş döner. progress 0..1
std::vector<RotaryKnot> followRotary(const std::vector<RotaryKnot> &corners, const std::function<double(double, double)> &f, double radius, double step, double tol,
                                     const std::function<bool(double)> &progress);

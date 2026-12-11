#pragma once
#include "Operations.h"

// Yüzey temizleme (EdgeCAM düzeni): dışarıdan içeriye halkalar veya açılı paralel pasolar;
// kütük tipi (profil / 3D model / mevcut kütük), son pasoyu düzenle, frezeleme tipi, bölgesel işle, kalkmadan kes,
// giriş / çıkış ve bağlantılar (LeadLink). Tüm ortak ayarları kendisi uygular (PathOptions'a girmez).
bool computeFacingEc(Operation &op, const MachiningContext &ctx, const Tool &tool);

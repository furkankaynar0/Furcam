#pragma once
// Arayüz temaları: renk paleti + şerit renkleri. Seçim QSettings'te saklanır ("ui/theme").
#include "Ribbon.h"

#include <QIcon>
#include <QPalette>
#include <QString>
#include <QStringList>

struct Theme {
    QString name;
    QString description;
    QPalette palette;
    RibbonColors ribbon;
    bool dark = false;
};

const std::vector<Theme> &themes();
QIcon themeSwatch(const Theme &t);  // Menüde gösterilen küçük renk örneği
// Temayı uygular (QApplication paleti + Fusion stili); şerit renklerini ayrıca Ribbon::setColors ile verin
void applyAppTheme(const Theme &t);

#pragma once
// Torna işlem penceresi (sekmeli), torna takım penceresi ve torna strateji simgeleri
#include "Lathe.h"

#include <QDialog>
#include <QIcon>

QIcon latheOpIcon(lathe::OpKind k, int size = 32);
QIcon latheToolIcon(const lathe::Tool &t, int size = 32);

class LatheOpDialog : public QDialog {
    Q_OBJECT
public:
    LatheOpDialog(lathe::Operation &op, const lathe::Job &job, QWidget *parent = nullptr);

private:
    lathe::Operation &m_op;
    lathe::Operation m_work;
};

class LatheToolDialog : public QDialog {
    Q_OBJECT
public:
    LatheToolDialog(lathe::Tool &tool, QWidget *parent = nullptr);

private:
    lathe::Tool &m_tool;
    lathe::Tool m_work;
};

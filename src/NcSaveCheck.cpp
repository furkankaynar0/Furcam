#include "NcSaveCheck.h"
#include "Art.h"
#include "DialogCheck.h"
#include "Theme.h"

#include <QApplication>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QEventLoop>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QProgressDialog>
#include <QPushButton>
#include <QSettings>
#include <QThread>
#include <QTimer>
#include <QVBoxLayout>
#include <atomic>
#include <cstdio>
#include <limits>

namespace ncsave {

bool enabled() { return QSettings().value(QStringLiteral("nc/checkOnSave"), true).toBool(); }
void setEnabled(bool on) { QSettings().setValue(QStringLiteral("nc/checkOnSave"), on); }

Report run(const std::vector<Part> &parts, const std::function<bool(double)> &progress) {
    Report r;
    for (size_t i = 0; i < parts.size(); ++i) {
        const Part &p = parts[i];
        const QString pre = p.label.isEmpty() ? QString() : p.label + QStringLiteral(": ");
        const nc::Program prog = nc::read(p.code, p.dialect, p.options);
        for (const nc::Issue &s : prog.issues) {
            if (!p.issues) break;
            const QString t = pre + (s.line >= 0 ? QStringLiteral("Satır %1: %2").arg(s.line + 1).arg(s.text) : s.text);
            if (s.level == nc::Issue::Error) r.errors << t;
            else if (s.level == nc::Issue::Warning) r.warnings << t;
        }
        if (p.path.valid && prog.cutBounds.valid) {
            // Kodun kesme hareketleri hesaplanan yolun dışına çıkmamalı, dibine de inmeli
            constexpr float tol = 0.1f;
            const Bounds &a = prog.cutBounds, &b = p.path;
            QStringList off;
            for (int k = 0; k < 3; ++k) {
                const float d = std::max(b.min[k] - a.min[k], a.max[k] - b.max[k]);
                if (d > tol) off << QStringLiteral("%1'te %2 mm").arg(QLatin1Char("XYZ"[k])).arg(double(d), 0, 'f', 2);
            }
            if (!off.isEmpty()) r.errors << pre + QStringLiteral("Kod, hesaplanan takım yolunun dışına çıkıyor: %1").arg(off.join(QStringLiteral(", ")));
            else if (a.min.z() - b.min.z() > tol) r.errors << pre + QStringLiteral("Kod, hesaplanan derinliğe inmiyor: %1 mm eksik").arg(double(a.min.z() - b.min.z()), 0, 'f', 2);
        }
        if (p.material && !prog.steps.empty()) {
            const NcMaterialResult m = p.material(prog, [&](double f) { return progress((double(i) + f) / double(parts.size())); });
            if (!m.ok && m.error.isEmpty()) {
                r.cancelled = true;
                return r;
            }
            if (!m.error.isEmpty()) r.notes << pre + m.error;
            for (const QString &t : m.messages) {
                if (t.startsWith(QStringLiteral("Bilgi: "))) r.notes << pre + t.mid(7);
                else r.errors << pre + t;
            }
        }
        if (!progress(double(i + 1) / double(parts.size()))) {
            r.cancelled = true;
            return r;
        }
    }
    return r;
}

Answer ask(QWidget *parent, const Report &r, bool canOpen) {
    QDialog d(parent);
    const bool bad = !r.errors.isEmpty();
    d.setWindowTitle(QStringLiteral("NC Kaydetme Kontrolü"));
    d.setWindowIcon(art::line(QStringLiteral("triangle-alert")));
    auto *v = new QVBoxLayout(&d);
    v->setSpacing(10);
    auto *head = new QLabel(bad ? QStringLiteral("<b style='font-size:13pt;color:#c8321e'>Kodda %1 ciddi sorun var</b><br>Dosya henüz kaydedilmedi. Düzeltmeden tezgahta çalıştırmayın.").arg(r.errors.size())
                                : QStringLiteral("<b style='font-size:13pt'>Çarpma ve dalma bulunmadı</b><br>Kaydetmeden önce bakılacak %1 uyarı var.").arg(r.warnings.size()));
    head->setTextFormat(Qt::RichText);
    head->setWordWrap(true);
    v->addWidget(head);
    auto *l = new QListWidget;
    l->setWordWrap(true);
    l->setSelectionMode(QAbstractItemView::NoSelection);
    l->setMinimumSize(560, 220);
    const auto fill = [l](const QStringList &t, const char *icon, const QColor &c) {
        for (const QString &x : t) l->addItem(new QListWidgetItem(art::line(QString::fromLatin1(icon), c), x));
    };
    fill(r.errors, "triangle-alert", QColor(0xC8321E));
    fill(r.warnings, "triangle-alert", QColor(0xB86E00));
    fill(r.notes, "info", currentTheme().ribbon.dim);
    v->addWidget(l, 1);
    auto *bb = new QDialogButtonBox;
    v->addWidget(bb);  // düğmelerden önce: varsayılan düğme ancak pencerenin içindeyken geçerli olur
    QPushButton *save = bb->addButton(bad ? QStringLiteral("Yine de kaydet") : QStringLiteral("Kaydet"), QDialogButtonBox::AcceptRole);
    QPushButton *no = bb->addButton(QStringLiteral("Vazgeç"), QDialogButtonBox::RejectRole);
    Answer a = Answer::Cancel;
    QObject::connect(save, &QPushButton::clicked, &d, [&] { a = Answer::Save; d.accept(); });
    QObject::connect(no, &QPushButton::clicked, &d, &QDialog::reject);
    QPushButton *open = nullptr;
    if (canOpen) {
        open = bb->addButton(QStringLiteral("NC Kontrol'de aç"), QDialogButtonBox::ActionRole);
        QObject::connect(open, &QPushButton::clicked, &d, [&] { a = Answer::Open; d.accept(); });
    }
    (!bad ? save : open ? open : no)->setDefault(true);
    if (QCoreApplication::arguments().contains(QStringLiteral("--selftest"))) {  // sınama: göster, denetle, kapat
        d.show();
        for (int i = 0; i < 5; ++i) QCoreApplication::processEvents();
        dialogcheck::shoot(&d, QStringLiteral("nc-kaydetme-kontrolu"));
        for (const QString &b : dialogcheck::clipped(&d)) fprintf(stderr, "SELFTEST kesik: %s\n", qPrintable(b));
        return bad ? Answer::Cancel : Answer::Save;
    }
    d.exec();
    return a;
}

Answer confirm(QWidget *parent, const std::vector<Part> &parts, const QStringList &extra, bool canOpen, QString *summary) {
    Report r;
    if (enabled()) {
        QProgressDialog dlg(QStringLiteral("NC kodu geri okunuyor, parçayla karşılaştırılıyor…"), QStringLiteral("İptal"), 0, 1000, parent);
        dlg.setWindowTitle(QStringLiteral("NC Kaydetme Kontrolü"));
        dlg.setWindowModality(Qt::WindowModal);
        dlg.setAutoReset(false);
        dlg.setAutoClose(false);
        dlg.setMinimumDuration(std::numeric_limits<int>::max());
        std::atomic<int> at{0};
        std::atomic<bool> stop{false};
        QString failure;
        QThread *w = QThread::create([&] {
            try {
                r = run(parts, [&](double f) {
                    at.store(int(f * 1000));
                    return !stop.load();
                });
            } catch (const std::exception &e) {
                failure = QString::fromLocal8Bit(e.what());
            }
        });
        w->setStackSize(64u * 1024u * 1024u);
        QObject::connect(&dlg, &QProgressDialog::canceled, &dlg, [&] { stop.store(true); });
        QTimer tick, show;
        show.setSingleShot(true);
        QObject::connect(&tick, &QTimer::timeout, &dlg, [&] { dlg.setValue(std::min(999, at.load())); });
        QObject::connect(&show, &QTimer::timeout, &dlg, [&] { dlg.show(); });
        QEventLoop loop;
        QObject::connect(w, &QThread::finished, &loop, &QEventLoop::quit);
        if (parent) parent->setEnabled(false);  // kod denetlenirken iş değişmesin
        dlg.setEnabled(true);
        w->start();
        tick.start(100);
        show.start(400);
        if (!w->isFinished()) loop.exec();
        w->wait();
        delete w;
        if (parent) parent->setEnabled(true);
        dlg.hide();
        if (r.cancelled) return Answer::Cancel;
        if (!failure.isEmpty()) r.notes << QStringLiteral("Kontrol tamamlanamadı: %1").arg(failure);
        if (summary) *summary = QStringLiteral("Kod geri okundu ve denetlendi.");
    } else if (summary) {
        *summary = QStringLiteral("Kaydetme kontrolü kapalı: kod denetlenmedi.");
    }
    r.warnings << extra;
    if (r.errors.isEmpty() && r.warnings.isEmpty()) {
        if (summary && !r.notes.isEmpty()) *summary += QStringLiteral("\n") + r.notes.join(QLatin1Char('\n'));
        return Answer::Save;
    }
    return ask(parent, r, canOpen);
}

}  // namespace ncsave

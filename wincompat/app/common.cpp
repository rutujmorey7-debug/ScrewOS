#include "common.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QStandardItemModel>
#include <QLabel>
#include <QLineEdit>
#include <QVBoxLayout>

namespace screw::wincompat::ui {

bool newPrefixDialog(QWidget* parent, const Runtime& rt, const PrefixStore& store, bool prefer32, QString* name, QString* arch, QString* version) {
  QDialog d(parent);
  d.setWindowTitle("New Wine prefix");
  auto* lay = new QVBoxLayout(&d);
  auto* intro = new QLabel("A prefix is a separate fake \"C:\" drive with its own Windows settings. Keep unrelated programs in separate prefixes.", &d);
  intro->setWordWrap(true);
  lay->addWidget(intro);
  auto* form = new QFormLayout;
  auto* n = new QLineEdit(&d);
  QString base = "default";
  for (int i = 2; store.names().contains(base); ++i) base = "prefix" + QString::number(i);
  n->setText(base);
  auto* a = new QComboBox(&d);
  a->addItem("64-bit (win64)", "win64");
  a->addItem(rt.wine32 ? "32-bit (win32)" : "32-bit (win32) — needs 32-bit Wine, not installed", "win32");
  if (!rt.wine32) {
    // Disable the unusable entry instead of letting the user pick it.
    auto* m = qobject_cast<QStandardItemModel*>(a->model());
    if (m != nullptr) m->item(1)->setEnabled(false);
  }
  if (prefer32 && rt.wine32) a->setCurrentIndex(1);
  auto* v = new QComboBox(&d);
  for (const char* x : {"win10", "win11", "win81", "win7", "winxp"}) v->addItem(x);
  form->addRow("Name:", n);
  form->addRow("Architecture:", a);
  form->addRow("Windows version:", v);
  lay->addLayout(form);
  auto* err = new QLabel(&d);
  err->setStyleSheet("color:#f85149;");
  lay->addWidget(err);
  auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &d);
  lay->addWidget(bb);
  QObject::connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
  QObject::connect(bb, &QDialogButtonBox::accepted, &d, [&] {
    if (!validPrefixName(n->text())) { err->setText("Use letters, digits, '.', '_' or '-' (max 40)."); return; }
    if (store.names().contains(n->text())) { err->setText("That name is already used."); return; }
    d.accept();
  });
  if (d.exec() != QDialog::Accepted) return false;
  *name = n->text();
  *arch = a->currentData().toString();
  *version = v->currentText();
  return true;
}

QString humanTail(const QString& s, int n) { return s.size() > n ? "…" + s.right(n) : s; }

}  // namespace screw::wincompat::ui

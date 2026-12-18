#pragma once
#include <QDialog>
#include <QMessageBox>
#include <functional>
#include "win_core.h"

namespace screw::wincompat::ui {

/// Modal confirmation with Cancel as the default button, so Enter never confirms by accident.
inline bool confirmDialog(QWidget* parent, const QString& title, const QString& text) {
  QMessageBox box(QMessageBox::Question, title, text, QMessageBox::Yes | QMessageBox::Cancel, parent);
  box.setDefaultButton(QMessageBox::Cancel);
  return box.exec() == QMessageBox::Yes;
}

/// Asks for a new prefix (name, architecture, Windows version). Returns false if cancelled.
bool newPrefixDialog(QWidget* parent, const Runtime& rt, const PrefixStore& store, bool prefer32, QString* name, QString* arch, QString* version);

QString humanTail(const QString& s, int n = 6000);

}  // namespace screw::wincompat::ui

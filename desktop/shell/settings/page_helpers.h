#pragma once

#include <QLabel>
#include <QVBoxLayout>

#include "settings_components.h"

namespace screw::settings {

/// A page whose content is rebuilt from fresh system state (device lists, networks, ...).
class RebuildPage : public SettingsPage {
 public:
  RebuildPage(const QString& title, const QString& description) : SettingsPage(title, description) {
    host_ = new QWidget(widget());
    host_->setObjectName("pageHost");
    layout_ = new QVBoxLayout(host_);
    layout_->setContentsMargins(0, 0, 0, 0);
    layout_->setSpacing(8);
    addCard(host_);
  }

 protected:
  void clearContent() {
    while (QLayoutItem* it = layout_->takeAt(0)) {
      if (QWidget* w = it->widget()) {
        w->setParent(nullptr);
        w->deleteLater();
      }
      delete it;
    }
  }
  SettingsCard* addNote(const QString& title, const QString& text) {
    auto* c = new SettingsCard(title, text, nullptr, host_);
    layout_->addWidget(c);
    return c;
  }
  QLabel* addLabel(const QString& text, const char* objectName = "sectionTitle") {
    auto* l = new QLabel(text, host_);
    l->setObjectName(objectName);
    l->setWordWrap(true);
    layout_->addWidget(l);
    return l;
  }
  SettingsCard* addRow(const QString& title, const QString& text, QWidget* control) {
    auto* c = new SettingsCard(title, text, control, host_);
    layout_->addWidget(c);
    return c;
  }
  QWidget* host_;
  QVBoxLayout* layout_;
};

}  // namespace screw::settings

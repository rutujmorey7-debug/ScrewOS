#include "main_window.h"
#include "motion_dialog.h"

#include <QPushButton>

#include <QFont>
#include <QFrame>
#include <QGridLayout>
#include <QLabel>
#include <QProgressBar>
#include <QString>
#include <QTimer>
#include <QVBoxLayout>

#include "screw/core/palette.h"
#include "screw/core/system_info.h"
#include "screw/core/version.h"

namespace screw::controlcenter {

namespace {

QString q(const std::string& s) { return QString::fromStdString(s); }

QString buildStyleSheet(const screw::core::Palette& p, int radius, const QString& fontFamily,
                        int fontSize) {
  return QString(
             "QWidget#root { background: %1; }"
             "QLabel { color: %2; background: transparent; font-family: '%3'; font-size: %4px; }"
             "QLabel#wordmark { color: %12; font-size: 34px; font-weight: 700; }"
             "QLabel#tagline { color: %5; }"
             "QLabel#version { color: %5; }"
             "QLabel#cardTitle { color: %5; font-size: %6px; }"
             "QLabel#cardValue { color: %2; font-size: %7px; }"
             "QLabel#footer { color: %5; font-size: %6px; }"
             "QFrame#card { background: %8; border-radius: %9px; border: 1px solid %10; }"
             "QProgressBar { background: %1; border: none; border-radius: 4px; max-height: 8px; }"
             "QProgressBar::chunk { background: %11; border-radius: 4px; }")
      .arg(q(p.background))              // 1
      .arg(q(p.text))                    // 2
      .arg(fontFamily)                   // 3
      .arg(fontSize)                     // 4
      .arg(q(p.mutedText))               // 5
      .arg(fontSize - 2)                 // 6
      .arg(fontSize + 2)                 // 7
      .arg(q(p.surface))                 // 8
      .arg(radius)                       // 9
      .arg(p.dark ? "#2A3136" : "#D6D3CA")  // 10 (hairline border)
      .arg(q(p.accent))                  // 11
      .arg(q(p.accent));                 // 12 (wordmark)
}

}  // namespace

MainWindow::MainWindow(const screw::core::Config& config, std::string configPath, QWidget* parent)
    : QWidget(parent), config_(config), configPath_(std::move(configPath)) {
  setObjectName("root");
  setWindowTitle(QString("SCREW Control Center %1").arg(screw::core::kVersionString));
  resize(780, 540);
  setMinimumSize(560, 460);

  const screw::core::Palette palette =
      screw::core::paletteForTheme(config.getString("appearance.theme", "dark"));
  const int radius = static_cast<int>(config.getInt("appearance.corner_radius", 14));
  const int fontSize = static_cast<int>(config.getInt("appearance.font_size", 13));
  setStyleSheet(buildStyleSheet(palette, radius, q(config.getString("appearance.font_family", "sans-serif")),
                                fontSize));

  auto* outer = new QVBoxLayout(this);
  outer->setContentsMargins(32, 28, 32, 24);
  outer->setSpacing(18);

  // Header: wordmark, tagline, version.
  auto* wordmark = new QLabel("SCREW OS", this);
  wordmark->setObjectName("wordmark");  // size/weight/color come from the stylesheet
  QFont wordmarkFont = wordmark->font();
  wordmarkFont.setLetterSpacing(QFont::AbsoluteSpacing, 6.0);
  wordmark->setFont(wordmarkFont);

  auto* tagline = new QLabel(screw::core::kTagline, this);
  tagline->setObjectName("tagline");
  QFont taglineFont = tagline->font();
  taglineFont.setLetterSpacing(QFont::AbsoluteSpacing, 2.0);
  tagline->setFont(taglineFont);

  auto* version = new QLabel(QString("Control Center · System · v%1").arg(screw::core::kVersionString), this);
  version->setObjectName("version");

  outer->addWidget(wordmark);
  outer->addWidget(tagline);
  outer->addWidget(version);

  auto* motionButton = new QPushButton("Animation settings…", this);
  motionButton->setObjectName("motionButton");
  motionButton->setCursor(Qt::PointingHandCursor);
  connect(motionButton, &QPushButton::clicked, this, [this] {
    MotionDialog dialog(config_, configPath_, this);
    dialog.exec();
  });
  outer->addWidget(motionButton, 0, Qt::AlignLeft);

  // Cards.
  auto* grid = new QGridLayout();
  grid->setHorizontalSpacing(14);
  grid->setVerticalSpacing(14);
  hostValue_ = addCard(grid, 0, 0, "HOST");
  osValue_ = addCard(grid, 0, 1, "OPERATING SYSTEM");
  kernelValue_ = addCard(grid, 1, 0, "KERNEL");
  cpuValue_ = addCard(grid, 1, 1, "PROCESSOR");
  memoryValue_ = addCard(grid, 2, 0, "MEMORY");
  uptimeValue_ = addCard(grid, 2, 1, "UPTIME");
  grid->setColumnStretch(0, 1);
  grid->setColumnStretch(1, 1);
  outer->addLayout(grid, 1);

  // Memory usage bar lives inside the memory card.
  memoryBar_ = new QProgressBar(this);
  memoryBar_->setRange(0, 1000);
  memoryBar_->setTextVisible(false);
  memoryBar_->setFixedHeight(8);
  memoryBar_->hide();  // shown only when the OS reports available memory
  if (auto* card = memoryValue_->parentWidget(); card != nullptr && card->layout() != nullptr) {
    card->layout()->addWidget(memoryBar_);
  }

  notesLabel_ = new QLabel(this);
  notesLabel_->setObjectName("footer");
  notesLabel_->setWordWrap(true);
  outer->addWidget(notesLabel_);

  auto* footer = new QLabel(
      "Live data from /proc, /etc/os-release and uname. Settings pages arrive in Phase 7.", this);
  footer->setObjectName("footer");
  outer->addWidget(footer);

  refresh();

  timer_ = new QTimer(this);
  connect(timer_, &QTimer::timeout, this, &MainWindow::refresh);
  timer_->start(2000);
}

QLabel* MainWindow::addCard(QGridLayout* grid, int row, int column, const QString& title) {
  auto* card = new QFrame(this);
  card->setObjectName("card");
  auto* layout = new QVBoxLayout(card);
  layout->setContentsMargins(18, 14, 18, 14);
  layout->setSpacing(6);

  auto* titleLabel = new QLabel(title, card);
  titleLabel->setObjectName("cardTitle");
  auto* valueLabel = new QLabel("…", card);
  valueLabel->setObjectName("cardValue");
  valueLabel->setWordWrap(true);
  valueLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);

  layout->addWidget(titleLabel);
  layout->addWidget(valueLabel);
  layout->addStretch(1);
  grid->addWidget(card, row, column);
  return valueLabel;
}

void MainWindow::refresh() {
  using namespace screw::core;
  const SystemSnapshot snap = collectSystemSnapshot();
  const QString unavailable = QStringLiteral("unavailable");

  hostValue_->setText(snap.hostname ? q(*snap.hostname) : unavailable);
  osValue_->setText(snap.os ? q(snap.os->prettyName) : unavailable);
  kernelValue_->setText(snap.kernel
                            ? q(snap.kernel->sysname + " " + snap.kernel->release + " · " + snap.kernel->machine)
                            : unavailable);

  if (snap.cpu) {
    QString text = snap.cpu->model.empty() ? QStringLiteral("model unknown") : q(snap.cpu->model);
    text += QString("\n%1 logical cores").arg(snap.cpu->logicalCores);
    cpuValue_->setText(text);
  } else {
    cpuValue_->setText(unavailable);
  }

  if (snap.memory) {
    QString text = q(formatKiB(snap.memory->totalKiB)) + " total";
    if (snap.memory->availableKiB) {
      const std::uint64_t total = snap.memory->totalKiB;
      const std::uint64_t avail = std::min(*snap.memory->availableKiB, total);
      const std::uint64_t used = total - avail;
      text += QString("\n%1 used · %2 available").arg(q(formatKiB(used)), q(formatKiB(avail)));
      memoryBar_->setValue(total > 0 ? static_cast<int>(used * 1000 / total) : 0);
      memoryBar_->show();
    } else {
      memoryBar_->hide();
    }
    memoryValue_->setText(text);
  } else {
    memoryValue_->setText(unavailable);
    memoryBar_->hide();
  }

  uptimeValue_->setText(snap.uptimeSeconds ? q(formatDuration(*snap.uptimeSeconds)) : unavailable);

  QStringList notes;
  for (const std::string& e : snap.errors) notes << q(e);
  notesLabel_->setText(notes.join("\n"));
  notesLabel_->setVisible(!notes.isEmpty());
}

}  // namespace screw::controlcenter

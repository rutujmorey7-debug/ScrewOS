#include <QGridLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

#include "classic_apps.h"
#include "screw/desktop/calculator.h"

namespace screw::shell {
namespace {

using desktop::CalculatorEngine;

/// Standard calculator. All arithmetic lives in desktop::CalculatorEngine (unit-tested); this widget
/// only forwards button clicks and keys to it and shows the result.
class Calculator : public QWidget {
 public:
  Calculator() {
    setWindowTitle("Calculator");
    setFocusPolicy(Qt::StrongFocus);
    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(6, 6, 6, 6);
    lay->setSpacing(4);
    expr_ = new QLabel(this);
    expr_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    lay->addWidget(expr_);
    display_ = new QLabel("0", this);
    display_->setObjectName("calcDisplay");
    display_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    display_->setFrameShape(QFrame::NoFrame);
    display_->setStyleSheet("#calcDisplay{background:transparent;padding:4px 8px;font-weight:600;}");  // colours come from the application style
    QFont f = display_->font();
    f.setPointSize(f.pointSize() + 12);
    display_->setFont(f);
    display_->setMinimumHeight(36);
    lay->addWidget(display_);
    auto* grid = new QGridLayout;
    grid->setSpacing(3);
    lay->addLayout(grid);

    struct B { const char* label; int row, col; std::function<void()> fn; };
    const std::vector<B> buttons = {
        {"CE", 0, 0, [this] { e_.clearEntry(); }},   {"C", 0, 1, [this] { e_.clear(); }},       {"⌫", 0, 2, [this] { e_.backspace(); }},   {"÷", 0, 3, [this] { e_.op(CalculatorEngine::Op::Div); }},
        {"7", 1, 0, [this] { e_.digit(7); }},        {"8", 1, 1, [this] { e_.digit(8); }},      {"9", 1, 2, [this] { e_.digit(9); }},      {"×", 1, 3, [this] { e_.op(CalculatorEngine::Op::Mul); }},
        {"4", 2, 0, [this] { e_.digit(4); }},        {"5", 2, 1, [this] { e_.digit(5); }},      {"6", 2, 2, [this] { e_.digit(6); }},      {"−", 2, 3, [this] { e_.op(CalculatorEngine::Op::Sub); }},
        {"1", 3, 0, [this] { e_.digit(1); }},        {"2", 3, 1, [this] { e_.digit(2); }},      {"3", 3, 2, [this] { e_.digit(3); }},      {"+", 3, 3, [this] { e_.op(CalculatorEngine::Op::Add); }},
        {"±", 4, 0, [this] { e_.negate(); }},        {"0", 4, 1, [this] { e_.digit(0); }},      {".", 4, 2, [this] { e_.decimalPoint(); }}, {"=", 4, 3, [this] { e_.equals(); }},
        {"√", 5, 0, [this] { e_.squareRoot(); }},    {"%", 5, 1, [this] { e_.percent(); }},     {"1/x", 5, 2, [this] { e_.reciprocal(); }},
    };
    for (const B& b : buttons) {
      auto* btn = new QPushButton(b.label, this);
      btn->setFocusPolicy(Qt::NoFocus);
      btn->setMinimumSize(44, 34);
      if (QString(b.label) == "=") btn->setObjectName("accent");  // primary action in the shared style
      btn->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
      connect(btn, &QPushButton::clicked, this, [this, fn = b.fn] {
        fn();
        refresh();
      });
      grid->addWidget(btn, b.row, b.col);
    }
    refresh();
  }

 protected:
  void keyPressEvent(QKeyEvent* ev) override {
    const int k = ev->key();
    if (k >= Qt::Key_0 && k <= Qt::Key_9 && !(ev->modifiers() & (Qt::ControlModifier | Qt::AltModifier))) e_.digit(k - Qt::Key_0);
    else if (k == Qt::Key_Period || k == Qt::Key_Comma) e_.decimalPoint();
    else if (k == Qt::Key_Plus) e_.op(CalculatorEngine::Op::Add);
    else if (k == Qt::Key_Minus) e_.op(CalculatorEngine::Op::Sub);
    else if (k == Qt::Key_Asterisk) e_.op(CalculatorEngine::Op::Mul);
    else if (k == Qt::Key_Slash) e_.op(CalculatorEngine::Op::Div);
    else if (k == Qt::Key_Return || k == Qt::Key_Enter || k == Qt::Key_Equal) e_.equals();
    else if (k == Qt::Key_Backspace) e_.backspace();
    else if (k == Qt::Key_Escape) e_.clear();
    else if (k == Qt::Key_Delete) e_.clearEntry();
    else if (k == Qt::Key_Percent) e_.percent();
    else return QWidget::keyPressEvent(ev);
    refresh();
  }

 private:
  void refresh() {
    display_->setText(QString::fromStdString(e_.display()));
    expr_->setText(QString::fromStdString(e_.expression()));
  }
  CalculatorEngine e_;
  QLabel* expr_;
  QLabel* display_;
};

}  // namespace

QWidget* createCalculator(ShellContext&) { return new Calculator; }

}  // namespace screw::shell

#include <QActionGroup>
#include <QColorDialog>
#include <QComboBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenuBar>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QSaveFile>
#include <QScrollArea>
#include <QToolButton>
#include <QVBoxLayout>
#include <vector>

#include "app_registry.h"
#include "classic_apps.h"

namespace screw::shell {
namespace {

enum class Tool { Pencil, Brush, Eraser, Line, Rectangle, Ellipse, Fill, Picker };
constexpr int kMaxUndo = 20;
constexpr int kMaxSide = 4096;

/// Scanline flood fill of the connected region of `target` colour starting at `seed`.
void floodFill(QImage& img, QPoint seed, QRgb fill) {
  if (!img.rect().contains(seed)) return;
  const QRgb target = img.pixel(seed);
  if (target == fill) return;
  std::vector<QPoint> stack{seed};
  while (!stack.empty()) {
    QPoint p = stack.back();
    stack.pop_back();
    if (img.pixel(p) != target) continue;
    int l = p.x(), r = p.x();
    while (l > 0 && img.pixel(l - 1, p.y()) == target) --l;
    while (r < img.width() - 1 && img.pixel(r + 1, p.y()) == target) ++r;
    for (int x = l; x <= r; ++x) img.setPixel(x, p.y(), fill);
    for (const int y : {p.y() - 1, p.y() + 1}) {
      if (y < 0 || y >= img.height()) continue;
      bool inRun = false;
      for (int x = l; x <= r; ++x) {
        const bool match = img.pixel(x, y) == target;
        if (match && !inRun) stack.push_back(QPoint(x, y));
        inRun = match;
      }
    }
  }
}

class Canvas : public QWidget {
 public:
  Canvas() {
    setMouseTracking(true);
    newImage(QSize(640, 480));
  }
  void newImage(QSize size) {
    image_ = QImage(size, QImage::Format_ARGB32);
    image_.fill(Qt::white);
    undo_.clear();
    modified_ = false;
    resize(size);
    update();
  }
  bool setImage(const QImage& img) {
    if (img.isNull() || img.width() > kMaxSide || img.height() > kMaxSide) return false;
    image_ = img.convertToFormat(QImage::Format_ARGB32);
    undo_.clear();
    modified_ = false;
    resize(image_.size());
    update();
    return true;
  }
  const QImage& image() const { return image_; }
  bool modified() const { return modified_; }
  void markSaved() { modified_ = false; }
  void setTool(Tool t) { tool_ = t; }
  void setFg(QColor c) { fg_ = c; emit_(); }
  void setBg(QColor c) { bg_ = c; emit_(); }
  QColor fg() const { return fg_; }
  QColor bg() const { return bg_; }
  void setSize(int s) { size_ = s; }
  void undo() {
    if (undo_.empty()) return;
    image_ = undo_.back();
    undo_.pop_back();
    modified_ = true;
    resize(image_.size());
    update();
  }
  void clearImage() {
    push();
    image_.fill(bg_);
    modified_ = true;
    update();
  }
  std::function<void(QColor, QColor)> onColors;
  std::function<void(QPoint)> onMove;
  // Test hook: perform a stroke without a mouse.
  void strokeForTest(Tool t, QPoint a, QPoint b) {
    tool_ = t;
    press(a, fg_);
    move(b);
    release(b);
  }

 protected:
  void paintEvent(QPaintEvent*) override {
    QPainter p(this);
    p.drawImage(0, 0, image_);
    if (drawing_ && isShape()) {
      p.setPen(pen(color_));
      drawShape(p, start_, last_);
    }
  }
  void mousePressEvent(QMouseEvent* e) override {
    if (e->button() != Qt::LeftButton && e->button() != Qt::RightButton) return;
    press(e->position().toPoint(), e->button() == Qt::LeftButton ? fg_ : bg_);
  }
  void mouseMoveEvent(QMouseEvent* e) override {
    if (onMove) onMove(e->position().toPoint());
    if (drawing_) move(e->position().toPoint());
  }
  void mouseReleaseEvent(QMouseEvent* e) override {
    if (drawing_) release(e->position().toPoint());
  }

 private:
  void emit_() { if (onColors) onColors(fg_, bg_); }
  bool isShape() const { return tool_ == Tool::Line || tool_ == Tool::Rectangle || tool_ == Tool::Ellipse; }
  QPen pen(QColor c) const {
    QPen p(c, tool_ == Tool::Eraser ? size_ * 3 : size_, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    return p;
  }
  void push() {
    undo_.push_back(image_);
    if (undo_.size() > kMaxUndo) undo_.erase(undo_.begin());
  }
  void drawShape(QPainter& p, QPoint a, QPoint b) {
    if (tool_ == Tool::Line) p.drawLine(a, b);
    else if (tool_ == Tool::Rectangle) p.drawRect(QRect(a, b).normalized());
    else p.drawEllipse(QRect(a, b).normalized());
  }
  void press(QPoint pos, QColor color) {
    if (!image_.rect().contains(pos)) return;
    color_ = tool_ == Tool::Eraser ? bg_ : color;
    if (tool_ == Tool::Picker) {
      const QColor c = image_.pixelColor(pos);
      if (color == fg_) setFg(c); else setBg(c);
      return;
    }
    push();
    modified_ = true;
    if (tool_ == Tool::Fill) {
      floodFill(image_, pos, color_.rgba());
      update();
      return;
    }
    drawing_ = true;
    start_ = last_ = pos;
    if (!isShape()) stroke(pos, pos);
  }
  void move(QPoint pos) {
    if (isShape()) {
      last_ = pos;
    } else {
      stroke(last_, pos);
      last_ = pos;
    }
    update();
  }
  void release(QPoint pos) {
    if (isShape()) {
      QPainter p(&image_);
      p.setPen(pen(color_));
      drawShape(p, start_, pos);
    }
    drawing_ = false;
    update();
  }
  void stroke(QPoint a, QPoint b) {
    QPainter p(&image_);
    p.setPen(pen(color_));
    if (tool_ == Tool::Brush) p.setRenderHint(QPainter::Antialiasing);
    if (a == b) p.drawPoint(a); else p.drawLine(a, b);
  }

  QImage image_;
  std::vector<QImage> undo_;
  Tool tool_ = Tool::Pencil;
  QColor fg_ = Qt::black, bg_ = Qt::white, color_ = Qt::black;
  int size_ = 2;
  bool drawing_ = false, modified_ = false;
  QPoint start_, last_;
};

class Paint : public QWidget, public ClosableApp {
 public:
  explicit Paint(const QString& openPath) {
    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(0);
    auto* bar = new QMenuBar(this);
    lay->setMenuBar(bar);
    auto* file = bar->addMenu("&File");
    file->addAction("&New", this, [this] { if (canClose()) { canvas_->newImage(QSize(640, 480)); path_.clear(); title(); } })->setShortcut(QKeySequence::New);
    file->addAction("&Open…", this, [this] {
      if (!canClose()) return;
      const QString f = QFileDialog::getOpenFileName(this, "Open image", QDir::homePath(), "Images (*.png *.jpg *.jpeg *.bmp)");
      if (!f.isEmpty()) load(f);
    })->setShortcut(QKeySequence::Open);
    file->addAction("&Save", this, [this] { save(); })->setShortcut(QKeySequence::Save);
    file->addAction("Save &As…", this, [this] { saveAs(); });
    auto* edit = bar->addMenu("&Edit");
    edit->addAction("&Undo", this, [this] { canvas_->undo(); })->setShortcut(QKeySequence::Undo);
    edit->addAction("Clear Image", this, [this] { canvas_->clearImage(); });

    auto* body = new QHBoxLayout;
    body->setContentsMargins(2, 2, 2, 2);
    lay->addLayout(body, 1);
    auto* tools = new QGridLayout;
    tools->setSpacing(1);
    auto* col = new QVBoxLayout;
    col->addLayout(tools);
    const struct { const char* name; const char* tip; Tool t; } defs[] = {
        {"Pen", "Pencil", Tool::Pencil}, {"Brush", "Brush", Tool::Brush}, {"Erase", "Eraser (paints the background colour)", Tool::Eraser}, {"Line", "Line", Tool::Line},
        {"Rect", "Rectangle", Tool::Rectangle}, {"Oval", "Ellipse", Tool::Ellipse}, {"Fill", "Flood fill", Tool::Fill}, {"Pick", "Pick a colour from the image", Tool::Picker}};
    auto* group = new QActionGroup(this);
    int i = 0;
    for (const auto& d : defs) {
      auto* b = new QToolButton(this);
      b->setText(d.name);
      b->setToolTip(d.tip);
      b->setCheckable(true);
      b->setAutoExclusive(true);
      b->setChecked(i == 0);
      b->setFixedSize(46, 28);
      b->setStyleSheet("QToolButton{padding:2px;}");
      connect(b, &QToolButton::clicked, this, [this, t = d.t] { canvas_->setTool(t); });
      tools->addWidget(b, i / 2, i % 2);
      ++i;
    }
    (void)group;
    sizeBox_ = new QComboBox(this);
    for (const int s : {1, 2, 3, 5, 8, 12, 20}) sizeBox_->addItem(QString("%1 px").arg(s), s);
    sizeBox_->setCurrentIndex(1);
    col->addWidget(sizeBox_);
    col->addStretch();
    body->addLayout(col);

    canvas_ = new Canvas;
    connect(sizeBox_, &QComboBox::currentIndexChanged, this, [this](int) { canvas_->setSize(sizeBox_->currentData().toInt()); });
    auto* scroll = new QScrollArea(this);
    scroll->setWidget(canvas_);
    scroll->setBackgroundRole(QPalette::Dark);
    body->addWidget(scroll, 1);

    // Colour palette.
    auto* pal = new QHBoxLayout;
    pal->setContentsMargins(4, 2, 4, 2);
    swatch_ = new QLabel(this);
    swatch_->setFixedSize(40, 28);
    pal->addWidget(swatch_);
    auto* colors = new QGridLayout;
    colors->setSpacing(1);
    const char* list[] = {"#000000", "#808080", "#800000", "#808000", "#008000", "#008080", "#000080", "#800080", "#FFFFFF", "#C0C0C0", "#FF0000", "#FFFF00", "#00FF00", "#00FFFF", "#0000FF", "#FF00FF"};
    for (int k = 0; k < 16; ++k) {
      auto* c = new QToolButton(this);
      c->setFixedSize(16, 16);
      c->setStyleSheet(QString("background:%1;border:1px solid #808080;border-radius:3px;").arg(list[k]));
      c->setToolTip("Left click: foreground. Right click: background.");
      c->setContextMenuPolicy(Qt::CustomContextMenu);
      connect(c, &QToolButton::clicked, this, [this, k, list] { canvas_->setFg(QColor(list[k])); });
      connect(c, &QToolButton::customContextMenuRequested, this, [this, k, list] { canvas_->setBg(QColor(list[k])); });
      colors->addWidget(c, k / 8, k % 8);
    }
    pal->addLayout(colors);
    auto* custom = new QToolButton(this);
    custom->setText("More…");
    connect(custom, &QToolButton::clicked, this, [this] {
      const QColor c = QColorDialog::getColor(canvas_->fg(), this, "Colour");
      if (c.isValid()) canvas_->setFg(c);
    });
    pal->addWidget(custom);
    pal->addStretch();
    coords_ = new QLabel(this);
    pal->addWidget(coords_);
    lay->addLayout(pal);

    canvas_->onColors = [this](QColor f, QColor b) { swatch_->setStyleSheet(QString("background:%1;border:3px double %2;").arg(f.name(), b.name())); };
    canvas_->onMove = [this](QPoint p) { coords_->setText(QString("%1, %2").arg(p.x()).arg(p.y())); };
    canvas_->setFg(Qt::black);
    if (!openPath.isEmpty()) load(openPath);
    title();
  }

  bool canClose() override {
    if (!canvas_->modified()) return true;
    const auto r = QMessageBox::question(this, "Paint", "Save changes to " + name() + "?", QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save);
    if (r == QMessageBox::Cancel) return false;
    return r == QMessageBox::Discard || save();
  }
  Canvas* canvas() const { return canvas_; }
  bool load(const QString& p) {
    QImage img(p);
    if (img.isNull() || !canvas_->setImage(img)) {
      QMessageBox::warning(this, "Paint", "Cannot open " + p + " as an image (unsupported format or larger than 4096 pixels).");
      return false;
    }
    path_ = QFileInfo(p).absoluteFilePath();
    title();
    return true;
  }
  bool saveTo(const QString& p) {
    const QString suffix = QFileInfo(p).suffix().toLower();
    const char* fmt = suffix == "jpg" || suffix == "jpeg" ? "JPG" : suffix == "bmp" ? "BMP" : "PNG";
    QSaveFile f(p);
    if (!f.open(QIODevice::WriteOnly) || !canvas_->image().save(&f, fmt) || !f.commit()) {
      QMessageBox::warning(this, "Paint", "Cannot save " + p + ": " + f.errorString());
      return false;
    }
    path_ = QFileInfo(p).absoluteFilePath();
    canvas_->markSaved();
    title();
    return true;
  }

 private:
  QString name() const { return path_.isEmpty() ? QString("Untitled") : QFileInfo(path_).fileName(); }
  void title() { setWindowTitle(name() + " - Paint"); }
  bool save() { return path_.isEmpty() ? saveAs() : saveTo(path_); }
  bool saveAs() {
    const QString f = QFileDialog::getSaveFileName(this, "Save image", QDir::homePath() + "/Untitled.png", "PNG (*.png);;JPEG (*.jpg);;Bitmap (*.bmp)");
    return !f.isEmpty() && saveTo(f);
  }
  Canvas* canvas_;
  QComboBox* sizeBox_;
  QLabel* swatch_;
  QLabel* coords_;
  QString path_;
};

}  // namespace

QWidget* createPaint(ShellContext&, const QString& openPath) { return new Paint(openPath); }

// Test access (used by the offscreen smoke test through the QObject property system is not needed:
// the functions below expose just what a test must drive without a mouse).
void paintStrokeForTest(QWidget* paint, int toolIndex, QPoint a, QPoint b) {
  static_cast<Paint*>(paint)->canvas()->strokeForTest(static_cast<Tool>(toolIndex), a, b);
}
QImage paintImageForTest(QWidget* paint) { return static_cast<Paint*>(paint)->canvas()->image(); }
bool paintSaveForTest(QWidget* paint, const QString& path) { return static_cast<Paint*>(paint)->saveTo(path); }

}  // namespace screw::shell

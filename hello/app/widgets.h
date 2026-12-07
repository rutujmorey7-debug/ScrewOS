#pragma once
// Visual building blocks of the SCREW OS HELLO setup assistant: animated backdrop, round pictograms, strength meter, style.
#include <QColor>
#include <QString>
#include <QTimer>
#include <QWidget>

namespace screw::hello {

struct Look {
  bool dark = false;
  QColor accent{0x00, 0x78, 0xd4};
  int basePt = 13;          ///< body text size
  bool animations = true;   ///< false = reduced motion: no transitions, static backdrop
  QString wallpaper = "gradient:aurora";
  QString styleSheet() const;
  QColor text() const { return dark ? QColor(0xf2, 0xf2, 0xf7) : QColor(0x1d, 0x1d, 0x1f); }
  QColor muted() const { return dark ? QColor(0xa1, 0xa1, 0xaa) : QColor(0x6e, 0x6e, 0x73); }
  QColor card() const { return dark ? QColor(0x2c, 0x2c, 0x2e) : QColor(0xff, 0xff, 0xff); }
};

/// Slowly drifting colour blobs behind the pages. Static when animations are off.
class Backdrop : public QWidget {
  Q_OBJECT
 public:
  explicit Backdrop(QWidget* parent = nullptr);
  void setLook(const Look& look);

 protected:
  void paintEvent(QPaintEvent*) override;

 private:
  Look look_;
  double phase_ = 0;
  QTimer timer_;
};

/// Large rounded pictogram (drawn, no icon theme needed).
class IconBadge : public QWidget {
  Q_OBJECT
 public:
  enum class Kind { Globe, Region, Wifi, Person, Shield, Hand, Access, Palette, Apps, Check, Logo };
  explicit IconBadge(Kind kind, QWidget* parent = nullptr);
  void setAccent(const QColor& c) { accent_ = c; update(); }

 protected:
  void paintEvent(QPaintEvent*) override;

 private:
  Kind kind_;
  QColor accent_{0x00, 0x78, 0xd4};
};

/// Four-segment password strength bar (0 = empty).
class StrengthMeter : public QWidget {
  Q_OBJECT
 public:
  explicit StrengthMeter(QWidget* parent = nullptr);
  void setLevel(int level);  ///< 0..4

 protected:
  void paintEvent(QPaintEvent*) override;

 private:
  int level_ = 0;
};

}  // namespace screw::hello

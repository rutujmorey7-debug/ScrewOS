#pragma once

#include <QImage>
#include <QPoint>
#include <QWidget>

namespace screw::shell {

class ShellContext;

// Factories for the classic built-in applications (each returns a new top-level content widget).
QWidget* createNotepad(ShellContext& ctx, const QString& openPath);
QWidget* createCalculator(ShellContext& ctx);
QWidget* createPaint(ShellContext& ctx, const QString& openPath);
QWidget* createTerminal(ShellContext& ctx);


// Test hooks: drive the apps without a mouse or keyboard (used by the offscreen smoke test).
void paintStrokeForTest(QWidget* paint, int toolIndex, QPoint from, QPoint to);
QImage paintImageForTest(QWidget* paint);
bool paintSaveForTest(QWidget* paint, const QString& path);
void terminalSubmitForTest(QWidget* terminal, const QString& line);
QString terminalTextForTest(QWidget* terminal);
QString notepadTextForTest(QWidget* notepad);
bool notepadOpenForTest(QWidget* notepad, const QString& path);
bool notepadSaveForTest(QWidget* notepad, const QString& path);

}  // namespace screw::shell

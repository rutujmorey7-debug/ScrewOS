#pragma once

#include <QString>

#include "screw/core/palette.h"

namespace screw::shell {

/// Converts chat text (a practical Markdown subset: fenced code blocks, `inline code`, **bold**,
/// # headings, "- " bullets, paragraphs) into HTML for a QTextBrowser. All text is HTML-escaped first,
/// so model output can never inject markup. An unterminated code fence (a reply that is still
/// streaming) is rendered as a code block too.
QString renderMarkdownHtml(const QString& text, const core::Palette& palette);

/// Syntax-highlights one code block (`language` may be empty or unknown: generic highlighting).
/// Supports comments, strings, numbers and keywords of the C family, Python, shell, CMake and JSON.
QString highlightCodeHtml(const QString& code, const QString& language, const core::Palette& palette);

/// Splits the text into fenced code blocks (for "copy code" actions): returns the code of each block.
QStringList extractCodeBlocks(const QString& text);

}  // namespace screw::shell

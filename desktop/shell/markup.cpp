#include "markup.h"

#include <QRegularExpression>
#include <QSet>
#include <QStringList>

namespace screw::shell {
namespace {

QString esc(const QString& s) { return s.toHtmlEscaped(); }

enum class Family { Generic, CLike, Python, Shell, CMake, Json };

Family familyOf(const QString& lang) {
  const QString l = lang.trimmed().toLower();
  if (l == "python" || l == "py") return Family::Python;
  if (l == "bash" || l == "sh" || l == "shell" || l == "zsh" || l == "console") return Family::Shell;
  if (l == "cmake") return Family::CMake;
  if (l == "json") return Family::Json;
  if (l == "c" || l == "cpp" || l == "c++" || l == "cc" || l == "h" || l == "hpp" || l == "js" || l == "javascript" || l == "ts" || l == "typescript" ||
      l == "java" || l == "rust" || l == "rs" || l == "go" || l == "cs" || l == "csharp" || l == "qml" || l == "kotlin")
    return Family::CLike;
  return Family::Generic;
}

const QSet<QString>& keywords(Family f) {
  static const QSet<QString> clike = {"if", "else", "for", "while", "do", "switch", "case", "break", "continue", "return", "class", "struct", "enum",
                                      "namespace", "using", "template", "typename", "const", "static", "void", "int", "long", "short", "char", "bool",
                                      "float", "double", "unsigned", "signed", "auto", "new", "delete", "public", "private", "protected", "virtual",
                                      "override", "nullptr", "true", "false", "this", "include", "define", "function", "let", "var", "fn", "mut",
                                      "impl", "pub", "use", "match", "import", "export", "from", "package", "func", "go", "defer", "try", "catch",
                                      "throw", "throws", "final", "extends", "implements", "interface", "async", "await", "null", "undefined", "typedef"};
  static const QSet<QString> py = {"def", "class", "if", "elif", "else", "for", "while", "return", "import", "from", "as", "with", "try", "except",
                                   "finally", "raise", "pass", "break", "continue", "lambda", "yield", "in", "is", "not", "and", "or", "None", "True",
                                   "False", "global", "nonlocal", "async", "await", "assert", "del"};
  static const QSet<QString> sh = {"if", "then", "else", "elif", "fi", "for", "while", "do", "done", "case", "esac", "function", "return", "in",
                                   "export", "local", "echo", "cd", "sudo", "exit", "set", "unset", "source"};
  static const QSet<QString> cm = {"if", "else", "elseif", "endif", "foreach", "endforeach", "function", "endfunction", "macro", "endmacro", "set",
                                   "add_executable", "add_library", "target_link_libraries", "project", "cmake_minimum_required", "find_package",
                                   "include", "option", "add_subdirectory", "target_include_directories", "install", "return"};
  static const QSet<QString> js = {"true", "false", "null"};
  static const QSet<QString> none;
  switch (f) {
    case Family::CLike: return clike;
    case Family::Python: return py;
    case Family::Shell: return sh;
    case Family::CMake: return cm;
    case Family::Json: return js;
    case Family::Generic: return clike;
  }
  return none;
}

QString span(const QString& color, const QString& text) { return QString("<span style=\"color:%1\">%2</span>").arg(color, esc(text)); }

}  // namespace

QString highlightCodeHtml(const QString& code, const QString& language, const core::Palette& pal) {
  const Family fam = familyOf(language);
  const auto& kw = keywords(fam);
  const QString cKw = QString::fromStdString(pal.accent);
  const QString cStr = QString::fromStdString(pal.secondary);
  const QString cCom = QString::fromStdString(pal.mutedText);
  const bool hashComment = fam == Family::Python || fam == Family::Shell || fam == Family::CMake;
  const bool slashComment = fam == Family::CLike || fam == Family::Generic;

  QString out;
  const int n = code.size();
  int i = 0;
  while (i < n) {
    const QChar c = code[i];
    if ((hashComment && c == '#') || (slashComment && c == '/' && i + 1 < n && code[i + 1] == '/')) {
      int e = code.indexOf('\n', i);
      if (e < 0) e = n;
      out += span(cCom, code.mid(i, e - i));
      i = e;
    } else if (slashComment && c == '/' && i + 1 < n && code[i + 1] == '*') {
      int e = code.indexOf("*/", i + 2);
      e = e < 0 ? n : e + 2;
      out += span(cCom, code.mid(i, e - i));
      i = e;
    } else if (c == '"' || c == '\'' || (c == '`' && slashComment)) {
      int e = i + 1;
      while (e < n && code[e] != c && code[e] != '\n') e += (code[e] == '\\' && e + 1 < n) ? 2 : 1;
      if (e < n && code[e] == c) ++e;
      out += span(cStr, code.mid(i, e - i));
      i = e;
    } else if (c.isDigit()) {
      int e = i;
      while (e < n && (code[e].isLetterOrNumber() || code[e] == '.')) ++e;
      out += span(cStr, code.mid(i, e - i));
      i = e;
    } else if (c.isLetter() || c == '_') {
      int e = i;
      while (e < n && (code[e].isLetterOrNumber() || code[e] == '_')) ++e;
      const QString word = code.mid(i, e - i);
      out += kw.contains(word) ? QString("<b style=\"color:%1\">%2</b>").arg(cKw, esc(word)) : esc(word);
      i = e;
    } else {
      out += esc(QString(c));
      ++i;
    }
  }
  return out;
}

namespace {
QString inlineHtml(const QString& raw, const core::Palette& pal) {
  QString s = esc(raw);
  static const QRegularExpression codeRe("`([^`\\n]+)`");
  static const QRegularExpression boldRe("\\*\\*([^*\\n]+)\\*\\*");
  s.replace(codeRe, QString("<code style=\"color:%1\">\\1</code>").arg(QString::fromStdString(pal.secondary)));
  s.replace(boldRe, "<b>\\1</b>");
  return s;
}
}  // namespace

QString renderMarkdownHtml(const QString& text, const core::Palette& pal) {
  const QString codeBg = QString::fromStdString(pal.background);
  const QString codeFg = QString::fromStdString(pal.text);
  QString html;
  bool inCode = false;
  QString lang, code;
  auto flushCode = [&] {
    if (code.endsWith('\n')) code.chop(1);
    html += QString("<table width=\"100%\" cellpadding=\"8\" cellspacing=\"0\" style=\"margin:6px 0\"><tr><td bgcolor=\"%1\" style=\"color:%2\">"
                    "<div style=\"color:%3;font-size:small\">%4</div><pre style=\"margin:2px 0 0 0\">%5</pre></td></tr></table>")
                .arg(codeBg, codeFg, QString::fromStdString(pal.mutedText), esc(lang.isEmpty() ? QString("code") : lang), highlightCodeHtml(code, lang, pal));
    code.clear();
    lang.clear();
  };
  const QStringList lines = text.split('\n');
  for (int k = 0; k < lines.size(); ++k) {
    const QString& line = lines[k];
    const QString t = line.trimmed();
    if (t.startsWith("```")) {
      if (inCode) {
        flushCode();
        inCode = false;
      } else {
        inCode = true;
        lang = t.mid(3).trimmed();
      }
      continue;
    }
    if (inCode) {
      code += line + '\n';
      continue;
    }
    if (t.isEmpty()) {
      html += "<div style=\"margin:3px\"></div>";
    } else if (t.startsWith("# ") || t.startsWith("## ") || t.startsWith("### ")) {
      html += "<p style=\"margin:4px 0\"><b>" + inlineHtml(t.mid(t.indexOf(' ') + 1), pal) + "</b></p>";
    } else if (t.startsWith("- ") || t.startsWith("* ")) {
      html += "<p style=\"margin:1px 0 1px 12px\">&bull; " + inlineHtml(t.mid(2), pal) + "</p>";
    } else {
      html += "<p style=\"margin:2px 0\">" + inlineHtml(line, pal) + "</p>";
    }
  }
  if (inCode) flushCode();  // unterminated (still streaming)
  return html;
}

QStringList extractCodeBlocks(const QString& text) {
  QStringList blocks;
  bool inCode = false;
  QString cur;
  for (const QString& line : text.split('\n')) {
    if (line.trimmed().startsWith("```")) {
      if (inCode) {
        if (cur.endsWith('\n')) cur.chop(1);
        blocks << cur;
        cur.clear();
      }
      inCode = !inCode;
      continue;
    }
    if (inCode) cur += line + '\n';
  }
  if (inCode) {
    if (cur.endsWith('\n')) cur.chop(1);
    blocks << cur;
  }
  return blocks;
}

}  // namespace screw::shell

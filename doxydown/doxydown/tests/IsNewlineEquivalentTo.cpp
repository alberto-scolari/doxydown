#include "IsNewlineEquivalentTo.hpp"

#include <algorithm>
#include <cstddef>
#include <vector>

/// Normalized text plus the positions of its '\n' characters.
struct NormalizedText {
  std::string text;
  std::vector<std::size_t> newlines;

  std::size_t line_count() const { return newlines.size() + 1; }

  /// Line @p i (0-based), without its trailing '\n'.
  std::string_view line(std::size_t i) const {
    const std::size_t begin = i == 0 ? 0 : newlines[i - 1] + 1;
    const std::size_t end = i < newlines.size() ? newlines[i] : text.size();
    return std::string_view(text).substr(begin, end - begin);
  }

  bool operator==(const NormalizedText& that) const noexcept {
    // cheaper check
    if (this->newlines.size() != that.newlines.size()) {
      return false;
    }
    return this->text == that.text;
  }
};

/// Canonical form for blank-line handling only (no code blocks assumed):
///  - "\r\n" and "\r" become "\n";
///  - a line holding only spaces/tabs counts as blank;
///  - any run of blank lines becomes exactly one;
///  - blank lines at the start and end are dropped.
/// Everything else is compared verbatim.
void normalize_newlines(std::string_view text, NormalizedText& out) {
  out.text.clear();  // keeps the capacity: no reallocation once warmed up
  out.newlines.clear();

  auto add_newline = [&out] {
    out.newlines.push_back(out.text.size());
    out.text += '\n';
  };

  constexpr std::size_t MD_INDENT_SPACES{4};

  std::size_t pos = 0;
  while(pos < MD_INDENT_SPACES and pos < text.size() and text[pos] == ' ') ++pos;
  if (pos == text.size() and pos < MD_INDENT_SPACES - 1) {
    // text contains only spaces and no indentation
    return;
  }
  if (pos == MD_INDENT_SPACES) {
    // keep indentation
    pos = 0;
  }
  bool pending_blank = false;
  while (pos < text.size()) {
    const std::size_t eol = text.find_first_of("\r\n", pos);
    const std::string_view line =
        text.substr(pos, eol == std::string_view::npos ? std::string_view::npos : eol - pos);
    if (line.find_first_not_of(" \t") == std::string_view::npos) {
      // all characters in the line are spaces: continue parsing
      // and add a newline if you encounter a new paragraph
      pending_blank = true;
    } else {
      // the line has some characters other than spaces
      if (not out.text.empty()) {
        // make a new line
        add_newline();
        // if there was previously a newline, add another one
        if (pending_blank) add_newline();
      }
      // record current text and reset paragraph identification
      out.text.append(line);
      pending_blank = false;
    }
    if (eol == std::string_view::npos) break;
    pos = eol + 1;
    if (text[eol] == '\r' && pos < text.size() && text[pos] == '\n') ++pos;
  }
}

/// Prints the differences between two normalized texts as conflict blocks,
/// like a merge tool during a rebase:
///
///     <<<<<<< actual
///     ...actual text...
///     =======
///     ...expected text...
///     >>>>>>> expected
///
///  - same number of lines: one block per run of consecutive differing lines,
///    labeled with the (1-based) line range;
///  - different number of lines: the last equal line before the first
///    difference, then one block holding all the following text of both sides.
void print_line_diff(const NormalizedText& actual,
                     const NormalizedText& expected, std::ostream& os) {
  auto print_block = [&os](const NormalizedText& a, const NormalizedText& e,
                           std::size_t from, std::size_t a_to, std::size_t e_to,
                           std::string_view label) {
    os << "\n<<<<<<< actual" << label;
    for (std::size_t i = from; i < a_to; ++i) os << '\n' << a.line(i);
    os << "\n=======";
    for (std::size_t i = from; i < e_to; ++i) os << '\n' << e.line(i);
    os << "\n>>>>>>> expected" << label;
  };

  if (actual.line_count() == expected.line_count()) {
    const std::size_t n = actual.line_count();
    for (std::size_t i = 0; i < n;) {
      if (actual.line(i) == expected.line(i)) { ++i; continue; }
      std::size_t end = i + 1;
      while (end < n && actual.line(end) != expected.line(end)) ++end;
      const std::string label =
          end == i + 1 ? " (line " + std::to_string(i + 1) + ")"
                       : " (lines " + std::to_string(i + 1) + "-" + std::to_string(end) + ")";
      print_block(actual, expected, i, end, end, label);
      i = end;
    }
    return;
  }

  const std::size_t common = std::min(actual.line_count(), expected.line_count());
  std::size_t first_diff = 0;
  while (first_diff < common && actual.line(first_diff) == expected.line(first_diff))
    ++first_diff;

  if (first_diff > 0) os << '\n' << actual.line(first_diff - 1);
  print_block(actual, expected, first_diff, actual.line_count(),
              expected.line_count(), "");
}

namespace test {

bool is_newline_equivalent(std::string_view actual, std::string_view expected,
                        std::ostream* os) {
  // one pair of buffers per thread, reused across calls
  static thread_local NormalizedText a;
  static thread_local NormalizedText e;
  normalize_newlines(actual, a);
  normalize_newlines(expected, e);
  if (a.text == e.text) return true;
  if (os != nullptr) print_line_diff(a, e, *os);
  return false;
}

}  // namespace test

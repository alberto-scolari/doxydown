#pragma once

#include <doxydown/Regex.hpp>
#include <doxydown/entities/Entities.hpp>
#include <doxydown/entities/FwdRef.hpp>

#include <algorithm>
#include <array>
#include <concepts>
#include <cstddef>
#include <format>
#include <regex>
#include <string>
#include <string_view>

class Documentable;
class Titled;

template<entity U> constexpr std::string_view get_title(const FwdRef<U>& e) {
  if constexpr (std::derived_from<U, Titled>) {
    return e->get_title();
  } else {
    return e->get_name();
  }
}

struct html_escaped {
  std::string_view text;
};

template <>
struct std::formatter<html_escaped, char>: std::formatter<std::string_view> {
  template<class FormatContext>
  FormatContext::iterator format(const html_escaped& h, FormatContext& ctx) const {
    static constexpr std::string_view operator_brackets = "operator[]";
    auto out = ctx.out();
    const std::string_view s = h.text;
    for (std::size_t i = 0; i < s.size(); ++i) {
      if (s.substr(i).starts_with(operator_brackets)) {
        out = std::ranges::copy(std::string_view{"operator&#91;&#93;"}, out).out;
        i += operator_brackets.size() - 1;
        continue;
      }
      std::string_view rep;
      switch (s[i]) {
        case '&':  rep = "&amp;";  break;
        case '<':  rep = "&lt;";   break;
        case '>':  rep = "&gt;";   break;
        case '"':  rep = "&quot;"; break;
        case '\'': rep = "&apos;"; break;
        case '*':  rep = "&#42;";  break;
        default:   *out++ = s[i];  continue;
      }
      out = std::ranges::copy(rep, out).out;
    }
    return out;
  }
};

/* Optional: keep the old API as a thin wrapper. */
inline std::string htmlize(std::string_view str) {
  return std::format("{}", html_escaped{str});
}

struct sanitized {
  std::string_view text;
};

template<> struct std::formatter<sanitized, char>: std::formatter<std::string_view> {
  static constexpr std::size_t MAX_SIZE = 250;

  enum class CHAR_TYPE {SPACE, ALNUM, OTHER};

  template <class FormatContext>
  FormatContext::iterator format(const sanitized& h, FormatContext& ctx) const {
    auto out = ctx.out();
    const std::string_view s = h.text;
    std::size_t out_size = 0;
    std::array<char, 6> buffer;
    // std::array<char, 8> buffer;

    for (const unsigned char c : s) {
      switch (lookup[c]) {
        case CHAR_TYPE::SPACE: break;
        case CHAR_TYPE::ALNUM: {
          *out++ = c;
          out_size++;
          break;
        }
        case CHAR_TYPE::OTHER: {
          // the original implementation uses signed int and pads to 8 bytes
          // std::format_to(buffer.begin(), "_u{:04x}", static_cast<signed int>(c));
          std::format_to(buffer.begin(), "_u{:04x}", c);
          std::size_t remaining = MAX_SIZE - out_size;
          std::size_t to_print = std::min(remaining, buffer.size());
          out = std::copy_n(buffer.begin(), to_print, out);
          out_size += to_print;
          break;
        }
      }
      if (out_size == MAX_SIZE) {
        return out;
      }
    }
    return out;
  }
private:
  // compile-time initialized and declared in .cpp to spare compilation time
  static std::array<CHAR_TYPE, 256> lookup;
};

inline std::string sanitize(const std::string_view& str) {
  return std::format("{}", sanitized(str));
}

struct liner {
  std::string_view text;
};

template<> struct std::formatter<liner, char>: std::formatter<std::string_view> {

  template <class FormatContext>
  FormatContext::iterator format(const liner& h, FormatContext& ctx) const {
    static const std::regex newline("\\s*\\n\\s*", REGEX_FLAGS);
    auto out = ctx.out();
    return std::regex_replace(out, h.text.cbegin(), h.text.cend(), newline, " ");
  }
};

inline std::string line(std::string_view str) {
  return std::format("{}", liner(str));
}

/**
 * The first sentence of the entity's docs, or the whole docs if none is found.
 *
 * A sentence ends at the first '.', '?' or '!' that is followed by whitespace
 * or by the end of the docs. Punctuation elsewhere (e.g. "1.2", "a: b") does
 * not end the sentence, nor does any punctuation inside `code` spans or
 * [text](link) Markdown links.
 */
template<std::derived_from<Documentable> T> std::string_view brief(const FwdRef<T>& entity) {
  static const std::regex reg(
    "^(?:"
      "`[^`]*`"                  // code span
      "|\\[[^\\]]*\\]\\([^)]*\\)" // Markdown link
      "|[^.?!]"                  // any non-terminator character
      "|[.?!](?!\\s|$)"          // terminator not ending a sentence
    ")*[.?!](?=\\s|$)",
    REGEX_FLAGS);
  std::string_view docs = entity->get_docs();
  std::match_results<std::string_view::const_iterator> match;
  std::string_view matched_substr =
    std::regex_search(docs.cbegin(), docs.cend(), match, reg) ?
    std::string_view{match[0].first, match[0].second} : docs;
  return matched_substr;
}

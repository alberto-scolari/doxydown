#pragma once

#include <doxydown/Doc.hpp>

#include <gmock/gmock.h>

#include <concepts>
#include <ostream>
#include <string>
#include <string_view>

namespace test {

/// Compares @p actual and @p expected after normalize_newlines(); on mismatch
/// prints print_line_diff() to @p os (if not null).
bool is_newline_equivalent(std::string_view actual, std::string_view expected,
                        std::ostream* os);

/// EXPECT_THAT(doc.docs, IsNewlineEquivalentTo("golden"));
MATCHER_P(IsNewlineEquivalentTo, expected,
          std::string(negation ? "is not" : "is") +
              " newline-equivalent to " +
              ::testing::PrintToString(std::string(expected))) {
  auto get_docs= []<typename T>
    requires (std::same_as<T, Doc> or std::same_as<T, std::string>
      or std::same_as<T, std::string_view>)
    (const T& d) -> std::string_view {
      if constexpr (std::same_as<T, Doc>) {
        return d.docs;
      } else {
        return d;
      }
    };
  return is_newline_equivalent(get_docs(arg), std::string_view(expected),
                            result_listener->stream());
}

}  // namespace test

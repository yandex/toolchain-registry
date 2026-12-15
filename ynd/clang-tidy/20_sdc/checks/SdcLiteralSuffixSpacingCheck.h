#pragma once

#include "bridge_header.h"

namespace clang::tidy::sdc {
class SdcLiteralSuffixSpacingCheck final : public ClangTidyCheck {
  public:
    using ClangTidyCheck::ClangTidyCheck;
    void registerMatchers(ast_matchers::MatchFinder *Finder) override;
    void check(const ast_matchers::MatchFinder::MatchResult &Result) override;
};
} // namespace clang::tidy::sdc

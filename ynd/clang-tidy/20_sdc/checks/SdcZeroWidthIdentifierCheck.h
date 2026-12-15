#pragma once

#include "bridge_header.h"

namespace clang::tidy::sdc {
class SdcZeroWidthIdentifierCheck final : public ClangTidyCheck {
  public:
    using ClangTidyCheck::ClangTidyCheck;
    void inspect(StringRef Name, SourceLocation Loc);
    void registerMatchers(ast_matchers::MatchFinder *Finder) override;
    void check(const ast_matchers::MatchFinder::MatchResult &Result) override;
    void registerPPCallbacks(const SourceManager &, Preprocessor *PP, Preprocessor *) override;
};
} // namespace clang::tidy::sdc

#pragma once

#include "bridge_header.h"

namespace clang::tidy::sdc {
class SdcExpansionToDefinedCheck final : public ClangTidyCheck {
  public:
    using ClangTidyCheck::ClangTidyCheck;
    void registerPPCallbacks(const SourceManager &, Preprocessor *PP, Preprocessor *) override;
};
} // namespace clang::tidy::sdc

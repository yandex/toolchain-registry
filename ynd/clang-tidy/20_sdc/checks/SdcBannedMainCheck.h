#pragma once

#include "bridge_header.h"

namespace clang {
namespace tidy {
namespace sdc {

class SdcBannedMainCheck : public ClangTidyCheck {
public:
    SdcBannedMainCheck(StringRef Name, ClangTidyContext* Context);
    void registerPPCallbacks(const SourceManager&, Preprocessor*, Preprocessor*) override;
    void onEndOfTranslationUnit() override;
    void registerMatchers(ast_matchers::MatchFinder* Finder) override;
    void check(const ast_matchers::MatchFinder::MatchResult& Result) override;
private:
    llvm::SmallVector<SourceLocation, 8> CallTokens;
    llvm::DenseSet<unsigned> Exempt;
    llvm::DenseSet<unsigned> Reported;
};

} // namespace sdc
} // namespace tidy
} // namespace clang

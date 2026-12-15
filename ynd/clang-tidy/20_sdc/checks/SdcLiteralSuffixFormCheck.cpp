#include "SdcLiteralSuffixFormCheck.h"
#include "SdcCodeSelection.h"
#include "clang/ASTMatchers/ASTMatchFinder.h"

using namespace clang::ast_matchers;
namespace clang::tidy::sdc {
void SdcLiteralSuffixFormCheck::registerMatchers(MatchFinder *Finder) {
    Finder->addMatcher(functionDecl(unless(isImplicit())).bind("operator"), this);
}
void SdcLiteralSuffixFormCheck::check(const MatchFinder::MatchResult &Result) {
    const auto *F = Result.Nodes.getNodeAs<FunctionDecl>("operator");
    if (F->getDeclName().getNameKind() != DeclarationName::CXXLiteralOperatorName)
        return;
    const auto Suffix = F->getDeclName().getCXXLiteralIdentifier()->getName();
    if ((!Suffix.starts_with("_") || Suffix.contains("__")) &&
        isInAnalyzedCode(*F, F->getLocation(), *Result.Context))
        diag(F->getLocation(),
             "literal suffix must begin with a single underscore and contain no double underscore");
}
} // namespace clang::tidy::sdc

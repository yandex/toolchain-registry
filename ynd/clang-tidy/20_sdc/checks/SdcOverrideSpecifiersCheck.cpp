#include "SdcOverrideSpecifiersCheck.h"
#include "SdcCodeSelection.h"
#include "clang/AST/Attr.h"
#include "clang/ASTMatchers/ASTMatchFinder.h"

using namespace clang::ast_matchers;
namespace clang::tidy::sdc {
void SdcOverrideSpecifiersCheck::registerMatchers(MatchFinder *Finder) {
    Finder->addMatcher(cxxMethodDecl(isOverride(), unless(isImplicit())).bind("method"), this);
}
void SdcOverrideSpecifiersCheck::check(const MatchFinder::MatchResult &Result) {
    const auto *M = Result.Nodes.getNodeAs<CXXMethodDecl>("method");
    if (M->isOutOfLine() || !isInAnalyzedCode(*M, M->getLocation(), *Result.Context))
        return;
    if (M->isVirtualAsWritten() || M->hasAttr<OverrideAttr>() == M->hasAttr<FinalAttr>())
        diag(M->getLocation(),
             "declare an overriding method with exactly one of override or final and omit virtual");
}
} // namespace clang::tidy::sdc

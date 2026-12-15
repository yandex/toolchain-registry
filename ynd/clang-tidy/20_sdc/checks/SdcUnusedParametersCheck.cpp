#include "SdcUnusedParametersCheck.h"
#include "SdcCodeSelection.h"
#include "clang/AST/Attr.h"
#include "clang/ASTMatchers/ASTMatchFinder.h"

using namespace clang::ast_matchers;
namespace clang::tidy::sdc {
void SdcUnusedParametersCheck::registerMatchers(MatchFinder *Finder) {
    Finder->addMatcher(functionDecl(isDefinition(), unless(isImplicit())).bind("function"), this);
}
void SdcUnusedParametersCheck::check(const MatchFinder::MatchResult &Result) {
    const auto *F = Result.Nodes.getNodeAs<FunctionDecl>("function");
    if (!F->doesThisDeclarationHaveABody() || F->isDefaulted() || F->isDeleted())
        return;
    for (const auto *P : F->parameters()) {
        if (P->getIdentifier() && !P->isReferenced() && !P->hasAttr<UnusedAttr>() &&
            isInAnalyzedCode(*P, P->getLocation(), *Result.Context))
            diag(P->getLocation(), "use named parameter %0 or omit its name") << P;
    }
}
} // namespace clang::tidy::sdc

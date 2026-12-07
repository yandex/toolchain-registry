#include "SdcBannedMainCheck.h"

#include "SdcCodeSelection.h"
#include "clang/AST/ASTContext.h"
#include "clang/Lex/Preprocessor.h"
#include "clang/ASTMatchers/ASTMatchFinder.h"

using namespace clang::ast_matchers;

namespace clang {
namespace tidy {
namespace sdc {

SdcBannedMainCheck::SdcBannedMainCheck(
    StringRef Name, ClangTidyContext* Context)
    : ClangTidyCheck(Name, Context) {}

void SdcBannedMainCheck::registerPPCallbacks(const SourceManager& SM, Preprocessor* PP, Preprocessor*) {
    PP->setTokenWatcher([this, &SM, Previous = SourceLocation{}](const Token& T) mutable {
        if (Previous.isValid() && T.is(tok::l_paren) && isWrittenInAnalyzedSource(Previous, SM))
            CallTokens.push_back(Previous);
        Previous = T.is(tok::identifier) && T.getIdentifierInfo()->isStr("main")
            ? T.getLocation() : SourceLocation{};
    });
}

void SdcBannedMainCheck::onEndOfTranslationUnit() {
    for (SourceLocation L : CallTokens)
        if (!Exempt.contains(L.getRawEncoding()) && Reported.insert(L.getRawEncoding()).second)
            diag(L, "the token 'main' followed by '(' is reserved for the global entry point declaration");
}

void SdcBannedMainCheck::registerMatchers(MatchFinder* Finder) {
    // We ban functions named 'main' UNLESS they are in the global namespace
    // To do this, we match any function named "main" and check its DeclContext.
    Finder->addMatcher(
        functionDecl(hasName("main"), unless(isImplicit()), unless(isExpansionInSystemHeader())).bind("func"),
        this);
}

void SdcBannedMainCheck::check(const MatchFinder::MatchResult& Result) {
    const auto* Func = Result.Nodes.getNodeAs<FunctionDecl>("func");
    if (!Func) return;

    if (Func->isMain()) {
        Exempt.insert(Func->getLocation().getRawEncoding());
        return;
    }
    Reported.insert(Func->getLocation().getRawEncoding());
    diag(Func->getLocation(), "functions shall not be named 'main' unless they are the global program entry point");
}

} // namespace sdc
} // namespace tidy
} // namespace clang

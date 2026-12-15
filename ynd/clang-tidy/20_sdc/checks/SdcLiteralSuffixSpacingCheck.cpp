#include "SdcLiteralSuffixSpacingCheck.h"
#include "SdcCodeSelection.h"
#include "clang/ASTMatchers/ASTMatchFinder.h"
#include "clang/Lex/Lexer.h"

using namespace clang::ast_matchers;
namespace clang::tidy::sdc {
void SdcLiteralSuffixSpacingCheck::registerMatchers(MatchFinder *Finder) {
    Finder->addMatcher(functionDecl(unless(isImplicit())).bind("operator"), this);
}
void SdcLiteralSuffixSpacingCheck::check(const MatchFinder::MatchResult &Result) {
    const auto *F = Result.Nodes.getNodeAs<FunctionDecl>("operator");
    if (F->getDeclName().getNameKind() != DeclarationName::CXXLiteralOperatorName ||
        !isInAnalyzedCode(*F, F->getLocation(), *Result.Context))
        return;
    const auto &SM = *Result.SourceManager;
    const auto Literal =
        Lexer::findNextToken(SM.getSpellingLoc(F->getLocation()), SM, Result.Context->getLangOpts());
    if (Literal && Literal->is(tok::string_literal) && !Literal->hasUDSuffix())
        diag(F->getLocation(), "write the literal suffix immediately after the quotation marks");
}
} // namespace clang::tidy::sdc

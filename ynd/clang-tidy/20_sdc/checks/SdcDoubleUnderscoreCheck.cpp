#include "SdcDoubleUnderscoreCheck.h"
#include "SdcIdentifierSpelling.h"
#include "clang/ASTMatchers/ASTMatchFinder.h"

using namespace clang::ast_matchers;
namespace clang::tidy::sdc {
void SdcDoubleUnderscoreCheck::inspect(StringRef Name, SourceLocation Loc) {
    if (Name.contains("__"))
        diag(Loc, "identifier contains a reserved double underscore");
}
void SdcDoubleUnderscoreCheck::registerMatchers(MatchFinder *Finder) {
    Finder->addMatcher(namedDecl(unless(isImplicit())).bind("decl"), this);
}
void SdcDoubleUnderscoreCheck::check(const MatchFinder::MatchResult &Result) {
    const auto *D = Result.Nodes.getNodeAs<NamedDecl>("decl");
    if (D->getIdentifier() && D->getName().contains("__") &&
        !isTemplateSpecialization(D) && isWrittenInAnalyzedSource(D->getLocation(), *Result.SourceManager))
        inspect(D->getName(), D->getLocation());
}
void SdcDoubleUnderscoreCheck::registerPPCallbacks(const SourceManager &, Preprocessor *PP, Preprocessor *) {
    PP->addPPCallbacks(
        std::make_unique<MacroIdentifierCallbacks<SdcDoubleUnderscoreCheck>>(*this, PP->getSourceManager()));
}
} // namespace clang::tidy::sdc

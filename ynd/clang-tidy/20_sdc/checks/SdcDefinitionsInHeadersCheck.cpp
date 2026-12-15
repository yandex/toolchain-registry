#include "SdcDefinitionsInHeadersCheck.h"
#include "SdcCodeSelection.h"
#include "SdcDeclarationUtils.h"
#include "clang/ASTMatchers/ASTMatchFinder.h"

using namespace clang::ast_matchers;
namespace clang::tidy::sdc {
void SdcDefinitionsInHeadersCheck::registerMatchers(MatchFinder *Finder) {
    Finder->addMatcher(functionDecl(isDefinition(), unless(isImplicit())).bind("function"), this);
    Finder->addMatcher(varDecl(hasGlobalStorage(), unless(isImplicit())).bind("variable"), this);
}
void SdcDefinitionsInHeadersCheck::check(const MatchFinder::MatchResult &Result) {
    const NamedDecl *Definition;
    if (const auto *F = Result.Nodes.getNodeAs<FunctionDecl>("function")) {
        if (F->isInlined() || F->getDescribedFunctionTemplate() || F->isTemplateInstantiation() ||
            F->getDeclContext()->isDependentContext())
            return;
        Definition = F;
    } else {
        const auto *V = Result.Nodes.getNodeAs<VarDecl>("variable");
        if (!V->isThisDeclarationADefinition() || V->isInline() || V->isLocalVarDecl() ||
            V->getDescribedVarTemplate() || V->getDeclContext()->isDependentContext() ||
            isTemplateInstantiation(V->getTemplateSpecializationKind()))
            return;
        Definition = V;
    }
    const auto Loc = Definition->getLocation();
    const bool Header = Result.Context->getLangOpts().IsHeaderFile ||
                        declaration_detail::inHeader(Loc, *Result.SourceManager);
    if (Definition->hasExternalFormalLinkage() && Header &&
        isInAnalyzedCode(*Definition, Loc, *Result.Context))
        diag(Loc, "define externally linked non-inline %0 outside the header") << Definition;
}
} // namespace clang::tidy::sdc

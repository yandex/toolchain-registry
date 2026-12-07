#include "SdcPairedGlobalDeleteCheck.h"
#include "SdcCodeSelection.h"
#include "clang/AST/ASTContext.h"
#include "clang/ASTMatchers/ASTMatchFinder.h"

using namespace clang::ast_matchers;

namespace clang::tidy::sdc {
void SdcPairedGlobalDeleteCheck::registerMatchers(MatchFinder* Finder) {
    Finder->addMatcher(functionDecl(isDefinition(), unless(isImplicit()),
        unless(cxxMethodDecl()), anyOf(hasOverloadedOperatorName("delete"),
        hasOverloadedOperatorName("delete[]"))).bind("op"), this);
}

void SdcPairedGlobalDeleteCheck::check(const MatchFinder::MatchResult& R) {
    auto* F = R.Nodes.getNodeAs<FunctionDecl>("op");
    auto& C = *R.Context;
    const auto& SM = *R.SourceManager;
    std::optional<unsigned> Alignment;
    bool Nothrow = false;
    if (!F->isReplaceableGlobalAllocationFunction(&Alignment, &Nothrow) || Nothrow ||
        !isInAnalyzedCode(*F, F->getLocation(), C)) return;
    const bool Sized = F->getNumParams() == (Alignment ? 3u : 2u);
    const auto File = SM.getFileID(SM.getExpansionLoc(F->getLocation()));
    for (const auto* D : F->getDeclContext()->getRedeclContext()->lookup(F->getDeclName())) {
        const auto* Other = dyn_cast<FunctionDecl>(D);
        if (!Other || !(Other = Other->getDefinition())) continue;
        std::optional<unsigned> OtherAlignment;
        bool OtherNothrow = false;
        if (Other->isReplaceableGlobalAllocationFunction(&OtherAlignment, &OtherNothrow) &&
            !OtherNothrow && Alignment.has_value() == OtherAlignment.has_value() &&
            F->getNumParams() != Other->getNumParams() &&
            File == SM.getFileID(SM.getExpansionLoc(Other->getLocation()))) return;
    }
    diag(F->getLocation(), "define the corresponding %select{sized|unsized}0 overload of %1 in the same file")
        << unsigned(Sized) << F;
}
} // namespace clang::tidy::sdc

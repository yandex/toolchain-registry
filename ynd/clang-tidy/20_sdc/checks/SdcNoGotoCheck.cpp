#include "SdcNoGotoCheck.h"
#include "SdcMacroTokenLocation.h"
#include "SdcCodeSelection.h"

#include "clang/AST/Stmt.h"
#include "clang/ASTMatchers/ASTMatchFinder.h"
#include "clang/Basic/SourceManager.h"

using namespace clang::ast_matchers;

namespace clang {
namespace tidy {
namespace sdc {

SdcNoGotoCheck::SdcNoGotoCheck(StringRef Name, ClangTidyContext* Context)
    : ClangTidyCheck(Name, Context), CheckEnclosure(Name == "sdc-goto-enclosure") {}

void SdcNoGotoCheck::registerMatchers(MatchFinder* Finder) {
    Finder->addMatcher(
        gotoStmt(unless(isExpansionInSystemHeader())).bind("goto"), this);
}

void SdcNoGotoCheck::check(const MatchFinder::MatchResult& Result) {
    const auto* Goto = Result.Nodes.getNodeAs<GotoStmt>("goto");
    if (!Goto) {
        return;
    }
    if (!isInAnalyzedCode(*Goto, Goto->getGotoLoc(), *Result.Context)) {
        return;
    }

    if (CheckEnclosure) {
        auto Ancestor = [&](const Stmt* S) -> const Stmt* {
            auto Parents = Result.Context->getParents(*S);
            return Parents.empty() ? nullptr : Parents[0].get<Stmt>();
        };
        // Consecutive labels share their enclosing compound statement.
        for (const Stmt* Container = Ancestor(Goto->getLabel()->getStmt()); Container;
             Container = Ancestor(Container)) {
            if (!isa<LabelStmt, SwitchCase, CompoundStmt>(Container)) break;
            for (const Stmt* S = Goto; S; S = Ancestor(S)) {
                if (S == Container) return;
                if (isa<LambdaExpr>(S)) break;
            }
            if (isa<CompoundStmt>(Container)) break;
        }
    }

    const SourceManager& SM = *Result.SourceManager;
    SourceLocation Location = diagnosticSpellingLoc(Goto->getGotoLoc(), SM);
    for (const Decl* Instance :
         AnalysisInstances.claim(*Goto, Goto->getGotoLoc(), *Result.Context)) {
        (void)Instance;
        if (CheckEnclosure)
            diag(Location, "jump target must be directly enclosed by a statement enclosing this goto");
        else
            diag(Location, "goto statement should not be used");
    }
}

} // namespace sdc
} // namespace tidy
} // namespace clang

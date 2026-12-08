#include "SdcCatchClassByReferenceCheck.h"

#include "clang/AST/StmtCXX.h"
#include "clang/ASTMatchers/ASTMatchFinder.h"

using namespace clang::ast_matchers;

namespace clang {
namespace tidy {
namespace sdc {

SdcCatchClassByReferenceCheck::SdcCatchClassByReferenceCheck(
    StringRef Name, ClangTidyContext* Context)
    : SdcPolicyCheck(Name, Context) {}

void SdcCatchClassByReferenceCheck::registerMatchers(MatchFinder* Finder) {
    Finder->addMatcher(cxxCatchStmt(unless(isExpansionInSystemHeader())).bind("handler"), this);
}

void SdcCatchClassByReferenceCheck::check(const MatchFinder::MatchResult& Result) {
    const auto* Handler = Result.Nodes.getNodeAs<CXXCatchStmt>("handler");
    const auto* Parameter = Handler->getExceptionDecl();
    if (!Parameter || !Parameter->getType()->isRecordType())
        return;

    SourceLocation Loc = Parameter->getBeginLoc();
    if (!isInAnalyzedCode(*Handler, Loc, *Result.Context))
        return;

    for (const Decl* Instance : AnalysisInstances.claim(*Handler, Loc, *Result.Context))
        diagnoseAnalysisInstance(*this, Instance, *Result.Context, Loc,
                                 "catch class type %0 by reference", Parameter->getType());
}

} // namespace sdc
} // namespace tidy
} // namespace clang

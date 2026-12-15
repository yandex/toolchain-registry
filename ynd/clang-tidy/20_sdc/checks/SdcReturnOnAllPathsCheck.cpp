#include "SdcReturnOnAllPathsCheck.h"
#include "SdcCodeSelection.h"
#include "clang/ASTMatchers/ASTMatchFinder.h"
#include "clang/Analysis/Analyses/ReachableCode.h"
#include "clang/Analysis/CFG.h"

using namespace clang::ast_matchers;
namespace clang::tidy::sdc {
namespace {
bool fallsThrough(const CFG &Graph) {
    llvm::BitVector Live(Graph.getNumBlockIDs());
    reachable_code::ScanReachableFromBlock(&Graph.getEntry(), Live);
    // Without exceptional call edges, handlers can be separate CFG roots.
    for (const auto *Block : Graph)
        if (Block->pred_empty() && isa_and_nonnull<CXXTryStmt>(Block->getTerminatorStmt()))
            reachable_code::ScanReachableFromBlock(Block, Live);

    CFGBlock::FilterOptions Filter;
    Filter.IgnoreDefaultsWithCoveredEnums = true;
    for (auto P = Graph.getExit().filtered_pred_start_end(Filter); P.hasMore(); ++P) {
        const auto *Block = *P;
        if (!Live[Block->getBlockID()] || Block->hasNoReturnElement() ||
            isa_and_nonnull<CXXTryStmt>(Block->getTerminatorStmt()))
            continue;
        const Stmt *Last = nullptr;
        for (auto I = Block->rbegin(); I != Block->rend(); ++I) {
            if (const auto Item = I->getAs<CFGStmt>()) {
                Last = Item->getStmt();
                break;
            }
        }
        if (!isa_and_nonnull<ReturnStmt, CXXThrowExpr, CXXTryStmt, CoreturnStmt>(Last))
            return true;
    }
    return false;
}
} // namespace
void SdcReturnOnAllPathsCheck::registerMatchers(MatchFinder *Finder) {
    Finder->addMatcher(functionDecl(isDefinition(), unless(returns(voidType()))).bind("function"), this);
}
void SdcReturnOnAllPathsCheck::check(const MatchFinder::MatchResult &Result) {
    const auto *F = Result.Nodes.getNodeAs<FunctionDecl>("function");
    if (F->isMain() || F->isDefaulted() || F->isDeleted() || !F->doesThisDeclarationHaveABody())
        return;
    auto *Body = F->getBody();
    if (!Body || isa<CoroutineBodyStmt>(Body) || F->getReturnType()->isDependentType() ||
        !isInAnalyzedCode(*F, Body->getEndLoc(), *Result.Context))
        return;
    CFG::BuildOptions Options;
    Options.AddImplicitDtors = true;
    const auto Graph = CFG::buildCFG(F, Body, Result.Context, Options);
    if (Graph && fallsThrough(*Graph))
        diag(Body->getEndLoc(), "control reaches the end of a non-void function without returning a value");
}
} // namespace clang::tidy::sdc

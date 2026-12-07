#include "SdcAlgorithmResultUsedCheck.h"
#include "SdcCodeSelection.h"

#include "clang/AST/ASTContext.h"
#include "clang/AST/DeclCXX.h"
#include "clang/AST/Expr.h"
#include "clang/AST/ExprCXX.h"
#include "clang/AST/Stmt.h"
#include "clang/ASTMatchers/ASTMatchFinder.h"
#include "clang/ASTMatchers/ASTMatchers.h"

using namespace clang::ast_matchers;

namespace clang {
namespace tidy {
namespace sdc {

SdcAlgorithmResultUsedCheck::SdcAlgorithmResultUsedCheck(StringRef Name,
                                                          ClangTidyContext* Context)
    : ClangTidyCheck(Name, Context) {}

// Returns true if the expression result is discarded (not used).
// Per the rule, a cast to void is also "not used".
// Walks through: ExprWithCleanups (destructor wrapping) and void casts.
static bool isResultDiscarded(const Expr* E, ASTContext& Ctx) {
    const Expr* Current = E;
    for (;;) {
        auto Parents = Ctx.getParents(*Current);
        if (Parents.empty()) return false;

        const DynTypedNode& P = Parents[0];

        // Direct expression statement — result is dropped.
        if (P.get<CompoundStmt>()) return true;

        if (const auto* I = P.get<IfStmt>())
            return I->getThen() == Current || I->getElse() == Current;
        if (const auto* W = P.get<WhileStmt>()) return W->getBody() == Current;
        if (const auto* D = P.get<DoStmt>()) return D->getBody() == Current;
        if (const auto* F = P.get<ForStmt>())
            return F->getBody() == Current || F->getInc() == Current || F->getInit() == Current;
        if (const auto* R = P.get<CXXForRangeStmt>()) return R->getBody() == Current;
        if (const auto* Conditional = P.get<ConditionalOperator>()) {
            if (Conditional->getCond() == Current) return false;
            Current = Conditional;
            continue;
        }
        if (const auto* L = P.get<LabelStmt>()) return L->getSubStmt() == Current;
        if (const auto* L = P.get<SwitchCase>()) return L->getSubStmt() == Current;
        if (const auto* Paren = P.get<ParenExpr>()) {
            Current = Paren;
            continue;
        }
        if (const auto* B = P.get<BinaryOperator>()) {
            if (B->getOpcode() != BO_Comma) return false;
            if (B->getLHS() == Current) return true;
            Current = B;
            continue;
        }
        // ExprWithCleanups is a transparent wrapper; keep walking.
        if (const auto* EWC = P.get<ExprWithCleanups>()) {
            Current = EWC;
            continue;
        }

        // Void cast (both C-style and static_cast<void>) — explicitly discarded.
        if (const auto* Cast = P.get<CastExpr>()) {
            if (Cast->getType()->isVoidType()) {
                return true;
            }
        }

        // Any other expression or statement parent means the value is used.
        return false;
    }
}

// Returns true when D is inside the std namespace (handles inline sub-namespaces).
static bool isInStdNamespace(const Decl* D) {
    const DeclContext* DC = D->getDeclContext()->getEnclosingNamespaceContext();
    const auto* NS = dyn_cast<NamespaceDecl>(DC);
    return NS && NS->isStdNamespace();
}

void SdcAlgorithmResultUsedCheck::registerMatchers(MatchFinder* Finder) {
    // std::remove, std::remove_if, std::unique.
    // The <cstdio> remove(const char*) is filtered in check() via getPrimaryTemplate().
    Finder->addMatcher(
        callExpr(
            callee(functionDecl(hasAnyName("remove", "remove_if", "unique"))),
            unless(isExpansionInSystemHeader()),
            unless(cxxMemberCallExpr())
        ).bind("algo"),
        this
    );

    Finder->addMatcher(
        cxxMemberCallExpr(
            callee(cxxMethodDecl(hasName("release"),
                ofClass(classTemplateSpecializationDecl(hasName("::std::unique_ptr"))))),
            unless(isExpansionInSystemHeader())
        ).bind("memberResult"), this);

    // Member empty() — .empty() call on any object.
    Finder->addMatcher(
        cxxMemberCallExpr(
            callee(cxxMethodDecl(hasName("empty"))),
            unless(isExpansionInSystemHeader())
        ).bind("memberResult"),
        this
    );

    // Non-member std::empty() (C++17 <iterator> form).
    Finder->addMatcher(
        callExpr(
            callee(functionDecl(hasName("empty"))),
            unless(isExpansionInSystemHeader()),
            unless(cxxMemberCallExpr())
        ).bind("empty"),
        this
    );
}

void SdcAlgorithmResultUsedCheck::check(const MatchFinder::MatchResult& Result) {
    ASTContext* Ctx = Result.Context;

    if (const auto* CE = Result.Nodes.getNodeAs<CallExpr>("algo")) {
        if (!isInAnalyzedCode(*CE, CE->getBeginLoc(), *Ctx)) return;
        const FunctionDecl* FD = CE->getDirectCallee();
        if (!FD || !isInStdNamespace(FD)) return;
        // Exclude <cstdio> remove(const char*): it has no primary template.
        // Algorithm remove/remove_if/unique are function templates.
        if (!FD->getPrimaryTemplate()) return;

        if (isResultDiscarded(CE, *Ctx)) {
            for (const Decl* Instance :
                 AnalysisInstances.claim(*CE, CE->getBeginLoc(), *Ctx)) {
                (void)Instance;
                diag(CE->getBeginLoc(),
                     "the result of '%0' shall be used")
                    << FD->getName();
            }
        }
        return;
    }

    if (const auto* MCE = Result.Nodes.getNodeAs<CXXMemberCallExpr>("memberResult")) {
        if (!isInAnalyzedCode(*MCE, MCE->getBeginLoc(), *Ctx)) return;
        // Only flag std library empty() per the rule.
        const CXXMethodDecl* MD = MCE->getMethodDecl();
        if (!MD || !isInStdNamespace(MD)) return;

        if (isResultDiscarded(MCE, *Ctx)) {
            for (const Decl* Instance :
                 AnalysisInstances.claim(*MCE, MCE->getBeginLoc(), *Ctx)) {
                (void)Instance;
                diag(MCE->getBeginLoc(),
                     "the result of '%0' shall be used") << MD->getName();
            }
        }
        return;
    }

    if (const auto* CE = Result.Nodes.getNodeAs<CallExpr>("empty")) {
        if (!isInAnalyzedCode(*CE, CE->getBeginLoc(), *Ctx)) return;
        const FunctionDecl* FD = CE->getDirectCallee();
        if (!FD || !isInStdNamespace(FD)) return;

        if (isResultDiscarded(CE, *Ctx)) {
            for (const Decl* Instance :
                 AnalysisInstances.claim(*CE, CE->getBeginLoc(), *Ctx)) {
                (void)Instance;
                diag(CE->getBeginLoc(),
                     "the result of 'std::empty' shall be used");
            }
        }
    }
}

} // namespace sdc
} // namespace tidy
} // namespace clang

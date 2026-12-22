#include "SdcForRangeInitOneCallCheck.h"

#include "clang/AST/ASTContext.h"
#include "clang/AST/DeclCXX.h"
#include "clang/AST/Expr.h"
#include "clang/AST/ExprCXX.h"
#include "clang/AST/Stmt.h"
#include "clang/AST/StmtCXX.h"
#include "clang/ASTMatchers/ASTMatchFinder.h"
#include "llvm/ADT/SmallVector.h"

using namespace clang::ast_matchers;

namespace clang {
namespace tidy {
namespace sdc {

SdcForRangeInitOneCallCheck::SdcForRangeInitOneCallCheck(
    StringRef Name, ClangTidyContext* Context)
    : ClangTidyCheck(Name, Context) {}

void SdcForRangeInitOneCallCheck::registerMatchers(MatchFinder* Finder) {
    Finder->addMatcher(
        cxxForRangeStmt(unless(isExpansionInSystemHeader())).bind("for"),
        this);
}

namespace {

// Include implicit class constructions, such as copies of initializer-list
// elements, alongside explicit calls and overloaded operators.
void collectCalls(const Expr* E, llvm::SmallVectorImpl<const Expr*>& Calls) {
    if (isa<CallExpr>(E) ||
        (isa<CXXConstructExpr>(E) && E->getType()->isRecordType()))
        Calls.push_back(E);

    for (const Stmt* Child : E->children()) {
        if (const auto* ChildExpr = dyn_cast_or_null<Expr>(Child))
            collectCalls(ChildExpr, Calls);
    }
}

} // namespace

void SdcForRangeInitOneCallCheck::check(
    const MatchFinder::MatchResult& Result) {

    const auto* FS = Result.Nodes.getNodeAs<CXXForRangeStmt>("for");
    if (!FS) return;

    const Expr* RangeInit = FS->getRangeInit();
    if (!RangeInit) return;

    llvm::SmallVector<const Expr*, 4> Calls;
    collectCalls(RangeInit, Calls);
    if (Calls.size() <= 1) return;

    diag(RangeInit->getBeginLoc(),
         "for-range initializer contains %0 function call(s); "
         "at most one is permitted")
        << static_cast<unsigned>(Calls.size());

    for (const Expr* E : Calls) {
        if (const auto* Construct = dyn_cast<CXXConstructExpr>(E)) {
            const auto* Ctor = Construct->getConstructor();
            diag(Construct->getExprLoc(),
                 "%select{constructor|copy constructor|move constructor}0 "
                 "of %1 is called here", DiagnosticIDs::Note)
                << (Ctor->isCopyConstructor() ? 1 : Ctor->isMoveConstructor() ? 2 : 0)
                << Construct->getType().getUnqualifiedType();
            continue;
        }

        const auto* Call = cast<CallExpr>(E);
        const auto* Op = dyn_cast<CXXOperatorCallExpr>(Call);
        const auto* Target = Call->getCallee()->IgnoreParenImpCasts();
        SourceLocation Loc = Op ? Op->getOperatorLoc() : Target->getExprLoc();
        if (Loc.isInvalid())
            Loc = Call->getBeginLoc();
        if (const auto* Callee = Call->getDirectCallee())
            diag(Loc, "call to %0 here", DiagnosticIDs::Note) << Callee->getDeclName();
        else if (const auto* Member = dyn_cast<CXXDependentScopeMemberExpr>(Target))
            diag(Member->getMemberLoc(), "call to %0 here", DiagnosticIDs::Note)
                << Member->getMember();
        else
            diag(Loc, "function call here", DiagnosticIDs::Note);
    }
}

} // namespace sdc
} // namespace tidy
} // namespace clang

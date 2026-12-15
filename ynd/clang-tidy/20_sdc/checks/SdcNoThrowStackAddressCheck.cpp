#include "SdcNoThrowStackAddressCheck.h"
#include "SdcCodeSelection.h"
#include "clang/AST/ASTContext.h"
#include "clang/AST/Decl.h"
#include "clang/AST/Expr.h"
#include "clang/ASTMatchers/ASTMatchFinder.h"

using namespace clang::ast_matchers;

namespace clang {
    namespace tidy {
        namespace sdc {

            SdcNoThrowStackAddressCheck::SdcNoThrowStackAddressCheck(
                StringRef Name, ClangTidyContext* Context)
                : ClangTidyCheck(Name, Context)
            {
            }

            void SdcNoThrowStackAddressCheck::registerMatchers(MatchFinder* Finder) {
                Finder->addMatcher(cxxThrowExpr(unless(isExpansionInSystemHeader())).bind("throw"), this);
            }

            namespace {
                // Trace the value passed to the exception. An address used to
                // compute a condition, read a member, or call a function does
                // not by itself establish that the result carries that address.
                const UnaryOperator* thrownAddress(const Expr* E) {
                    if (!E) return nullptr;
                    E = E->IgnoreParens();
                    if (const auto* Cleanups = dyn_cast<ExprWithCleanups>(E))
                        return thrownAddress(Cleanups->getSubExpr());
                    if (const auto* Cast = dyn_cast<CastExpr>(E)) {
                        if (Cast->getType()->isPointerType() || Cast->getCastKind() == CK_ConstructorConversion ||
                            Cast->getCastKind() == CK_NoOp) return thrownAddress(Cast->getSubExpr());
                    } else if (const auto* Addr = dyn_cast<UnaryOperator>(E)) {
                        if (Addr->getOpcode() == UO_AddrOf) {
                            const auto* Ref = dyn_cast<DeclRefExpr>(Addr->getSubExpr()->IgnoreParenImpCasts());
                            const auto* V = Ref ? dyn_cast<VarDecl>(Ref->getDecl()) : nullptr;
                            if (V && V->getStorageDuration() == SD_Automatic && !V->getType()->isReferenceType())
                                return Addr;
                        }
                    } else if (const auto* Cond = dyn_cast<ConditionalOperator>(E)) {
                        if (const auto* Addr = thrownAddress(Cond->getTrueExpr())) return Addr;
                        return thrownAddress(Cond->getFalseExpr());
                    } else if (const auto* Binary = dyn_cast<BinaryOperator>(E)) {
                        if (Binary->getOpcode() == BO_Comma) return thrownAddress(Binary->getRHS());
                        if (Binary->isAdditiveOp() && E->getType()->isPointerType()) {
                            if (const auto* Addr = thrownAddress(Binary->getLHS())) return Addr;
                            return thrownAddress(Binary->getRHS());
                        }
                    } else if (const auto* Temporary = dyn_cast<CXXBindTemporaryExpr>(E)) {
                        return thrownAddress(Temporary->getSubExpr());
                    } else if (const auto* Temporary = dyn_cast<MaterializeTemporaryExpr>(E)) {
                        return thrownAddress(Temporary->getSubExpr());
                    } else if (const auto* Call = dyn_cast<CallExpr>(E)) {
                        // A pointer result may alias one of the pointer arguments.
                        if (Call->getType()->isPointerType())
                            for (const Expr* Arg : Call->arguments())
                                if (const auto* Addr = thrownAddress(Arg)) return Addr;
                    } else if (const auto* Construct = dyn_cast<CXXConstructExpr>(E)) {
                        // A user exception may retain a pointer passed to its constructor.
                        for (const Expr* Arg : Construct->arguments())
                            if (const auto* Addr = thrownAddress(Arg)) return Addr;
                    } else if (const auto* Init = dyn_cast<InitListExpr>(E)) {
                        for (const Expr* Element : Init->inits())
                            if (const auto* Addr = thrownAddress(Element)) return Addr;
                    } else if (const auto* Lambda = dyn_cast<LambdaExpr>(E)) {
                        for (const Expr* Init : Lambda->capture_inits())
                            if (const auto* Addr = thrownAddress(Init)) return Addr;
                    }
                    return nullptr;
                }
            }

            void SdcNoThrowStackAddressCheck::check(
                const MatchFinder::MatchResult& Result) {
                const auto* Throw = Result.Nodes.getNodeAs<CXXThrowExpr>("throw");
                if (!isInAnalyzedCode(*Throw, Throw->getThrowLoc(), *Result.Context)) return;
                const auto* AddrOf = thrownAddress(Throw->getSubExpr());
                if (!AddrOf) return;
                const auto* Var = cast<DeclRefExpr>(AddrOf->getSubExpr()->IgnoreParenImpCasts())->getDecl();

                // Anchor the warning at the throw and the note at the address it carries.
                for (const Decl* Instance : AnalysisInstances.claim(
                         *Throw, Throw->getThrowLoc(), *Result.Context)) {
                    (void)Instance;
                    diag(Throw->getThrowLoc(),
                         "throw expression carries the address of an automatic "
                         "local variable; the address becomes dangling once the "
                         "exception leaves the function")
                        << Throw->getSourceRange();
                    diag(AddrOf->getOperatorLoc(),
                         "address-of automatic variable %0 captured here",
                         DiagnosticIDs::Note)
                        << Var;
                }
            }

        } // namespace sdc
    } // namespace tidy
} // namespace clang

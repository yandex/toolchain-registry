#include "SdcNoReturnStackAddressCheck.h"
#include "SdcCodeSelection.h"

#include "clang/AST/ASTContext.h"
#include "clang/AST/Decl.h"
#include "clang/AST/Expr.h"
#include "clang/AST/ExprCXX.h"
#include "clang/AST/LambdaCapture.h"
#include "clang/ASTMatchers/ASTMatchFinder.h"

using namespace clang::ast_matchers;

namespace clang {
    namespace tidy {
        namespace sdc {

            namespace {

                const Expr* peel(const Expr* E) {
                    return E ? E->IgnoreParenImpCasts() : nullptr;
                }

                bool isAutomaticObject(const VarDecl* VD) {
                    if (!VD) return false;
                    if (VD->getType()->isReferenceType()) return false;
                    return VD->hasLocalStorage();
                }

                const VarDecl* findAddressedAutomaticObject(const Expr* E);

                const VarDecl* findBaseAutomaticObject(const Expr* E) {
                    E = peel(E);
                    if (!E) return nullptr;

                    if (const auto* DRE = dyn_cast<DeclRefExpr>(E)) {
                        const auto* VD = dyn_cast<VarDecl>(DRE->getDecl());
                        return isAutomaticObject(VD) ? VD : nullptr;
                    }

                    if (const auto* ME = dyn_cast<MemberExpr>(E)) {
                        const auto* Field = dyn_cast<FieldDecl>(ME->getMemberDecl());
                        if (!Field || Field->getType()->isReferenceType()) return nullptr;
                        if (ME->isArrow()) return findAddressedAutomaticObject(ME->getBase());
                        return findBaseAutomaticObject(ME->getBase());
                    }

                    if (const auto* ASE = dyn_cast<ArraySubscriptExpr>(E)) {
                        return findAddressedAutomaticObject(ASE->getBase());
                    }

                    if (const auto* UO = dyn_cast<UnaryOperator>(E)) {
                        if (UO->getOpcode() == UO_Deref)
                            return findAddressedAutomaticObject(UO->getSubExpr());
                    }

                    return nullptr;
                }

                const VarDecl* findAddressedAutomaticObject(const Expr* E) {
                    E = peel(E);
                    if (!E) return nullptr;

                    // &x, &x.member, &arr[0]
                    if (const auto* UO = dyn_cast<UnaryOperator>(E)) {
                        if (UO->getOpcode() == UO_AddrOf) {
                            return findBaseAutomaticObject(UO->getSubExpr());
                        }
                        return nullptr;
                    }

                    // Bare array name in pointer-return context: array-to-pointer
                    // decay still designates the automatic array.
                    if (E->getType()->isArrayType())
                        return findBaseAutomaticObject(E);

                    // std::addressof(x)
                    if (const auto* CE = dyn_cast<CallExpr>(peel(E))) {
                        const FunctionDecl* FD = CE->getDirectCallee();
                        if (!FD || !FD->getIdentifier() || FD->getName() != "addressof") {
                            return nullptr;
                        }
                        const DeclContext* DC = FD->getDeclContext();
                        while (DC && DC->isInlineNamespace()) {
                            DC = DC->getParent();
                        }
                        const auto* NS = dyn_cast_or_null<NamespaceDecl>(DC);
                        if (!NS || !NS->isStdNamespace()) {
                            return nullptr;
                        }
                        if (CE->getNumArgs() == 0) return nullptr;
                        return findBaseAutomaticObject(CE->getArg(0));
                    }

                    return nullptr;
                }

                // Follow only directly invoked lambda bodies visible in this TU.
                // Other calls require separate interprocedural escape analysis.
                const VarDecl* findReturnedAutomatic(const Expr* E,
                                                     const FunctionDecl* Owner,
                                                     bool Pointer, unsigned Depth = 0);

                const VarDecl* findLambdaReturn(const Stmt* S,
                                                const FunctionDecl* Owner,
                                                bool Pointer, unsigned Depth) {
                    if (!S || isa<LambdaExpr>(S)) return nullptr;
                    if (const auto* Return = dyn_cast<ReturnStmt>(S))
                        return findReturnedAutomatic(Return->getRetValue(), Owner, Pointer, Depth);
                    for (const Stmt* Child : S->children())
                        if (const auto* V = findLambdaReturn(Child, Owner, Pointer, Depth)) return V;
                    return nullptr;
                }

                const VarDecl* findReturnedAutomatic(const Expr* E,
                                                     const FunctionDecl* Owner,
                                                     bool Pointer, unsigned Depth) {
                    if (!E || !Owner || Depth > 16) return nullptr;
                    const auto* V = Pointer ? findAddressedAutomaticObject(E) : findBaseAutomaticObject(E);
                    if (V && V->getDeclContext() == Owner) return V;
                    E = peel(E);
                    if (const auto* Cleanup = dyn_cast<ExprWithCleanups>(E))
                        return findReturnedAutomatic(Cleanup->getSubExpr(), Owner, Pointer, Depth + 1);
                    if (const auto* Q = dyn_cast<ConditionalOperator>(E)) {
                        if (const auto* Found = findReturnedAutomatic(Q->getTrueExpr(), Owner, Pointer, Depth + 1)) return Found;
                        return findReturnedAutomatic(Q->getFalseExpr(), Owner, Pointer, Depth + 1);
                    }
                    const auto* Call = dyn_cast<CXXOperatorCallExpr>(E);
                    if (!Call || Call->getOperator() != OO_Call || Call->getNumArgs() == 0) return nullptr;
                    const Expr* Object = peel(Call->getArg(0));
                    if (const auto* M = dyn_cast<MaterializeTemporaryExpr>(Object)) Object = peel(M->getSubExpr());
                    if (const auto* B = dyn_cast<CXXBindTemporaryExpr>(Object)) Object = peel(B->getSubExpr());
                    const auto* Lambda = dyn_cast<LambdaExpr>(Object);
                    if (!Lambda) return nullptr;
                    const auto* Callee = dyn_cast_or_null<CXXMethodDecl>(Call->getDirectCallee());
                    if (!Callee || !(Pointer ? Callee->getReturnType()->isPointerType() :
                                              Callee->getReturnType()->isReferenceType())) return nullptr;
                    const auto* Returned = findLambdaReturn(Callee->getBody(), Owner, Pointer, Depth + 1);
                    if (!Returned) return nullptr;
                    // A by-value capture denotes the closure's member, not the
                    // original local object identified by the DeclRefExpr.
                    for (const auto& Capture : Lambda->captures())
                        if (Capture.capturesVariable() && Capture.getCapturedVar() == Returned &&
                            Capture.getCaptureKind() == LCK_ByRef) return Returned;
                    return nullptr;
                }

                void diagnoseAddressReturn(ClangTidyCheck& Check,
                                           const ReturnStmt* Ret,
                                           const VarDecl* VD) {
                    Check.diag(Ret->getReturnLoc(),
                               "return statement returns the address of "
                               "automatic variable %0; the pointer becomes "
                               "dangling when the function returns")
                        << VD << Ret->getSourceRange();
                    Check.diag(VD->getLocation(),
                               "automatic variable declared here",
                               DiagnosticIDs::Note);
                }

                void diagnoseReferenceReturn(ClangTidyCheck& Check,
                                             const ReturnStmt* Ret,
                                             const VarDecl* VD) {
                    Check.diag(Ret->getReturnLoc(),
                               "return statement returns a reference to "
                               "automatic variable %0; the reference becomes "
                               "dangling when the function returns")
                        << VD << Ret->getSourceRange();
                    Check.diag(VD->getLocation(),
                               "automatic variable declared here",
                               DiagnosticIDs::Note);
                }

                bool initStoresAddressOfAutomatic(const Expr* Init,
                                                  const VarDecl*& VD) {
                    VD = findAddressedAutomaticObject(Init);
                    return VD != nullptr;
                }

                void analyzeReturnedLambda(ClangTidyCheck& Check,
                                           const ReturnStmt* Ret,
                                           const LambdaExpr* LE) {
                    auto InitIt = LE->capture_init_begin();
                    for (const LambdaCapture& Cap : LE->captures()) {
                        const VarDecl* Captured = nullptr;
                        if (Cap.capturesVariable()) {
                            Captured = dyn_cast<VarDecl>(Cap.getCapturedVar());
                        }

                        if (Captured && isAutomaticObject(Captured) &&
                            Cap.getCaptureKind() == LCK_ByRef) {
                            Check.diag(Cap.getLocation(),
                                       "returned lambda captures automatic "
                                       "variable %0 by reference; the capture "
                                       "becomes dangling when the function "
                                       "returns")
                                << Captured << Ret->getSourceRange();
                            Check.diag(Captured->getLocation(),
                                       "automatic variable declared here",
                                       DiagnosticIDs::Note);
                        }

                        if (InitIt != LE->capture_init_end()) {
                            const VarDecl* Addressed = nullptr;
                            if (initStoresAddressOfAutomatic(*InitIt, Addressed)) {
                                Check.diag((*InitIt)->getExprLoc(),
                                           "returned lambda captures the address "
                                           "of automatic variable %0; the stored "
                                           "pointer becomes dangling when the "
                                           "function returns")
                                    << Addressed << Ret->getSourceRange();
                                Check.diag(Addressed->getLocation(),
                                           "automatic variable declared here",
                                           DiagnosticIDs::Note);
                            }
                            ++InitIt;
                        }
                    }
                }

                void findReturnedLambdas(ClangTidyCheck& Check,
                                         const ReturnStmt* Ret,
                                         const Stmt* S) {
                    if (!S) return;
                    if (const auto* LE = dyn_cast<LambdaExpr>(S)) {
                        analyzeReturnedLambda(Check, Ret, LE);
                        // Do not recurse into the lambda body: only the lambda
                        // object being returned matters here, not lambdas that
                        // may be nested in its body.
                        return;
                    }

                    // A call can consume a closure synchronously. Its arguments
                    // are not the returned object; proving that the callee stores
                    // them would require separate escape analysis.
                    if (isa<CallExpr>(S)) return;
                    if (const auto* Conditional = dyn_cast<ConditionalOperator>(S)) {
                        findReturnedLambdas(Check, Ret, Conditional->getTrueExpr());
                        findReturnedLambdas(Check, Ret, Conditional->getFalseExpr());
                        return;
                    }
                    if (const auto* Binary = dyn_cast<BinaryOperator>(S)) {
                        if (Binary->getOpcode() == BO_Comma)
                            findReturnedLambdas(Check, Ret, Binary->getRHS());
                        return;
                    }
                    // Follow value-preserving wrappers and construction of the
                    // returned wrapper (e.g. std::function), not arbitrary operand
                    // trees such as a lambda used as a conditional's condition.
                    if (!isa<ExprWithCleanups, MaterializeTemporaryExpr,
                             CXXBindTemporaryExpr, CastExpr, ParenExpr,
                             CXXConstructExpr, InitListExpr>(S)) return;
                    for (const Stmt* Child : S->children()) {
                        findReturnedLambdas(Check, Ret, Child);
                    }
                }

            } // namespace

            SdcNoReturnStackAddressCheck::SdcNoReturnStackAddressCheck(
                StringRef Name, ClangTidyContext* Context)
                : ClangTidyCheck(Name, Context)
            {
            }

            void SdcNoReturnStackAddressCheck::registerMatchers(MatchFinder* Finder) {
                Finder->addMatcher(
                    returnStmt(
                        unless(isExpansionInSystemHeader()),
                        hasAncestor(functionDecl().bind("function")),
                        hasReturnValue(expr().bind("ret")))
                        .bind("return"),
                    this);
            }

            void SdcNoReturnStackAddressCheck::check(
                const MatchFinder::MatchResult& Result) {
                const auto* Ret = Result.Nodes.getNodeAs<ReturnStmt>("return");
                const auto* E = Result.Nodes.getNodeAs<Expr>("ret");
                if (!Ret || !E) return;
                if (!isInAnalyzedCode(*Ret, Ret->getReturnLoc(),
                                      *Result.Context)) {
                    return;
                }

                const auto* FD = Result.Nodes.getNodeAs<FunctionDecl>("function");
                QualType FuncRetTy = FD ? FD->getReturnType() : QualType{};

                for (const Decl* Instance : AnalysisInstances.claim(
                         *Ret, Ret->getReturnLoc(), *Result.Context)) {
                    (void)Instance;
                    if (!FuncRetTy.isNull() && FuncRetTy->isPointerType()) {
                        if (const VarDecl* VD = findReturnedAutomatic(E, FD, true)) {
                            diagnoseAddressReturn(*this, Ret, VD);
                            // Continue below: the same return can also construct a
                            // wrapper from a bad lambda, and both facts are useful.
                        }
                    }

                    // Reference return: returning `x` or `x.member` where the base
                    // object has automatic storage duration.  Restrict this to
                    // functions that actually return by reference so that return
                    // statements inside a returned lambda body are not mistaken for
                    // an outer dangling-reference return.
                    if (!FuncRetTy.isNull() && FuncRetTy->isReferenceType()) {
                        if (const VarDecl* VD = findReturnedAutomatic(E, FD, false)) {
                            diagnoseReferenceReturn(*this, Ret, VD);
                        }
                    }

                    findReturnedLambdas(*this, Ret, E);
                }
            }

        } // namespace sdc
    } // namespace tidy
} // namespace clang

#include "SdcFunctionToPointerContextCheck.h"
#include "clang/AST/ASTContext.h"
#include "clang/AST/Expr.h"
#include "clang/AST/ExprCXX.h"
#include "clang/AST/ParentMapContext.h"
#include "clang/AST/Stmt.h"
#include "clang/ASTMatchers/ASTMatchFinder.h"

using namespace clang::ast_matchers;

namespace clang {
    namespace tidy {
        namespace sdc {

            namespace {

                // Follow pointer-preserving wrappers to the context that consumes
                // the conversion. Other casts (e.g. pointer to bool) are significant.
                DynTypedNode meaningfulParent(DynTypedNode N, ASTContext& Ctx) {
                    while (true) {
                        auto Parents = Ctx.getParents(N);
                        if (Parents.empty()) return DynTypedNode();
                        DynTypedNode P = Parents[0];
                        const auto* Cast = P.get<ImplicitCastExpr>();
                        const auto* Temporary = P.get<MaterializeTemporaryExpr>();
                        if (P.get<ParenExpr>() ||
                            P.get<ConstantExpr>() ||
                            P.get<FullExpr>() ||
                            (Cast && Cast->getCastKind() == CK_NoOp &&
                             Cast->getType()->isFunctionPointerType() &&
                             Cast->getSubExpr()->getType()->isFunctionPointerType()) ||
                            (Temporary && Temporary->getType()->isFunctionPointerType())) {
                            N = P;
                            continue;
                        }
                        return P;
                    }
                }

            } // namespace

            SdcFunctionToPointerContextCheck::
                SdcFunctionToPointerContextCheck(StringRef Name,
                                                  ClangTidyContext* Context)
                : ClangTidyCheck(Name, Context)
            {
            }

            void SdcFunctionToPointerContextCheck::registerMatchers(
                MatchFinder* Finder) {
                Finder->addMatcher(
                    implicitCastExpr(unless(isExpansionInSystemHeader()),
                                     anyOf(hasCastKind(CK_FunctionToPointerDecay),
                                           allOf(hasCastKind(CK_UserDefinedConversion),
                                                 hasType(pointerType(pointee(functionType()))))))
                        .bind("cast"),
                    this);
            }

            void SdcFunctionToPointerContextCheck::check(
                const MatchFinder::MatchResult& Result) {
                const auto* CE =
                    Result.Nodes.getNodeAs<ImplicitCastExpr>("cast");
                if (!CE) return;
                ASTContext& Ctx = *Result.Context;
                DynTypedNode P =
                    meaningfulParent(DynTypedNode::create(*CE), Ctx);

                // Allowed parent shapes:
                //   * static_cast (and only static_cast - the rule explicitly
                //     names this form; other explicit casts are caught by
                //     sdc-no-function-pointer-casts);
                //   * VarDecl - initialization of a pointer-to-function var,
                //     since the var's type must match the cast destination;
                //   * BinaryOperator with isAssignmentOp() - assignment to a
                //     pointer-to-function lvalue;
                //   * CallExpr / CXXConstructExpr - passing as an argument
                //     where the parameter is pointer-to-function;
                //   * ReturnStmt - returning a pointer-to-function value.
                if (P.get<CXXStaticCastExpr>()) return;
                if (P.get<VarDecl>() || P.get<FieldDecl>() || P.get<CXXCtorInitializer>() || P.get<CXXConstructorDecl>()) return;
                if (const auto* BO = P.get<BinaryOperator>()) {
                    if (BO->isAssignmentOp()) return;
                }
                if (P.get<CallExpr>()) return;
                if (P.get<CXXConstructExpr>()) return;
                if (P.get<ReturnStmt>()) return;
                // InitListExpr: the function pointer is being placed into an
                // array element or aggregate member whose declared type is
                // pointer-to-function.  This is the "assigning to an object
                // with pointer-to-function type" exemption applied to aggregate
                // initialisation (e.g. `FnPtr arr[] = { f, g };`).
                if (P.get<InitListExpr>()) return;

                diag(CE->getExprLoc(),
                     "implicit conversion to pointer-to-function is only "
                     "permitted through a static_cast or when assigning to "
                     "an object with pointer-to-function type");
            }

        } // namespace sdc
    } // namespace tidy
} // namespace clang

#include "result_usage.h"

#include <clang/AST/ExprCXX.h>
#include <clang/AST/ParentMapContext.h>
#include <clang/AST/RecursiveASTVisitor.h>

namespace clang::tidy::eats {
    namespace {

        // The nearest parent that is not an implicit wrapper of the call result.
        DynTypedNode getWrittenParent(DynTypedNode node, ASTContext& context) {
            while (true) {
                const auto parents = context.getParents(node);
                if (parents.empty()) {
                    return {};
                }
                const DynTypedNode parent = parents[0];
                const auto* expression_ptr = parent.get<Expr>();
                if (expression_ptr && (isa<ExprWithCleanups, MaterializeTemporaryExpr, CXXBindTemporaryExpr, ImplicitCastExpr, ParenExpr>(
                                           expression_ptr) ||
                                       (isa<CXXConstructExpr>(expression_ptr) && cast<CXXConstructExpr>(expression_ptr)->getNumArgs() == 1))) {
                    node = parent;
                    continue;
                }
                return parent;
            }
        }

        bool isVoidCast(const DynTypedNode& node) {
            const auto* cast_ptr = node.get<ExplicitCastExpr>();
            return cast_ptr && cast_ptr->getType()->isVoidType();
        }

        // How a variable is used after its declaration in the enclosing body.
        class VariableUses: public RecursiveASTVisitor<VariableUses> {
        public:
            VariableUses(const VarDecl& variable, ASTContext& context, StringRef required_member)
                : variable_(variable)
                , context_(context)
                , requiredMember_(required_member)
            {
            }

            bool VisitDeclRefExpr(DeclRefExpr* reference_ptr) {
                if (reference_ptr->getDecl() != &variable_) {
                    return true;
                }
                used_ = true;
                const DynTypedNode parent = getWrittenParent(DynTypedNode::create(*reference_ptr), context_);
                const auto* member_ptr = parent.get<MemberExpr>();
                if (!member_ptr) {
                    handled_ = true; // passed on, moved, returned or iterated over
                } else if (requiredMember_.empty() || member_ptr->getMemberDecl()->getName() == requiredMember_) {
                    handled_ = true;
                }
                return !handled_;
            }

            bool IsUsed() const {
                return used_;
            }

            bool IsHandled() const {
                return handled_;
            }

        private:
            const VarDecl& variable_;
            ASTContext& context_;
            StringRef requiredMember_;
            bool used_ = false;
            bool handled_ = false;
        };

        const Stmt* getEnclosingBody(DynTypedNode node, ASTContext& context) {
            while (true) {
                const auto parents = context.getParents(node);
                if (parents.empty()) {
                    return nullptr;
                }
                node = parents[0];
                if (const auto* lambda_ptr = node.get<LambdaExpr>()) {
                    return lambda_ptr->getBody();
                }
                if (const auto* function_ptr = node.get<FunctionDecl>()) {
                    return function_ptr->getBody();
                }
            }
        }

    } // namespace

    std::optional<std::string> findUnhandledResult(
        const CallExpr& call, ASTContext& context, StringRef required_member) {
        const DynTypedNode parent = getWrittenParent(DynTypedNode::create(call), context);
        if (parent.get<CompoundStmt>() || isVoidCast(parent)) {
            return std::string{"the result is discarded"};
        }
        if (const auto* member_ptr = parent.get<MemberExpr>()) {
            if (!required_member.empty() && member_ptr->getMemberDecl()->getName() != required_member) {
                return "the result is used without '" + required_member.str() + "'";
            }
            return std::nullopt;
        }
        const auto* variable_ptr = parent.get<VarDecl>();
        if (!variable_ptr) {
            return std::nullopt; // passed on or returned
        }
        const Stmt* body_ptr = getEnclosingBody(parent, context);
        if (!body_ptr) {
            return std::nullopt;
        }
        VariableUses uses(*variable_ptr, context, required_member);
        uses.TraverseStmt(const_cast<Stmt*>(body_ptr));
        if (!uses.IsUsed()) {
            return "variable '" + variable_ptr->getName().str() + "' with the result is never used";
        }
        if (!uses.IsHandled()) {
            return "variable '" + variable_ptr->getName().str() + "' is used without '" + required_member.str() + "'";
        }
        return std::nullopt;
    }

} // namespace clang::tidy::eats

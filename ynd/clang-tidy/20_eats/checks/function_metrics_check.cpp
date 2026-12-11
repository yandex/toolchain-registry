#include "function_metrics_check.h"

#include <clang/AST/RecursiveASTVisitor.h>
#include <clang/AST/StmtCXX.h>
#include <clang/ASTMatchers/ASTMatchFinder.h>

using namespace clang::ast_matchers;

namespace clang::tidy::eats {
    namespace {

        // A statement written by hand, including a macro argument, but not one a macro body produced.
        bool isWrittenByHand(SourceLocation location, const SourceManager& source_manager) {
            return location.isValid() && (!location.isMacroID() || source_manager.isMacroArgExpansion(location));
        }

        class ComplexityCounter: public RecursiveASTVisitor<ComplexityCounter> {
        public:
            explicit ComplexityCounter(const SourceManager& source_manager)
                : sourceManager_(source_manager)
            {
            }

            // A lambda and a local class are measured on their own.
            bool TraverseLambdaExpr(LambdaExpr*) {
                return true;
            }

            bool TraverseCXXRecordDecl(CXXRecordDecl*) {
                return true;
            }

            bool VisitIfStmt(IfStmt* statement_ptr) {
                return add(statement_ptr->getIfLoc());
            }

            bool VisitForStmt(ForStmt* statement_ptr) {
                return add(statement_ptr->getForLoc());
            }

            bool VisitCXXForRangeStmt(CXXForRangeStmt* statement_ptr) {
                return add(statement_ptr->getForLoc());
            }

            bool VisitWhileStmt(WhileStmt* statement_ptr) {
                return add(statement_ptr->getWhileLoc());
            }

            bool VisitDoStmt(DoStmt* statement_ptr) {
                return add(statement_ptr->getDoLoc());
            }

            bool VisitSwitchStmt(SwitchStmt* statement_ptr) {
                return add(statement_ptr->getSwitchLoc());
            }

            bool VisitBinaryOperator(BinaryOperator* operator_ptr) {
                return operator_ptr->isLogicalOp() ? add(operator_ptr->getOperatorLoc()) : true;
            }

            unsigned GetComplexity() const {
                return complexity_;
            }

        private:
            bool add(SourceLocation location) {
                if (isWrittenByHand(location, sourceManager_)) {
                    ++complexity_;
                }
                return true;
            }

            const SourceManager& sourceManager_;
            unsigned complexity_ = 1;
        };

        bool isNestingStatement(const Stmt& statement) {
            return isa<IfStmt, ForStmt, CXXForRangeStmt, WhileStmt, DoStmt, SwitchStmt, CXXTryStmt>(statement);
        }

    } // namespace

    void FunctionMetricsCheck::registerMatchers(MatchFinder* finder_ptr) {
        finder_ptr->addMatcher(
            functionDecl(
                isDefinition(),
                hasBody(stmt()),
                unless(isImplicit()),
                unless(isInstantiated()),
                unless(cxxMethodDecl(ofClass(cxxRecordDecl(isLambda())))))
                .bind("function"),
            this);
        finder_ptr->addMatcher(lambdaExpr().bind("lambda"), this);
    }

    void FunctionMetricsCheck::check(const MatchFinder::MatchResult& result) {
        const SourceManager& source_manager = *result.SourceManager;
        if (const auto* function_ptr = result.Nodes.getNodeAs<FunctionDecl>("function")) {
            const Stmt* body_ptr = function_ptr->getBody();
            if (!body_ptr || !isWrittenByHand(body_ptr->getBeginLoc(), source_manager)) {
                return;
            }
            // TEST() and similar macros declare the function: report on the macro use.
            const SourceLocation location = function_ptr->getLocation();
            checkBody(*body_ptr, function_ptr, location.isMacroID() ? body_ptr->getBeginLoc() : location, source_manager);
        }
        if (const auto* lambda_ptr = result.Nodes.getNodeAs<LambdaExpr>("lambda")) {
            const Stmt* body_ptr = lambda_ptr->getBody();
            if (body_ptr && isWrittenByHand(lambda_ptr->getBeginLoc(), source_manager)) {
                checkBody(*body_ptr, nullptr, lambda_ptr->getBeginLoc(), source_manager);
            }
        }
    }

    void CyclomaticComplexityCheck::storeOptions(ClangTidyOptions::OptionMap& options) {
        Options.store(options, "MaxComplexity", maxComplexity_);
    }

    void CyclomaticComplexityCheck::checkBody(
        const Stmt& body, const NamedDecl* function_ptr, SourceLocation location, const SourceManager& source_manager) {
        ComplexityCounter counter(source_manager);
        counter.TraverseStmt(const_cast<Stmt*>(&body));
        if (counter.GetComplexity() <= maxComplexity_) {
            return;
        }
        if (function_ptr) {
            diag(location, "function %0 has cyclomatic complexity of %1 (maximum %2); split it or extract predicates")
                << function_ptr << counter.GetComplexity() << maxComplexity_;
        } else {
            diag(location, "lambda has cyclomatic complexity of %0 (maximum %1); split it or extract predicates")
                << counter.GetComplexity() << maxComplexity_;
        }
    }

    void NestingDepthCheck::storeOptions(ClangTidyOptions::OptionMap& options) {
        Options.store(options, "MaxDepth", maxDepth_);
    }

    void NestingDepthCheck::checkBody(
        const Stmt& body, const NamedDecl*, SourceLocation, const SourceManager& source_manager) {
        walk(&body, 0, source_manager);
    }

    // Reports the outermost statement that goes deeper than allowed; statements inside it are not reported again.
    void NestingDepthCheck::walk(const Stmt* statement_ptr, unsigned depth, const SourceManager& source_manager) {
        if (!statement_ptr || isa<LambdaExpr>(statement_ptr)) {
            return;
        }
        unsigned level = depth;
        if (isNestingStatement(*statement_ptr) && isWrittenByHand(statement_ptr->getBeginLoc(), source_manager)) {
            level = depth + 1;
            if (level > maxDepth_) {
                diag(statement_ptr->getBeginLoc(), "nesting depth of %0 exceeds the maximum of %1; return early or "
                                                   "extract a function")
                    << level << maxDepth_;
                return;
            }
        }
        if (const auto* if_ptr = dyn_cast<IfStmt>(statement_ptr)) {
            walk(if_ptr->getInit(), level, source_manager);
            walk(if_ptr->getCond(), level, source_manager);
            walk(if_ptr->getThen(), level, source_manager);
            // `else if` is a sibling branch, not a deeper level.
            walk(if_ptr->getElse(), isa_and_nonnull<IfStmt>(if_ptr->getElse()) ? depth : level, source_manager);
            return;
        }
        for (const Stmt* child_ptr : statement_ptr->children()) {
            walk(child_ptr, level, source_manager);
        }
    }

} // namespace clang::tidy::eats

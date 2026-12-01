#include "userver_checks.h"

#include "result_usage.h"

#include <clang/AST/RecursiveASTVisitor.h>
#include <clang/AST/StmtCXX.h>
#include <clang/ASTMatchers/ASTMatchFinder.h>

using namespace clang::ast_matchers;

namespace clang::tidy::eats {
    namespace {

        // `throw;`, std::rethrow_exception() or std::current_exception(): the exception goes on, now or later.
        class RethrowFinder: public RecursiveASTVisitor<RethrowFinder> {
        public:
            bool TraverseLambdaExpr(LambdaExpr*) {
                return true;
            }

            bool VisitCXXThrowExpr(CXXThrowExpr* throw_ptr) {
                if (!throw_ptr->getSubExpr()) {
                    found_ = true;
                }
                return !found_;
            }

            bool VisitCallExpr(CallExpr* call_ptr) {
                const auto* function_ptr = call_ptr->getDirectCallee();
                if (function_ptr && function_ptr->isInStdNamespace() && (function_ptr->getName() == "rethrow_exception" || function_ptr->getName() == "current_exception")) {
                    found_ = true;
                }
                return !found_;
            }

            bool IsFound() const {
                return found_;
            }

        private:
            bool found_ = false;
        };

        // A function, not a global: matcher globals of the library may be not initialized yet.
        auto task() {
            return cxxRecordDecl(hasName("engine::Task"));
        }

        auto isTaskWithResult() {
            return hasType(hasUnqualifiedDesugaredType(
                recordType(hasDeclaration(classTemplateSpecializationDecl(hasName("engine::TaskWithResult"))))));
        }

        auto returnsRecord(StringRef name) {
            return returns(hasUnqualifiedDesugaredType(recordType(hasDeclaration(cxxRecordDecl(hasName(name))))));
        }

    } // namespace

    void DontSwallowExceptionsCheck::registerMatchers(MatchFinder* finder_ptr) {
        // A handler of a constructor or destructor function-try-block rethrows on reaching its end.
        const auto structor_function_try_block =
            cxxTryStmt(hasParent(functionDecl(anyOf(cxxConstructorDecl(), cxxDestructorDecl()))));
        finder_ptr->addMatcher(
            cxxCatchStmt(
                isCatchAll(),
                has(compoundStmt(unless(statementCountIs(0))).bind("handler")),
                unless(hasParent(structor_function_try_block)))
                .bind("catch"),
            this);
    }

    void DontSwallowExceptionsCheck::check(const MatchFinder::MatchResult& result) {
        const auto* catch_ptr = result.Nodes.getNodeAs<CXXCatchStmt>("catch");
        const auto* handler_ptr = result.Nodes.getNodeAs<CompoundStmt>("handler");
        if (catch_ptr->getCatchLoc().isMacroID()) {
            return;
        }
        RethrowFinder finder;
        finder.TraverseStmt(const_cast<CompoundStmt*>(handler_ptr));
        if (!finder.IsFound()) {
            diag(catch_ptr->getCatchLoc(), "'catch (...)' without 'throw;' swallows userver exceptions that control "
                                           "coroutines; catch a specific type or rethrow");
        }
    }

    void KeepTaskWithResultCheck::registerMatchers(MatchFinder* finder_ptr) {
        finder_ptr->addMatcher(
            cxxConstructExpr(
                hasDeclaration(cxxConstructorDecl(ofClass(task()))),
                argumentCountIs(1),
                hasArgument(0, ignoringImplicit(expr(isTaskWithResult()))),
                unless(isInTemplateInstantiation()))
                .bind("conversion"),
            this);
        finder_ptr->addMatcher(
            cxxOperatorCallExpr(
                hasOverloadedOperatorName("="),
                hasArgument(0, expr(hasType(task()))),
                hasArgument(1, ignoringImplicit(expr(isTaskWithResult()))),
                unless(isInTemplateInstantiation()))
                .bind("conversion"),
            this);
        finder_ptr->addMatcher(
            cxxMemberCallExpr(
                callee(cxxMethodDecl(
                    hasAnyName("push_back", "emplace_back", "push_front", "emplace_front", "insert", "emplace"))),
                thisPointerType(classTemplateSpecializationDecl(hasTemplateArgument(0, refersToType(hasDeclaration(task()))))),
                hasAnyArgument(ignoringImplicit(expr(isTaskWithResult()))),
                unless(isInTemplateInstantiation()))
                .bind("conversion"),
            this);
    }

    void KeepTaskWithResultCheck::check(const MatchFinder::MatchResult& result) {
        const auto* conversion_ptr = result.Nodes.getNodeAs<Expr>("conversion");
        if (conversion_ptr->getExprLoc().isMacroID()) {
            return;
        }
        diag(conversion_ptr->getExprLoc(), "engine::TaskWithResult is converted to engine::Task, which has no Get(): "
                                           "the exception of the task is lost; keep engine::TaskWithResult<T>");
    }

    void StqBatchResultCheck::registerMatchers(MatchFinder* finder_ptr) {
        finder_ptr->addMatcher(
            cxxMemberCallExpr(
                callee(cxxMethodDecl(
                    hasAnyName("PutTasks", "CallMany"),
                    ofClass(cxxRecordDecl(matchesName("(^|::)stq::"))),
                    unless(returns(voidType())))),
                unless(isInTemplateInstantiation()))
                .bind("call"),
            this);
    }

    void StqBatchResultCheck::check(const MatchFinder::MatchResult& result) {
        const auto* call_ptr = result.Nodes.getNodeAs<CXXMemberCallExpr>("call");
        if (call_ptr->getExprLoc().isMacroID()) {
            return;
        }
        const StringRef method = call_ptr->getMethodDecl()->getName();
        if (const auto problem = findUnhandledResult(*call_ptr, *result.Context, method == "CallMany" ? "failed" : "")) {
            diag(call_ptr->getExprLoc(), "errors of %0() are not checked: %1")
                << method << *problem;
        }
    }

    void LogbrokerPublishResultCheck::registerMatchers(MatchFinder* finder_ptr) {
        const auto commit_future = "::logbroker_producer::CommitFuture";
        finder_ptr->addMatcher(
            callExpr(
                callee(functionDecl(
                    matchesName("Publish[A-Za-z]*$"),
                    anyOf(
                        returnsRecord(commit_future),
                        returns(hasUnqualifiedDesugaredType(recordType(hasDeclaration(classTemplateSpecializationDecl(
                            hasName("::std::vector"),
                            hasTemplateArgument(0, refersToType(hasDeclaration(cxxRecordDecl(hasName(commit_future))))))))))))),
                unless(isInTemplateInstantiation()))
                .bind("call"),
            this);
    }

    void LogbrokerPublishResultCheck::check(const MatchFinder::MatchResult& result) {
        const auto* call_ptr = result.Nodes.getNodeAs<CallExpr>("call");
        if (call_ptr->getExprLoc().isMacroID()) {
            return;
        }
        const bool batch = !call_ptr->getType()->getAsCXXRecordDecl() || call_ptr->getType()->getAsCXXRecordDecl()->getName() != "CommitFuture";
        if (const auto problem = findUnhandledResult(*call_ptr, *result.Context, batch ? "" : "Get")) {
            diag(call_ptr->getExprLoc(), "the publication result is not waited with CommitFuture::Get(): %0")
                << *problem;
        }
    }

    void YtClientFromYtLibCheck::registerMatchers(MatchFinder* finder_ptr) {
        const auto connection = cxxRecordDecl(hasName("::ytlib::Connection"));
        finder_ptr->addMatcher(
            cxxConstructExpr(
                hasDeclaration(cxxConstructorDecl(ofClass(connection), unless(isCopyConstructor()), unless(isMoveConstructor()))),
                unless(isInTemplateInstantiation()))
                .bind("connection"),
            this);
        finder_ptr->addMatcher(
            callExpr(
                callee(functionDecl(anyOf(
                    cxxMethodDecl(hasAnyName("CreateClient", "CreateRawClient"), ofClass(connection)),
                    hasName("::NYT::CreateClient")))),
                unless(isInTemplateInstantiation()))
                .bind("client"),
            this);
    }

    void YtClientFromYtLibCheck::check(const MatchFinder::MatchResult& result) {
        const Expr* expression_ptr = result.Nodes.getNodeAs<Expr>("connection");
        if (!expression_ptr) {
            expression_ptr = result.Nodes.getNodeAs<Expr>("client");
        }
        if (expression_ptr->getExprLoc().isMacroID()) {
            return;
        }
        diag(expression_ptr->getExprLoc(), "low-level YT client; get the client from "
                                           "ytlib::component::YtLib::GetYtClient()");
    }

} // namespace clang::tidy::eats

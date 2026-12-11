#include "default_lambda_capture_check.h"

#include <clang/ASTMatchers/ASTMatchFinder.h>

using namespace clang::ast_matchers;

namespace clang::tidy::eats {

    namespace {

        AST_MATCHER(LambdaExpr, hasCopyCaptureDefault) {
            return Node.getCaptureDefault() == LCD_ByCopy;
        }

    } // namespace

    void DefaultLambdaCaptureCheck::registerMatchers(MatchFinder* finder) {
        finder->addMatcher(lambdaExpr(hasCopyCaptureDefault()).bind("lambda"), this);
    }

    void DefaultLambdaCaptureCheck::check(const MatchFinder::MatchResult& result) {
        const auto* lambda = result.Nodes.getNodeAs<LambdaExpr>("lambda");
        diag(lambda->getCaptureDefaultLoc(), "default capture '[=]'; list the captured entities explicitly");
    }

} // namespace clang::tidy::eats

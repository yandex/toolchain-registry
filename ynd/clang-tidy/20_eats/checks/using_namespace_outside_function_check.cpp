#include "using_namespace_outside_function_check.h"

#include <clang/AST/Decl.h>
#include <clang/ASTMatchers/ASTMatchFinder.h>
#include <clang/Basic/SourceManager.h>

using namespace clang::ast_matchers;

namespace clang::tidy::eats {

    namespace {

        bool IsStandardLiteralNamespace(const NamespaceDecl* ns) {
            const auto name = ns->getName();
            if (name != "literals" && name != "string_literals" && name != "string_view_literals" &&
                name != "chrono_literals" && name != "complex_literals") {
                return false;
            }
            const auto* parent = dyn_cast<NamespaceDecl>(ns->getParent());
            while (parent && parent->isInline()) {
                parent = dyn_cast<NamespaceDecl>(parent->getParent());
            }
            return parent && parent->isStdNamespace();
        }

    } // namespace

    void UsingNamespaceOutsideFunctionCheck::registerMatchers(MatchFinder* finder) {
        finder->addMatcher(usingDirectiveDecl().bind("directive"), this);
    }

    void UsingNamespaceOutsideFunctionCheck::check(const MatchFinder::MatchResult& result) {
        const auto* directive = result.Nodes.getNodeAs<UsingDirectiveDecl>("directive");
        const auto location = result.SourceManager->getExpansionLoc(directive->getUsingLoc());
        if (!utils::isPresumedLocInHeaderFile(location, *result.SourceManager, headerFileExtensions_) ||
            IsStandardLiteralNamespace(directive->getNominatedNamespace())) {
            return;
        }
        diag(directive->getUsingLoc(), "'using namespace' in a header file; use using-declarations instead");
    }

} // namespace clang::tidy::eats

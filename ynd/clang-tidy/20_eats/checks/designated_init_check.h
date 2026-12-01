#pragma once

#include "bridge_header.h"

#include <llvm/ADT/DenseSet.h>

namespace clang::tidy::eats {

    // An aggregate is filled with designated initializers at declaration:
    // - a braced list without designators of an aggregate with two or more fields;
    // - a field assigned right after the declaration of a local aggregate built in place.
    // modernize-use-designated-initializers is not used: it misses lists whose type is spelled
    // through an alias (push_back({...}) with value_type) and does not see assignments.
    class DesignatedInitCheck: public ClangTidyCheck {
    public:
        DesignatedInitCheck(StringRef name, ClangTidyContext* context_ptr)
            : ClangTidyCheck(name, context_ptr)
        {
        }

        bool isLanguageVersionSupported(const LangOptions& lang_options) const override {
            return lang_options.CPlusPlus20;
        }

        std::optional<TraversalKind> getCheckTraversalKind() const override {
            return TK_IgnoreUnlessSpelledInSource;
        }

        void registerMatchers(ast_matchers::MatchFinder* finder_ptr) override;
        void check(const ast_matchers::MatchFinder::MatchResult& result) override;

    private:
        void checkInitList(const InitListExpr& list, const ast_matchers::MatchFinder::MatchResult& result);
        void checkAssignedFields(const CompoundStmt& block, const ast_matchers::MatchFinder::MatchResult& result);

        llvm::DenseSet<const InitListExpr*> checkedLists_;
    };

} // namespace clang::tidy::eats

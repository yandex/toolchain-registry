#pragma once

#include "bridge_header.h"

namespace clang::tidy::eats {

    // Fields and aggregates are initialized with braces, so narrowing becomes a compile error:
    // - a default member initializer written as `= value`;
    // - an aggregate initialized with parentheses: `Point p(1, 2)`, `Point(1, 2)`, `Point()`.
    // Constructor initializer lists are not checked: the rule does not cover them, and braces change
    // the meaning for types with an initializer_list constructor.
    class BraceInitCheck: public ClangTidyCheck {
    public:
        BraceInitCheck(StringRef name, ClangTidyContext* context_ptr)
            : ClangTidyCheck(name, context_ptr)
        {
        }

        bool isLanguageVersionSupported(const LangOptions& lang_options) const override {
            return lang_options.CPlusPlus11;
        }

        std::optional<TraversalKind> getCheckTraversalKind() const override {
            return TK_IgnoreUnlessSpelledInSource;
        }

        void registerMatchers(ast_matchers::MatchFinder* finder_ptr) override;
        void check(const ast_matchers::MatchFinder::MatchResult& result) override;

    private:
        void checkField(const FieldDecl& field, const ast_matchers::MatchFinder::MatchResult& result);
        void checkParentheses(
            const Expr& init, SourceRange parentheses, const ast_matchers::MatchFinder::MatchResult& result);
    };

} // namespace clang::tidy::eats

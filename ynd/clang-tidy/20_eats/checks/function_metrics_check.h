#pragma once

#include "bridge_header.h"

namespace clang::tidy::eats {

    // Function bodies and lambda bodies are measured separately: a nested lambda does not add to the
    // enclosing function. Statements that a macro produced (logging, assertions) are not counted,
    // conditions written in macro arguments are.
    class FunctionMetricsCheck: public ClangTidyCheck {
    public:
        FunctionMetricsCheck(StringRef name, ClangTidyContext* context_ptr)
            : ClangTidyCheck(name, context_ptr)
        {
        }

        bool isLanguageVersionSupported(const LangOptions& lang_options) const override {
            return lang_options.CPlusPlus;
        }

        std::optional<TraversalKind> getCheckTraversalKind() const override {
            return TK_IgnoreUnlessSpelledInSource;
        }

        void registerMatchers(ast_matchers::MatchFinder* finder_ptr) override;
        void check(const ast_matchers::MatchFinder::MatchResult& result) override;

    protected:
        virtual void checkBody(
            const Stmt& body, const NamedDecl* function_ptr, SourceLocation location, const SourceManager& source_manager) = 0;
    };

    // Cyclomatic complexity: `if`, loops, `switch`, `&&` and `||` plus one. A `switch` is one branch whatever
    // the number of its cases, so an exhaustive `switch` over an enum does not grow with the enum.
    class CyclomaticComplexityCheck: public FunctionMetricsCheck {
    public:
        CyclomaticComplexityCheck(StringRef name, ClangTidyContext* context_ptr)
            : FunctionMetricsCheck(name, context_ptr)
            , maxComplexity_(Options.get("MaxComplexity", 10U))
        {
        }

        void storeOptions(ClangTidyOptions::OptionMap& options) override;

    protected:
        void checkBody(
            const Stmt& body, const NamedDecl* function_ptr, SourceLocation location, const SourceManager& source_manager) override;

    private:
        const unsigned maxComplexity_;
    };

    // Nesting depth of control statements: `if`, loops, `switch` and `try`. `else if` stays on the level of
    // its `if`.
    class NestingDepthCheck: public FunctionMetricsCheck {
    public:
        NestingDepthCheck(StringRef name, ClangTidyContext* context_ptr)
            : FunctionMetricsCheck(name, context_ptr)
            , maxDepth_(Options.get("MaxDepth", 3U))
        {
        }

        void storeOptions(ClangTidyOptions::OptionMap& options) override;

    protected:
        void checkBody(
            const Stmt& body, const NamedDecl* function_ptr, SourceLocation location, const SourceManager& source_manager) override;

    private:
        void walk(const Stmt* statement_ptr, unsigned depth, const SourceManager& source_manager);

        const unsigned maxDepth_;
    };

} // namespace clang::tidy::eats

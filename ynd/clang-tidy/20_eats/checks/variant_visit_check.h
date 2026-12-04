#pragma once

#include "bridge_header.h"

#include <llvm/Support/Regex.h>

#include <cstddef>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace clang::tidy::eats {

// Reports a function that handles two or more alternatives of the same std::variant through
// std::holds_alternative, std::get_if or std::get instead of std::visit. A check of one
// alternative followed by std::get of the same alternative is allowed.
class VariantVisitCheck : public ClangTidyCheck {
public:
    VariantVisitCheck(StringRef name, ClangTidyContext* context);

    bool isLanguageVersionSupported(const LangOptions& langOpts) const override {
        return langOpts.CPlusPlus;
    }

    std::optional<TraversalKind> getCheckTraversalKind() const override {
        return TK_IgnoreUnlessSpelledInSource;
    }

    void storeOptions(ClangTidyOptions::OptionMap& options) override;
    void registerMatchers(ast_matchers::MatchFinder* finder) override;
    void check(const ast_matchers::MatchFinder::MatchResult& result) override;
    void onEndOfTranslationUnit() override;

private:
    struct Access {
        SourceLocation location;
        std::string alternative;
        bool isCheck;
    };

    const std::string excludedPathRegex_;
    llvm::Regex excludeRegex_;
    const SourceManager* sourceManager_ = nullptr;
    // Accesses grouped by the enclosing function and the variant expression, in first-seen order.
    std::map<std::pair<const FunctionDecl*, std::string>, std::size_t> groupIndex_;
    std::vector<std::vector<Access>> groups_;
};

}  // namespace clang::tidy::eats

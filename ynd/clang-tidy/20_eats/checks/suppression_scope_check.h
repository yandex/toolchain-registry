#pragma once

#include "bridge_header.h"

#include <clang/Lex/Preprocessor.h>

#include <memory>

namespace clang::tidy::eats {

    // A suppression names the check, covers one line and gives a reason:
    // `// NOLINT(EATS_CPP_MEMORY_ORDER): the counter is only for statistics`, or the same with NOLINTNEXTLINE
    // on the line above. Reports a bare directive, a wildcard, NOLINTBEGIN/NOLINTEND and a directive without
    // a reason.
    // A bare or wildcard directive suppresses every warning on its line, this one included, so it is reported
    // on the line above.
    class SuppressionScopeCheck: public ClangTidyCheck {
    public:
        SuppressionScopeCheck(StringRef name, ClangTidyContext* context_ptr);
        ~SuppressionScopeCheck() override;

        bool isLanguageVersionSupported(const LangOptions& lang_options) const override {
            return lang_options.CPlusPlus;
        }

        void registerPPCallbacks(
            const SourceManager& source_manager, Preprocessor* preprocessor_ptr,
            Preprocessor* module_expander_preprocessor_ptr) override;

    private:
        class CommentHandlerImpl;

        std::unique_ptr<CommentHandlerImpl> handler_;
    };

} // namespace clang::tidy::eats

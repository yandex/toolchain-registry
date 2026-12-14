#pragma once

#include "bridge_header.h"

#include <clang/Basic/SourceManager.h>
#include <llvm/Support/Regex.h>

namespace clang::tidy::eats {

    struct FilePathInfo {
        std::string root;
        std::string relative;
        // The root namespace followed by the directories under the source root: service::models.
        std::string expectedNamespace;
        // The directories alone: models. Empty for a file right under the source root.
        std::string rootlessNamespace;

        // The rule recommends the root namespace but allows a service to omit it everywhere. A check cannot tell
        // what the service does, so a file may live in either namespace.
        bool isPathNamespace(StringRef name) const {
            return name == expectedNamespace || (!rootlessNamespace.empty() && name == rootlessNamespace);
        }
    };

    class FilePathCheck: public ClangTidyCheck {
    public:
        FilePathCheck(StringRef name, ClangTidyContext* context_ptr);

        bool isLanguageVersionSupported(const LangOptions& langOpts) const override {
            return langOpts.CPlusPlus;
        }

        void storeOptions(ClangTidyOptions::OptionMap& options) override;
        std::optional<FilePathInfo> filePath(StringRef fileName) const;
        std::optional<FilePathInfo> filePath(const SourceManager& sourceManager, SourceLocation loc) const;

    private:
        const std::string sourceRootRegex_;
        const std::string excludedPathRegex_;
        llvm::Regex rootRegex_;
        llvm::Regex excludeRegex_;
        bool valid_;
    };

    std::string namedNamespace(const DeclContext* context_ptr);

} // namespace clang::tidy::eats

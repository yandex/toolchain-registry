#include "include_style_check.h"

#include <clang/Lex/PPCallbacks.h>
#include <clang/Lex/Preprocessor.h>
#include <llvm/ADT/DenseMap.h>
#include <llvm/ADT/DenseSet.h>
#include <llvm/Support/Path.h>

#include <string>

namespace clang::tidy::eats {
    namespace {

        bool isHeader(StringRef path) {
            const StringRef extension = llvm::sys::path::extension(path);
            return extension == ".h" || extension == ".hpp";
        }

        // The own header of x.cpp and of its test x_test.cpp is x.hpp (or x.h) in the same directory.
        bool isOwnHeader(StringRef source, StringRef target) {
            if (llvm::sys::path::extension(source) != ".cpp" ||
                llvm::sys::path::parent_path(source) != llvm::sys::path::parent_path(target)) {
                return false;
            }
            StringRef sourceStem = llvm::sys::path::stem(source);
            const StringRef targetStem = llvm::sys::path::stem(target);
            return sourceStem == targetStem || (sourceStem.consume_back("_test") && sourceStem == targetStem);
        }

        std::string spelling(StringRef path, bool angled) {
            return angled ? "<" + path.str() + ">" : "\"" + path.str() + "\"";
        }

        class IncludeStyleCallbacks: public PPCallbacks {
        public:
            IncludeStyleCallbacks(IncludeStyleCheck& check, const SourceManager& sourceManager)
                : check_(check)
                , sourceManager_(sourceManager)
            {
            }

            void InclusionDirective(SourceLocation hashLoc, const Token&, StringRef fileName, bool isAngled,
                                    CharSourceRange filenameRange, OptionalFileEntryRef file_opt, StringRef, StringRef,
                                    const Module*, bool, SrcMgr::CharacteristicKind fileType) override {
                const unsigned fileId = sourceManager_.getFileID(hashLoc).getHashValue();
                const bool first = seenFiles_.insert(fileId).second;
                const auto source_opt = check_.filePath(sourceManager_, hashLoc);
                if (!source_opt.has_value() || !file_opt.has_value() || fileType != SrcMgr::C_User ||
                    filenameRange.getBegin().isMacroID()) {
                    return;
                }
                const auto target_opt = check_.filePath((*file_opt).getName());
                if (!target_opt.has_value() || source_opt.value().root != target_opt.value().root) {
                    return;
                }
                const StringRef target(target_opt.value().relative);
                if (!isHeader(target)) {
                    return;
                }
                const StringRef source(source_opt.value().relative);
                if (isOwnHeader(source, target)) {
                    const StringRef basename = llvm::sys::path::filename(target);
                    if (isAngled || (fileName != basename && fileName != target)) {
                        check_.diag(filenameRange.getBegin(),
                                    "include the source file's own header with quotes by its name or "
                                    "source-root-relative path")
                            << FixItHint::CreateReplacement(filenameRange, spelling(basename, false));
                    }
                    if (!first) {
                        check_.diag(hashLoc, "include the source file's own header before other headers");
                    }
                    return;
                }
                // The first project header of a file fixes its delimiters for the rest of the file.
                const bool fileAngled = fileDelimiters_.try_emplace(fileId, isAngled).first->second;
                if (fileName != target) {
                    check_.diag(filenameRange.getBegin(), "include project headers by a source-root-relative path")
                        << FixItHint::CreateReplacement(filenameRange, spelling(target, fileAngled));
                } else if (isAngled != fileAngled) {
                    check_.diag(filenameRange.getBegin(),
                                "include project headers with the same delimiters within a file, "
                                "as the first one: %0")
                        << spelling(target, fileAngled)
                        << FixItHint::CreateReplacement(filenameRange, spelling(target, fileAngled));
                }
            }

        private:
            IncludeStyleCheck& check_;
            const SourceManager& sourceManager_;
            llvm::DenseSet<unsigned> seenFiles_;
            llvm::DenseMap<unsigned, bool> fileDelimiters_;
        };

    } // namespace

    void IncludeStyleCheck::registerPPCallbacks(const SourceManager& sourceManager, Preprocessor* preprocessor_ptr,
                                                Preprocessor*) {
        preprocessor_ptr->addPPCallbacks(std::make_unique<IncludeStyleCallbacks>(*this, sourceManager));
    }

} // namespace clang::tidy::eats

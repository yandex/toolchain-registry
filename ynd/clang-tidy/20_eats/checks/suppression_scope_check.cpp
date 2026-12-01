#include "suppression_scope_check.h"

#include <clang/Basic/SourceManager.h>
#include <clang/Lex/Lexer.h>

#include <cctype>
#include <cstring>
#include <optional>

namespace clang::tidy::eats {
    namespace {

        bool isIdentifierChar(char character) {
            return std::isalnum(static_cast<unsigned char>(character)) || character == '_';
        }

        constexpr StringRef kCheckName = "EATS_COMMON_SUPPRESSION_SCOPE";

        // Whether a directive with this list of checks also suppresses EATS_COMMON_SUPPRESSION_SCOPE.
        bool suppressesThisCheck(StringRef checks) {
            if (checks.empty()) {
                return true;
            }
            SmallVector<StringRef> items;
            checks.split(items, ',');
            return llvm::any_of(items, [](StringRef item) {
                item = item.trim();
                if (item.consume_back("*")) {
                    return kCheckName.starts_with(item);
                }
                return item == kCheckName;
            });
        }

        // Text after the directive that is not a reason: spaces, separators and the end of a block comment.
        bool isReason(StringRef text) {
            text = text.trim();
            if (text.consume_back("*/")) {
                text = text.rtrim();
            }
            text = text.ltrim(" \t:-—–");
            return !text.empty();
        }

    } // namespace

    class SuppressionScopeCheck::CommentHandlerImpl: public CommentHandler {
    public:
        explicit CommentHandlerImpl(SuppressionScopeCheck& check)
            : check_(check)
        {
        }

        bool HandleComment(Preprocessor& preprocessor, SourceRange range) override {
            const SourceManager& source_manager = preprocessor.getSourceManager();
            sourceManager_ = &source_manager;
            if (source_manager.isInSystemHeader(range.getBegin())) {
                return false;
            }
            const StringRef comment = Lexer::getSourceText(
                CharSourceRange::getCharRange(range), source_manager, preprocessor.getLangOpts());
            std::size_t line_offset = 0;
            while (line_offset < comment.size()) {
                const std::size_t line_end = std::min(comment.find('\n', line_offset), comment.size());
                checkLine(range.getBegin(), comment, line_offset, line_end);
                line_offset = line_end + 1;
            }
            return false;
        }

    private:
        void checkLine(SourceLocation comment_start, StringRef comment, std::size_t line_offset, std::size_t line_end) {
            const StringRef line = comment.slice(line_offset, line_end);
            std::size_t position = line.find("NOLINT");
            while (position != StringRef::npos && position > 0 && isIdentifierChar(line[position - 1])) {
                position = line.find("NOLINT", position + 1);
            }
            if (position == StringRef::npos) {
                return;
            }
            StringRef rest = line.substr(position + std::strlen("NOLINT"));
            StringRef kind;
            for (const StringRef suffix : {"NEXTLINE", "BEGIN", "END"}) {
                if (rest.starts_with(suffix)) {
                    kind = suffix;
                    rest = rest.drop_front(suffix.size());
                    break;
                }
            }
            if (!rest.empty() && isIdentifierChar(rest.front())) {
                return; // not a directive, for example NOLINTED
            }
            const SourceLocation location = comment_start.getLocWithOffset(line_offset + position);

            std::optional<StringRef> checks;
            if (rest.consume_front("(")) {
                const std::size_t close = rest.find(')');
                if (close == StringRef::npos) {
                    return;
                }
                checks = rest.take_front(close).trim();
                rest = rest.drop_front(close + 1);
            }
            const bool suppresses_itself = !checks || suppressesThisCheck(*checks);

            if (kind == "END") {
                return; // reported at NOLINTBEGIN
            }
            if (kind == "BEGIN") {
                report(location, "NOLINTBEGIN suppresses a whole block; put NOLINT(<check>) at the end of each line",
                       suppresses_itself);
                return;
            }
            if (!checks || checks->empty()) {
                report(location, "bare NOLINT suppresses every check; name the check: NOLINT(<check>): <reason>",
                       kind.empty() && suppresses_itself);
                return;
            }
            if (checks->contains('*')) {
                report(location, "NOLINT with a wildcard suppresses a group of checks; name each check",
                       kind.empty() && suppresses_itself);
                return;
            }
            if (kind == "NEXTLINE") {
                report(location, "put NOLINT(<check>) at the end of the offending line instead of NOLINTNEXTLINE",
                       false);
                return;
            }
            if (!isReason(rest)) {
                report(location, "NOLINT has no reason; explain after the directive why the code cannot be fixed here",
                       false);
            }
        }

        // A directive that suppresses every check also suppresses this warning on its line, so the warning goes
        // to the line above, outside of a NOLINTBEGIN block too. An error would get through, but clang-tidy reports
        // the unit as having compiler errors, and the runs drop all its findings.
        void report(SourceLocation location, StringRef message, bool suppresses_itself) {
            if (!suppresses_itself) {
                check_.diag(location, message);
                return;
            }
            const auto [file, offset] = sourceManager_->getDecomposedLoc(location);
            const unsigned line = sourceManager_->getLineNumber(file, offset);
            const bool above = line > 1;
            check_.diag(sourceManager_->translateLineCol(file, above ? line - 1 : line + 1, 1),
                        "%0 %1 line: it suppresses every check, this one included")
                << message << (above ? "on the next" : "on the previous");
        }

        SuppressionScopeCheck& check_;
        const SourceManager* sourceManager_ = nullptr;
    };

    SuppressionScopeCheck::SuppressionScopeCheck(StringRef name, ClangTidyContext* context_ptr)
        : ClangTidyCheck(name, context_ptr)
        , handler_(std::make_unique<CommentHandlerImpl>(*this))
    {
    }

    SuppressionScopeCheck::~SuppressionScopeCheck() = default;

    void SuppressionScopeCheck::registerPPCallbacks(const SourceManager&, Preprocessor* preprocessor_ptr, Preprocessor*) {
        preprocessor_ptr->addCommentHandler(handler_.get());
    }

} // namespace clang::tidy::eats

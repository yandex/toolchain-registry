#include "SdcNestedCommentsCheck.h"
#include "SdcPreprocessorFileCollector.h"

namespace clang::tidy::sdc {
namespace {
class CommentCallbacks final : public PreprocessorFileCollector {
  public:
    CommentCallbacks(SdcNestedCommentsCheck &Check, Preprocessor &PP)
        : PreprocessorFileCollector(PP), Check(Check)
    {}
    void EndOfMainFile() override {
        for (auto File : Files) {
            const auto Start = SM.getLocForStartOfFile(File);
            bool Invalid = false;
            const auto Text = SM.getBufferData(File, &Invalid);
            if (Invalid)
                continue;
            Lexer Lex(Start, PP.getLangOpts(), Text.begin(), Text.begin(), Text.end());
            Lex.SetCommentRetentionState(true);
            Token T;
            do {
                Lex.LexFromRawLexer(T);
                if (!T.is(tok::comment))
                    continue;
                const auto Spelling = Lexer::getSpelling(T, SM, PP.getLangOpts());
                StringRef Comment(Spelling);
                if (!Comment.consume_front("/*"))
                    continue;
                Comment.consume_back("*/");
                for (auto I = Comment.find("/*"); I != StringRef::npos; I = Comment.find("/*", I + 2)) {
                    const auto Loc =
                        Lexer::AdvanceToTokenCharacter(T.getLocation(), I + 2, SM, PP.getLangOpts());
                    Check.diag(Loc, "block comment contains a nested comment opener");
                }
            } while (!T.is(tok::eof));
        }
    }

  private:
    SdcNestedCommentsCheck &Check;
};
} // namespace
void SdcNestedCommentsCheck::registerPPCallbacks(const SourceManager &, Preprocessor *PP, Preprocessor *) {
    PP->addPPCallbacks(std::make_unique<CommentCallbacks>(*this, *PP));
}
} // namespace clang::tidy::sdc

#include "SdcPolicyDiagnostic.h"
#include "SdcNoAsmCheck.h"
#include "SdcCodeSelection.h"

#include "clang/ASTMatchers/ASTMatchFinder.h"
#include "clang/Lex/Lexer.h"

using namespace clang::ast_matchers;

namespace clang {
namespace tidy {
namespace sdc {

SdcNoAsmCheck::SdcNoAsmCheck(StringRef Name, ClangTidyContext* Context)
    : SdcPolicyCheck(Name, Context) {}

void SdcNoAsmCheck::registerMatchers(MatchFinder* Finder) {
    Finder->addMatcher(
        asmStmt(unless(isExpansionInSystemHeader())).bind("asm"),
        this);
}

void SdcNoAsmCheck::check(const MatchFinder::MatchResult& Result) {
    const auto* Asm = Result.Nodes.getNodeAs<GCCAsmStmt>("asm");
    // Rule 10.4.1 covers the standard asm declaration. Extended assembly
    // syntax is a language extension covered by Rule 4.1.1.
    if (!Asm || !Asm->isSimple() || Asm->isVolatile())
        return;
    const auto& SM = *Result.SourceManager;
    Token Keyword;
    if (Lexer::getRawToken(SM.getSpellingLoc(Asm->getAsmLoc()), Keyword, SM,
                           Result.Context->getLangOpts()) ||
        Lexer::getSpelling(Keyword, SM, Result.Context->getLangOpts()) != "asm")
        return;
    if (!isInAnalyzedCode(*Asm, Asm->getAsmLoc(), *Result.Context))
        return;

    for (const Decl* Instance :
         AnalysisInstances.claim(*Asm, Asm->getAsmLoc(), *Result.Context)) {

        diagnoseAnalysisInstance(*this, Instance, *Result.Context, Asm->getAsmLoc(),
             "use of 'asm' is prohibited; use compiler intrinsics instead if "
             "low-level hardware access is required");
    }
}

} // namespace sdc
} // namespace tidy
} // namespace clang

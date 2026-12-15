#include "SdcZeroWidthIdentifierCheck.h"
#include "SdcIdentifierSpelling.h"
#include "clang/ASTMatchers/ASTMatchFinder.h"
#include "llvm/ADT/StringExtras.h"
#include "llvm/Support/ConvertUTF.h"

using namespace clang::ast_matchers;
namespace clang::tidy::sdc {
void SdcZeroWidthIdentifierCheck::inspect(StringRef Name, SourceLocation Loc) {
    // These are the invisible code points accepted by Clang's extended
    // identifier lexer. IdentifierInfo also decodes universal character names.
    if (llvm::isASCII(Name))
        return;
    const auto *Byte = reinterpret_cast<const llvm::UTF8 *>(Name.begin());
    const auto *End = Byte + Name.size();
    while (Byte != End) {
        llvm::UTF32 Code;
        if (llvm::convertUTF8Sequence(&Byte, End, &Code, llvm::strictConversion) != llvm::conversionOK)
            return;
        if (Code == 0xad || (Code >= 0x200b && Code <= 0x200d) || (Code >= 0x2060 && Code <= 0x2064) ||
            Code == 0xfeff) {
            diag(Loc, "identifier contains an invisible Unicode character");
            return;
        }
    }
}
void SdcZeroWidthIdentifierCheck::registerMatchers(MatchFinder *Finder) {
    Finder->addMatcher(namedDecl(unless(isImplicit())).bind("decl"), this);
}
void SdcZeroWidthIdentifierCheck::check(const MatchFinder::MatchResult &Result) {
    const auto *D = Result.Nodes.getNodeAs<NamedDecl>("decl");
    if (D->getIdentifier() && !llvm::isASCII(D->getName()) &&
        !isTemplateSpecialization(D) && isWrittenInAnalyzedSource(D->getLocation(), *Result.SourceManager))
        inspect(D->getName(), D->getLocation());
}
void SdcZeroWidthIdentifierCheck::registerPPCallbacks(const SourceManager &, Preprocessor *PP,
                                                      Preprocessor *) {
    PP->addPPCallbacks(std::make_unique<MacroIdentifierCallbacks<SdcZeroWidthIdentifierCheck>>(
        *this, PP->getSourceManager()));
}
} // namespace clang::tidy::sdc

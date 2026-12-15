#include "SdcExpansionToDefinedCheck.h"
#include "SdcCodeSelection.h"
#include "clang/Lex/Preprocessor.h"

namespace clang::tidy::sdc {
namespace {
class DefinedCallbacks final : public PPCallbacks {
  public:
    DefinedCallbacks(SdcExpansionToDefinedCheck &Check, SourceManager &SM)
        : Check(Check), SM(SM)
    {}
    void Defined(const Token &, const MacroDefinition &, SourceRange Range) override {
        const auto Loc = Range.getBegin();
        if (Loc.isMacroID() && isWrittenInAnalyzedSource(Loc, SM))
            Check.diag(SM.getExpansionLoc(Loc), "macro expansion produces the defined operator");
    }

  private:
    SdcExpansionToDefinedCheck &Check;
    SourceManager &SM;
};
} // namespace
void SdcExpansionToDefinedCheck::registerPPCallbacks(const SourceManager &, Preprocessor *PP,
                                                     Preprocessor *) {
    PP->addPPCallbacks(std::make_unique<DefinedCallbacks>(*this, PP->getSourceManager()));
}
} // namespace clang::tidy::sdc

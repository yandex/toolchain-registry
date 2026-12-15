#pragma once

#include "SdcCodeSelection.h"
#include "bridge_header.h"
#include "clang/AST/DeclTemplate.h"
#include "clang/Lex/Preprocessor.h"

namespace clang::tidy::sdc {
// Template specializations (explicit or partial) are exempt per the rule's
// closing note: they do not introduce new identifiers.
inline bool isTemplateSpecialization(const NamedDecl* ND) {
    if (llvm::isa<ClassTemplateSpecializationDecl>(ND)) {
        return true;
    }
    if (llvm::isa<VarTemplateSpecializationDecl>(ND)) {
        return true;
    }
    if (const auto* FD = llvm::dyn_cast<FunctionDecl>(ND)) {
        switch (FD->getTemplateSpecializationKind()) {
            case TSK_ExplicitSpecialization:
            case TSK_ImplicitInstantiation:
            case TSK_ExplicitInstantiationDeclaration:
            case TSK_ExplicitInstantiationDefinition:
                return true;
            case TSK_Undeclared:
                return false;
        }
    }
    return false;
}

// Macro definitions introduce identifiers without producing an AST declaration.
template <class CheckT> class MacroIdentifierCallbacks final : public PPCallbacks {
  public:
    MacroIdentifierCallbacks(CheckT &Check, SourceManager &SM)
        : Check(Check), SM(SM)
    {}
    void MacroDefined(const Token &Name, const MacroDirective *) override {
        const auto Loc = Name.getLocation();
        if (SM.getFileEntryRefForID(SM.getFileID(Loc)) && isWrittenInAnalyzedSource(Loc, SM))
            Check.inspect(Name.getIdentifierInfo()->getName(), Name.getLocation());
    }

  private:
    CheckT &Check;
    SourceManager &SM;
};
} // namespace clang::tidy::sdc

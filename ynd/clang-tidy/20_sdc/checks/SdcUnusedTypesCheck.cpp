#include "SdcUnusedTypesCheck.h"
#include "SdcCodeSelection.h"
#include "clang/AST/Attr.h"
#include "clang/AST/RecursiveASTVisitor.h"
#include "clang/ASTMatchers/ASTMatchFinder.h"
#include "llvm/Support/SaveAndRestore.h"
#include <map>
#include <set>

using namespace clang::ast_matchers;
namespace clang::tidy::sdc {
namespace {
const NamedDecl *typeIdentity(const NamedDecl *D) {
    if (const auto *S = dyn_cast<ClassTemplateSpecializationDecl>(D)) D = S->getSpecializedTemplate();
    if (const auto *R = dyn_cast<CXXRecordDecl>(D))
        if (R->getDescribedClassTemplate()) D = R->getDescribedClassTemplate();
    if (const auto *A = dyn_cast<TypeAliasDecl>(D))
        if (A->getDescribedAliasTemplate()) D = A->getDescribedAliasTemplate();
    return cast<NamedDecl>(D->getCanonicalDecl());
}
bool limited(const DeclContext *DC) {
    for (; DC; DC = DC->getParent()) {
        if (DC->isFunctionOrMethod()) return true;
        if (const auto *NS = dyn_cast<NamespaceDecl>(DC)) if (NS->isAnonymousNamespace()) return true;
    }
    return false;
}
bool inDefinition(const Decl *D, const NamedDecl *Identity) {
    if (const auto *N = dyn_cast<NamedDecl>(D)) if (typeIdentity(N) == Identity) return true;
    for (const DeclContext *DC : {D->getDeclContext(), D->getLexicalDeclContext()}) {
        for (; DC; DC = DC->getParent()) {
            if (const auto *N = dyn_cast<NamedDecl>(DC)) if (typeIdentity(N) == Identity) return true;
            // An out-of-class member or hidden friend belongs to the definition.
            if (const auto *F = dyn_cast<FunctionDecl>(DC)) {
                auto *Lex = F->getLexicalDeclContext();
                if (const auto *N = dyn_cast<NamedDecl>(Lex)) if (typeIdentity(N) == Identity) return true;
            }
        }
    }
    return false;
}

class TypeCandidates : public RecursiveASTVisitor<TypeCandidates> {
public:
    std::map<const NamedDecl *, const NamedDecl *> Candidates;
    std::set<const NamedDecl *> Used;
    bool VisitNamedDecl(NamedDecl *D) {
        if ((!isa<TypeDecl>(D) && !isa<ClassTemplateDecl>(D) && !isa<TypeAliasTemplateDecl>(D)) ||
            isa<TemplateTypeParmDecl>(D) || isa<ClassTemplateSpecializationDecl>(D) || D->isImplicit() ||
            !limited(D->getDeclContext())) return true;
        if (const auto *R = dyn_cast<CXXRecordDecl>(D)) if (R->isLambda() || R->isInjectedClassName()) return true;
        const auto *ID = typeIdentity(D);
        if (D->hasAttr<UnusedAttr>()) Used.insert(ID);
        Candidates.emplace(ID, D);
        return true;
    }
};

class TypeUses : public RecursiveASTVisitor<TypeUses> {
    using Base = RecursiveASTVisitor<TypeUses>;

public:
    explicit TypeUses(TypeCandidates &Inventory) : Inventory(Inventory) {}

    bool shouldVisitTemplateInstantiations() const { return true; }

    bool TraverseDecl(Decl *D) {
        llvm::SaveAndRestore<const Decl *> Scope(CurrentDecl, D);
        return Base::TraverseDecl(D);
    }

    bool TraverseTemplateArgumentLoc(const TemplateArgumentLoc &Loc) {
        const auto &Arg = Loc.getArgument();
        if (Arg.getKind() == TemplateArgument::Template || Arg.getKind() == TemplateArgument::TemplateExpansion)
            use(Arg.getAsTemplateOrTemplatePattern().getAsTemplateDecl());
        return Base::TraverseTemplateArgumentLoc(Loc);
    }

    bool VisitTypeLoc(TypeLoc TL) {
        if (auto T = TL.getAs<TagTypeLoc>()) use(T.getDecl());
        if (auto T = TL.getAs<TypedefTypeLoc>()) use(T.getTypedefNameDecl());
        if (auto T = TL.getAs<DeducedTemplateSpecializationTypeLoc>())
            use(T.getTypePtr()->getTemplateName().getAsTemplateDecl());
        if (auto T = TL.getAs<TemplateSpecializationTypeLoc>()) {
            const auto *Spec = T.getTypePtr();
            use(Spec->getTemplateName().getAsTemplateDecl());
            // Substitution can resolve a dependent member alias without a
            // separate written TypeLoc (e.g. Result<int> = Traits<int>::type).
            if (Spec->isTypeAlias()) {
                if (const auto *Alias = Spec->getAliasedType()->getAs<TypedefType>())
                    use(Alias->getDecl());
            }
        }
        return true;
    }
    bool VisitDeclRefExpr(DeclRefExpr *E) {
        if (const auto *EC = dyn_cast<EnumConstantDecl>(E->getDecl()))
            use(cast<EnumDecl>(EC->getDeclContext()));
        if (const auto *IF = dyn_cast<IndirectFieldDecl>(E->getDecl()))
            for (const auto *D : IF->chain())
                if (const auto *F = dyn_cast<FieldDecl>(D))
                    if (F->getParent()->isAnonymousStructOrUnion()) use(F->getParent());
        return true;
    }
    bool VisitMemberExpr(MemberExpr *E) {
        if (const auto *F = dyn_cast<FieldDecl>(E->getMemberDecl()))
            if (F->getParent()->isAnonymousStructOrUnion()) use(F->getParent());
        return true;
    }
private:
    void use(const NamedDecl *D) {
        if (!D || !CurrentDecl) return;
        const auto *ID = typeIdentity(D);
        if (Inventory.Candidates.count(ID) && !Inventory.Used.count(ID) && !inDefinition(CurrentDecl, ID))
            Inventory.Used.insert(ID);
    }

    TypeCandidates &Inventory;
    const Decl *CurrentDecl = nullptr;
};
} // namespace
void SdcUnusedTypesCheck::registerMatchers(MatchFinder *Finder) {
    Finder->addMatcher(translationUnitDecl().bind("tu"), this);
}
void SdcUnusedTypesCheck::check(const MatchFinder::MatchResult &Result) {
    TypeCandidates Inventory;
    // The unused-type policy explicitly counts references in dormant definitions, including
    // discarded template branches; POL-MAT-001's default does not apply here.
    Inventory.TraverseDecl(Result.Context->getTranslationUnitDecl());
    // Look for uses only after all written candidates have been collected.
    // Implicit instantiations provide use evidence, but are never new candidates.
    if (Inventory.Candidates.empty()) return;
    TypeUses Uses(Inventory);
    Uses.TraverseDecl(Result.Context->getTranslationUnitDecl());
    for (auto [ID, D] : Inventory.Candidates)
        if (!Inventory.Used.count(ID) && isWrittenInAnalyzedSource(D->getLocation(), *Result.SourceManager))
            diag(D->getLocation(), "use this type outside its definition or declare it maybe_unused");
}
} // namespace clang::tidy::sdc

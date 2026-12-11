#include "designated_init_check.h"

#include "aggregate_utils.h"

#include <clang/AST/RecursiveASTVisitor.h>
#include <clang/ASTMatchers/ASTMatchFinder.h>
#include <clang/Lex/Lexer.h>

#include <vector>

using namespace clang::ast_matchers;

namespace clang::tidy::eats {
    namespace {

        std::vector<const FieldDecl*> getNamedFields(const CXXRecordDecl& record) {
            std::vector<const FieldDecl*> fields;
            for (const FieldDecl* field_ptr : record.fields()) {
                if (!field_ptr->isUnnamedBitField()) {
                    fields.push_back(field_ptr);
                }
            }
            return fields;
        }

        // A list written in the source starts with '{'. Brace elision creates semantic lists that start
        // at their first element instead.
        bool isWrittenList(const InitListExpr& list, const SourceManager& source_manager) {
            const SourceLocation brace = list.getLBraceLoc();
            if (brace.isInvalid() || brace.isMacroID()) {
                return false;
            }
            bool invalid = false;
            const char* data_ptr = source_manager.getCharacterData(brace, &invalid);
            return !invalid && *data_ptr == '{';
        }

        // With brace elision the written elements no longer map one-to-one to fields, so no fix-it
        // is offered.
        bool hasBraceElision(const InitListExpr& semantic, const SourceManager& source_manager) {
            for (const Expr* init_ptr : semantic.inits()) {
                const auto* list_ptr = init_ptr ? dyn_cast<InitListExpr>(init_ptr->IgnoreImplicit()) : nullptr;
                if (list_ptr && !isWrittenList(*list_ptr, source_manager)) {
                    return true;
                }
            }
            return false;
        }

        class ReferenceFinder: public RecursiveASTVisitor<ReferenceFinder> {
        public:
            ReferenceFinder(const VarDecl& variable, const MemberExpr* ignored_field_ptr)
                : variable_(variable)
                , ignored_field_ptr_(ignored_field_ptr)
            {
            }

            bool TraverseMemberExpr(MemberExpr* member_ptr) {
                if (member_ptr == ignored_field_ptr_) {
                    return true;
                }
                return RecursiveASTVisitor<ReferenceFinder>::TraverseMemberExpr(member_ptr);
            }

            bool VisitDeclRefExpr(DeclRefExpr* reference_ptr) {
                if (reference_ptr->getDecl() == &variable_) {
                    found_ = true;
                    return false;
                }
                return true;
            }

            bool IsFound() const {
                return found_;
            }

        private:
            const VarDecl& variable_;
            const MemberExpr* ignored_field_ptr_;
            bool found_ = false;
        };

        bool references(const Stmt& statement, const VarDecl& variable, const MemberExpr* ignored_field_ptr = nullptr) {
            ReferenceFinder finder(variable, ignored_field_ptr);
            finder.TraverseStmt(const_cast<Stmt*>(&statement));
            return finder.IsFound();
        }

        // The field of `variable` that `statement` assigns with a plain `=`: `variable.field = ...` or
        // `variable.field.nested = ...`. Access through `->` is not a fill.
        const MemberExpr* getAssignedField(const Stmt& statement, const VarDecl& variable) {
            const auto* expression_ptr = dyn_cast<Expr>(&statement);
            if (!expression_ptr) {
                return nullptr;
            }
            expression_ptr = expression_ptr->IgnoreImplicit();
            const Expr* target_ptr = nullptr;
            if (const auto* binary_ptr = dyn_cast<BinaryOperator>(expression_ptr);
                binary_ptr && binary_ptr->getOpcode() == BO_Assign) {
                target_ptr = binary_ptr->getLHS();
            } else if (const auto* call_ptr = dyn_cast<CXXOperatorCallExpr>(expression_ptr);
                       call_ptr && call_ptr->getOperator() == OO_Equal && call_ptr->getNumArgs() == 2) {
                target_ptr = call_ptr->getArg(0);
            }
            if (!target_ptr) {
                return nullptr;
            }
            const auto* field_ptr = dyn_cast<MemberExpr>(target_ptr->IgnoreParenImpCasts());
            const Expr* base_ptr = field_ptr;
            while (const auto* member_ptr = dyn_cast_or_null<MemberExpr>(base_ptr)) {
                if (member_ptr->isArrow() || !isa<FieldDecl>(member_ptr->getMemberDecl())) {
                    return nullptr;
                }
                base_ptr = member_ptr->getBase()->IgnoreParenImpCasts();
            }
            const auto* reference_ptr = dyn_cast_or_null<DeclRefExpr>(base_ptr);
            return reference_ptr && reference_ptr->getDecl() == &variable ? field_ptr : nullptr;
        }

        // The aggregate is built at declaration: no initializer, a braced or parenthesized list or
        // value initialization. A copy of another object (`auto v = Make(); v.x = 1;`) is a change,
        // not a fill, and is not reported.
        bool isBuiltInPlace(const VarDecl& variable) {
            const Expr* init_ptr = variable.getInit();
            if (!init_ptr) {
                return true;
            }
            init_ptr = init_ptr->IgnoreImplicit();
            if (const auto* cast_ptr = dyn_cast<CXXFunctionalCastExpr>(init_ptr)) {
                init_ptr = cast_ptr->getSubExpr()->IgnoreImplicit();
            }
            if (isa<InitListExpr, CXXParenListInitExpr>(init_ptr)) {
                return true;
            }
            const auto* construct_ptr = dyn_cast<CXXConstructExpr>(init_ptr);
            return construct_ptr && construct_ptr->getNumArgs() == 0;
        }

    } // namespace

    void DesignatedInitCheck::registerMatchers(MatchFinder* finder_ptr) {
        finder_ptr->addMatcher(initListExpr().bind("list"), this);
        finder_ptr->addMatcher(compoundStmt().bind("block"), this);
    }

    void DesignatedInitCheck::check(const MatchFinder::MatchResult& result) {
        if (const auto* list_ptr = result.Nodes.getNodeAs<InitListExpr>("list")) {
            checkInitList(*list_ptr, result);
        }
        if (const auto* block_ptr = result.Nodes.getNodeAs<CompoundStmt>("block")) {
            checkAssignedFields(*block_ptr, result);
        }
    }

    void DesignatedInitCheck::checkInitList(const InitListExpr& list, const MatchFinder::MatchResult& result) {
        // Matchers may reach a list through either of its forms: the semantic one, where elements are
        // converted and fields without an element are filled in, or the written one. The written form
        // is checked once.
        const InitListExpr& written =
            list.isSemanticForm() && list.getSyntacticForm() ? *list.getSyntacticForm() : list;
        const InitListExpr& semantic = list.getSemanticForm() ? *list.getSemanticForm() : list;
        if (!checkedLists_.insert(&written).second) {
            return;
        }
        const SourceManager& source_manager = *result.SourceManager;
        if (semantic.isTransparent() || written.getNumInits() == 0 || !isWrittenList(written, source_manager)) {
            return;
        }
        const CXXRecordDecl* record_ptr = getDesignatableAggregate(semantic.getType(), source_manager);
        if (!record_ptr) {
            return;
        }
        // A list with a designator is either fully designated or does not compile in C++20.
        if (llvm::any_of(written.inits(), [](const Expr* init_ptr) { return isa<DesignatedInitExpr>(init_ptr); })) {
            return;
        }

        // A single field leaves nothing to confuse: `Rate{count}` reads as well as `Rate{.value = count}`.
        const std::vector<const FieldDecl*> fields = getNamedFields(*record_ptr);
        if (fields.size() == 1) {
            return;
        }

        // Written elements map to fields only without bases: a base takes the first element.
        std::vector<FixItHint> fixes;
        if (record_ptr->getNumBases() == 0 && written.getNumInits() <= fields.size() && !hasBraceElision(semantic, source_manager)) {
            for (unsigned index = 0; index < written.getNumInits(); ++index) {
                const SourceLocation location = written.getInit(index)->getBeginLoc();
                if (location.isMacroID()) {
                    fixes.clear();
                    break;
                }
                fixes.push_back(FixItHint::CreateInsertion(location, ("." + fields[index]->getName() + " = ").str()));
            }
        }
        auto diagnostic = diag(written.getLBraceLoc(), "use designated initializers to initialize aggregate %0")
                          << record_ptr;
        for (const FixItHint& fix : fixes) {
            diagnostic << fix;
        }
    }

    void DesignatedInitCheck::checkAssignedFields(const CompoundStmt& block, const MatchFinder::MatchResult& result) {
        const std::vector<const Stmt*> statements(block.body_begin(), block.body_end());
        for (std::size_t index = 0; index < statements.size(); ++index) {
            const auto* declaration_ptr = dyn_cast<DeclStmt>(statements[index]);
            if (!declaration_ptr) {
                continue;
            }
            for (const Decl* decl_ptr : declaration_ptr->decls()) {
                const auto* variable_ptr = dyn_cast<VarDecl>(decl_ptr);
                if (!variable_ptr || isa<DecompositionDecl>(variable_ptr) || !variable_ptr->hasLocalStorage() || variable_ptr->getType()->isReferenceType() || variable_ptr->getType().isConstQualified() || variable_ptr->getLocation().isMacroID() || !isBuiltInPlace(*variable_ptr)) {
                    continue;
                }
                const CXXRecordDecl* record_ptr = getDesignatableAggregate(variable_ptr->getType(), *result.SourceManager);
                if (!record_ptr) {
                    continue;
                }
                // Statements that do not mention the variable may stand between the declaration and the
                // assignment; any other use ends the fill.
                for (std::size_t next = index + 1; next < statements.size(); ++next) {
                    if (const MemberExpr* field_ptr = getAssignedField(*statements[next], *variable_ptr)) {
                        if (references(*statements[next], *variable_ptr, field_ptr)) {
                            break;
                        }
                        if (!field_ptr->getBeginLoc().isMacroID() && !field_ptr->getEndLoc().isMacroID()) {
                            const StringRef assigned = Lexer::getSourceText(
                                CharSourceRange::getTokenRange(field_ptr->getSourceRange()),
                                *result.SourceManager,
                                result.Context->getLangOpts());
                            diag(field_ptr->getBeginLoc(),
                                 "'%0' is assigned after the declaration of %1; fill aggregate %2 with designated "
                                 "initializers instead")
                                << assigned << variable_ptr << record_ptr;
                        }
                        break;
                    }
                    if (references(*statements[next], *variable_ptr)) {
                        break;
                    }
                }
            }
        }
    }

} // namespace clang::tidy::eats

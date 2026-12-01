#include "brace_init_check.h"

#include <clang/ASTMatchers/ASTMatchFinder.h>
#include <clang/Lex/Lexer.h>

using namespace clang::ast_matchers;

namespace clang::tidy::eats {
    namespace {

        AST_MATCHER(Expr, isParenListInit) {
            return isa<CXXParenListInitExpr>(Node);
        }

        // Arrays and aggregate classes: both are aggregates in the sense of the rule.
        bool isAggregateType(QualType type) {
            if (type.isNull() || type->isDependentType()) {
                return false;
            }
            if (type->isArrayType()) {
                return true;
            }
            const auto* record_ptr = type.getCanonicalType()->getAsCXXRecordDecl();
            return record_ptr && record_ptr->hasDefinition() && !record_ptr->isLambda() && record_ptr->getDefinition()->isAggregate();
        }

        bool isCharacterAt(SourceLocation location, char character, const SourceManager& source_manager) {
            if (location.isInvalid() || location.isMacroID()) {
                return false;
            }
            bool invalid = false;
            const char* data_ptr = source_manager.getCharacterData(location, &invalid);
            return !invalid && *data_ptr == character;
        }

    } // namespace

    void BraceInitCheck::registerMatchers(MatchFinder* finder_ptr) {
        finder_ptr->addMatcher(
            fieldDecl(
                hasInClassInitializer(expr()), unless(isInstantiated()), unless(hasParent(cxxRecordDecl(isLambda()))))
                .bind("field"),
            this);
        finder_ptr->addMatcher(expr(isParenListInit()).bind("paren_list"), this);
        finder_ptr->addMatcher(cxxTemporaryObjectExpr(argumentCountIs(0)).bind("value_init"), this);
    }

    void BraceInitCheck::check(const MatchFinder::MatchResult& result) {
        if (const auto* field_ptr = result.Nodes.getNodeAs<FieldDecl>("field")) {
            checkField(*field_ptr, result);
        }
        if (const auto* list_ptr = result.Nodes.getNodeAs<Expr>("paren_list")) {
            checkParentheses(*list_ptr, list_ptr->getSourceRange(), result);
        }
        // An empty class (a tag, a visitor) has nothing to narrow: `Visitor()` is left as is.
        if (const auto* construct_ptr = result.Nodes.getNodeAs<CXXTemporaryObjectExpr>("value_init");
            construct_ptr && !construct_ptr->isListInitialization() && construct_ptr->getConstructor() && !construct_ptr->getConstructor()->getParent()->isEmpty()) {
            checkParentheses(*construct_ptr, construct_ptr->getParenOrBraceRange(), result);
        }
    }

    void BraceInitCheck::checkField(const FieldDecl& field, const MatchFinder::MatchResult& result) {
        const Expr* init_ptr = field.getInClassInitializer();
        if (field.getInClassInitStyle() != ICIS_CopyInit || !init_ptr || field.getLocation().isMacroID()) {
            return;
        }
        auto diagnostic = diag(field.getLocation(), "initialize field %0 with braces instead of '='") << &field;

        const SourceManager& source_manager = *result.SourceManager;
        const LangOptions& lang_options = result.Context->getLangOpts();
        const SourceLocation init_begin = init_ptr->getBeginLoc();
        if (init_begin.isInvalid() || init_begin.isMacroID() || init_ptr->getEndLoc().isMacroID()) {
            return;
        }
        const SourceLocation name_end = Lexer::getLocForEndOfToken(field.getLocation(), 0, source_manager, lang_options);
        const StringRef declarator_tail = Lexer::getSourceText(
            CharSourceRange::getCharRange(name_end, init_begin), source_manager, lang_options);
        const std::size_t equal_position = declarator_tail.rfind('=');
        if (equal_position == StringRef::npos) {
            return;
        }
        // Spaces before '=' go away together with it: `int count = 0` becomes `int count{0}`.
        const SourceLocation replace_begin =
            name_end.getLocWithOffset(declarator_tail.substr(0, equal_position).rtrim().size());
        const auto replaced = CharSourceRange::getCharRange(replace_begin, init_begin);
        if (isCharacterAt(init_begin, '{', source_manager)) {
            diagnostic << FixItHint::CreateRemoval(replaced);
        } else if (field.getType()->isScalarType()) {
            // For class types `= value` and `{value}` may pick different constructors, so only
            // scalars get a fix-it.
            const SourceLocation init_end =
                Lexer::getLocForEndOfToken(init_ptr->getEndLoc(), 0, source_manager, lang_options);
            diagnostic << FixItHint::CreateReplacement(replaced, "{") << FixItHint::CreateInsertion(init_end, "}");
        }
    }

    void BraceInitCheck::checkParentheses(
        const Expr& init, SourceRange parentheses, const MatchFinder::MatchResult& result) {
        if (!isAggregateType(init.getType()) || parentheses.getBegin().isMacroID()) {
            return;
        }
        auto diagnostic = diag(parentheses.getBegin(), "initialize aggregate %0 with braces instead of parentheses")
                          << init.getType();
        const SourceManager& source_manager = *result.SourceManager;
        if (isCharacterAt(parentheses.getBegin(), '(', source_manager) && isCharacterAt(parentheses.getEnd(), ')', source_manager)) {
            diagnostic << FixItHint::CreateReplacement(parentheses.getBegin(), "{")
                       << FixItHint::CreateReplacement(parentheses.getEnd(), "}");
        }
    }

} // namespace clang::tidy::eats

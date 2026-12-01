#include "magic_string_check.h"

#include <clang/AST/ExprCXX.h>
#include <clang/ASTMatchers/ASTMatchFinder.h>
#include <clang/Basic/CharInfo.h>
#include <llvm/ADT/STLExtras.h>
#include <llvm/ADT/SmallVector.h>

#include <cstdint>
#include <string>

using namespace clang::ast_matchers;

namespace clang::tidy::eats {
    namespace {

        // Первый и последний код ответа HTTP.
        constexpr std::uint64_t kHttpCodeMin = 100;
        constexpr std::uint64_t kHttpCodeMax = 599;

        const StringLiteral* GetStringLiteral(const Expr* operand_ptr) {
            operand_ptr = operand_ptr->IgnoreParenImpCasts();
            if (const auto* cleanup_ptr = dyn_cast<ExprWithCleanups>(operand_ptr)) {
                return GetStringLiteral(cleanup_ptr->getSubExpr());
            }
            if (const auto* temporary_ptr = dyn_cast<MaterializeTemporaryExpr>(operand_ptr)) {
                return GetStringLiteral(temporary_ptr->getSubExpr());
            }
            if (const auto* binding_ptr = dyn_cast<CXXBindTemporaryExpr>(operand_ptr)) {
                return GetStringLiteral(binding_ptr->getSubExpr());
            }
            if (const auto* cast_ptr = dyn_cast<CXXFunctionalCastExpr>(operand_ptr)) {
                return GetStringLiteral(cast_ptr->getSubExpr());
            }
            if (const auto* construction_ptr = dyn_cast<CXXConstructExpr>(operand_ptr);
                construction_ptr && construction_ptr->getNumArgs() != 0) {
                return GetStringLiteral(construction_ptr->getArg(0));
            }
            if (const auto* literal_ptr = dyn_cast<UserDefinedLiteral>(operand_ptr);
                literal_ptr && literal_ptr->getNumArgs() != 0) {
                return GetStringLiteral(literal_ptr->getArg(0));
            }
            return dyn_cast<StringLiteral>(operand_ptr);
        }

        // Числовой литерал операнда вместе со знаком: `2`, `-1`, `0.5`. Литералы с единицами (`5s`)
        // числами не считаются: единица и есть их имя.
        const Expr* GetNumericLiteral(const Expr* operand_ptr) {
            operand_ptr = operand_ptr->IgnoreParenImpCasts();
            if (const auto* cleanup_ptr = dyn_cast<ExprWithCleanups>(operand_ptr)) {
                return GetNumericLiteral(cleanup_ptr->getSubExpr());
            }
            if (const auto* temporary_ptr = dyn_cast<MaterializeTemporaryExpr>(operand_ptr)) {
                return GetNumericLiteral(temporary_ptr->getSubExpr());
            }
            if (const auto* cast_ptr = dyn_cast<CXXFunctionalCastExpr>(operand_ptr)) {
                return GetNumericLiteral(cast_ptr->getSubExpr());
            }
            if (const auto* construction_ptr = dyn_cast<CXXConstructExpr>(operand_ptr);
                construction_ptr && construction_ptr->getNumArgs() == 1) {
                return GetNumericLiteral(construction_ptr->getArg(0));
            }
            if (const auto* unary_ptr = dyn_cast<UnaryOperator>(operand_ptr);
                unary_ptr && (unary_ptr->getOpcode() == UO_Minus || unary_ptr->getOpcode() == UO_Plus)) {
                const auto* value_ptr = unary_ptr->getSubExpr()->IgnoreParenImpCasts();
                return isa<IntegerLiteral, FloatingLiteral>(value_ptr) ? operand_ptr : nullptr;
            }
            return isa<IntegerLiteral, FloatingLiteral>(operand_ptr) ? operand_ptr : nullptr;
        }

        struct NumericValue {
            bool is_negative = false;
            const IntegerLiteral* integer_ptr = nullptr;
            const FloatingLiteral* floating_ptr = nullptr;
        };

        NumericValue GetNumericValue(const Expr* literal_ptr) {
            NumericValue value;
            if (const auto* unary_ptr = dyn_cast<UnaryOperator>(literal_ptr)) {
                value.is_negative = unary_ptr->getOpcode() == UO_Minus;
                literal_ptr = unary_ptr->getSubExpr()->IgnoreParenImpCasts();
            }
            value.integer_ptr = dyn_cast<IntegerLiteral>(literal_ptr);
            value.floating_ptr = dyn_cast<FloatingLiteral>(literal_ptr);
            return value;
        }

        // 0 и 1 в очевидном смысле магическими не считаются; -1 считается.
        bool IsZeroOrOne(const NumericValue& value) {
            if (value.integer_ptr) {
                return value.integer_ptr->getValue().isZero() || (!value.is_negative && value.integer_ptr->getValue().isOne());
            }
            const auto& number = value.floating_ptr->getValue();
            return number.isZero() || (!value.is_negative && number.isExactlyValue(1.0));
        }

        bool IsHttpCodeValue(const NumericValue& value) {
            if (value.is_negative || !value.integer_ptr || value.integer_ptr->getValue().getActiveBits() > 16) {
                return false;
            }
            const auto number = value.integer_ptr->getValue().getZExtValue();
            return number >= kHttpCodeMin && number <= kHttpCodeMax;
        }

        void AddName(const IdentifierInfo* identifier_ptr, llvm::SmallVectorImpl<StringRef>& names) {
            if (identifier_ptr) {
                names.push_back(identifier_ptr->getName());
            }
        }

        // Имена, которыми назван операнд, снаружи внутрь: `error.GetStatusCode()` — GetStatusCode, error.
        void CollectNames(const Expr* operand_ptr, llvm::SmallVectorImpl<StringRef>& names) {
            operand_ptr = operand_ptr->IgnoreParenCasts();
            if (const auto* call_ptr = dyn_cast<CallExpr>(operand_ptr)) {
                if (isa<CXXOperatorCallExpr>(call_ptr)) {
                    return;
                }
                if (const auto* callee_ptr = call_ptr->getDirectCallee(); callee_ptr && !isa<CXXMemberCallExpr>(call_ptr)) {
                    AddName(callee_ptr->getIdentifier(), names);
                    return;
                }
                CollectNames(call_ptr->getCallee(), names);
                return;
            }
            if (const auto* member_ptr = dyn_cast<MemberExpr>(operand_ptr)) {
                AddName(member_ptr->getMemberDecl()->getIdentifier(), names);
                CollectNames(member_ptr->getBase(), names);
                return;
            }
            if (const auto* member_ptr = dyn_cast<CXXDependentScopeMemberExpr>(operand_ptr)) {
                AddName(member_ptr->getMember().getAsIdentifierInfo(), names);
                if (!member_ptr->isImplicitAccess()) {
                    CollectNames(member_ptr->getBase(), names);
                }
                return;
            }
            if (const auto* member_ptr = dyn_cast<UnresolvedMemberExpr>(operand_ptr)) {
                AddName(member_ptr->getMemberName().getAsIdentifierInfo(), names);
                if (!member_ptr->isImplicitAccess()) {
                    CollectNames(member_ptr->getBase(), names);
                }
                return;
            }
            if (const auto* lookup_ptr = dyn_cast<UnresolvedLookupExpr>(operand_ptr)) {
                AddName(lookup_ptr->getName().getAsIdentifierInfo(), names);
                return;
            }
            if (const auto* reference_ptr = dyn_cast<DeclRefExpr>(operand_ptr)) {
                AddName(reference_ptr->getDecl()->getIdentifier(), names);
            }
        }

        // Имя без постфиксов Еды `_opt`, `_ptr`, `_it` и закрывающего `_` поля: `code_opt` — это `code`.
        std::string BaseName(StringRef name) {
            for (const StringRef suffix : {"_opt", "_ptr", "_it"}) {
                if (name.ends_with(suffix)) {
                    name = name.drop_back(suffix.size());
                    break;
                }
            }
            if (name.size() > 1 && name.ends_with("_")) {
                name = name.drop_back();
            }
            return name.str();
        }

        // Количество: `size()`, `GetSize()`, `length()`, `*_count`, `CountParts()`, `NumCols()`.
        // `discount` — не количество.
        bool IsSizeName(StringRef full_name) {
            const auto base = BaseName(full_name);
            const StringRef name{base};
            const auto lower = name.lower();
            if (llvm::is_contained({"size", "ssize", "length", "count"}, lower)) {
                return true;
            }
            for (const StringRef suffix : {"_size", "_size_v", "_length", "_count"}) {
                if (StringRef{lower}.ends_with(suffix)) {
                    return true;
                }
            }
            for (const StringRef suffix : {"Size", "Length", "Count"}) {
                if (name.ends_with(suffix)) {
                    return true;
                }
            }
            for (const StringRef prefix : {"Count", "Num", "count_", "num_"}) {
                if (name.starts_with(prefix) && name.size() > prefix.size() &&
                    (prefix.ends_with("_") || isUppercase(name[prefix.size()]))) {
                    return true;
                }
            }
            return false;
        }

        // Сравнение с размером — количество, а не код из набора: что считают, видно рядом.
        bool IsSizeOperand(const Expr* operand_ptr) {
            if (isa<UnaryExprOrTypeTraitExpr>(operand_ptr->IgnoreParenCasts())) {
                return true;
            }
            llvm::SmallVector<StringRef, 4> names;
            CollectNames(operand_ptr, names);
            return !names.empty() && IsSizeName(names.front());
        }

        // Статус ответа: `GetStatusCode()`, `status_code()`, `error.status`, `http_code`, `ex.code()`, `code_opt`.
        // `country_code` и `promocode` статусом не считаются.
        bool IsStatusName(StringRef full_name) {
            const auto lower = StringRef{BaseName(full_name)}.lower();
            return StringRef{lower}.contains("status") || lower == "code" ||
                   StringRef{lower}.ends_with("http_code") || StringRef{lower}.ends_with("httpcode");
        }

        bool IsStatusOperand(const Expr* operand_ptr) {
            llvm::SmallVector<StringRef, 4> names;
            CollectNames(operand_ptr, names);
            if (names.empty()) {
                return false;
            }
            // У `status.As<int>()` и `code_opt.value()` статус назван объектом, а не методом.
            if (names.size() > 1 && llvm::is_contained({"As", "value", "Get", "get"}, names.front())) {
                return IsStatusName(names[1]);
            }
            return IsStatusName(names.front());
        }

        // HTTP-код строкой: `response.code == "429"`.
        bool IsHttpCodeString(const StringLiteral& literal) {
            if (!literal.isOrdinary() || literal.getLength() != 3) {
                return false;
            }
            std::uint64_t number = 0;
            return !literal.getString().getAsInteger(10, number) && number >= kHttpCodeMin && number <= kHttpCodeMax;
        }

    } // namespace

    void MagicStringCheck::registerMatchers(MatchFinder* finder_ptr) {
        finder_ptr->addMatcher(binaryOperation(
                                   anyOf(hasOperatorName("=="), hasOperatorName("!=")),
                                   hasLHS(expr().bind("lhs")), hasRHS(expr().bind("rhs"))), this);
    }

    void MagicStringCheck::check(const MatchFinder::MatchResult& result) {
        const Expr* lhs_ptr = result.Nodes.getNodeAs<Expr>("lhs");
        const Expr* rhs_ptr = result.Nodes.getNodeAs<Expr>("rhs");
        const std::pair<const Expr*, const Expr*> operands[] = {{lhs_ptr, rhs_ptr}, {rhs_ptr, lhs_ptr}};
        for (const auto& [operand_ptr, other_ptr] : operands) {
            if (const auto* literal_ptr = GetStringLiteral(operand_ptr)) {
                if (literal_ptr->getLength() != 0 && !literal_ptr->getBeginLoc().isMacroID() &&
                    !(IsHttpCodeString(*literal_ptr) && IsStatusOperand(other_ptr))) {
                    diag(literal_ptr->getBeginLoc(), "string literal in a comparison is a magic value; use a named constant");
                }
                continue;
            }
            const auto* literal_ptr = GetNumericLiteral(operand_ptr);
            if (!literal_ptr || literal_ptr->getBeginLoc().isMacroID()) {
                continue;
            }
            const auto value = GetNumericValue(literal_ptr);
            if (IsZeroOrOne(value) || IsSizeOperand(other_ptr) || (IsHttpCodeValue(value) && IsStatusOperand(other_ptr))) {
                continue;
            }
            diag(literal_ptr->getBeginLoc(), "numeric literal in a comparison is a magic value; use a named constant");
        }
    }

} // namespace clang::tidy::eats

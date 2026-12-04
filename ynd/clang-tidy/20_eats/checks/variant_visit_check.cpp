#include "variant_visit_check.h"

#include <clang/AST/Expr.h>
#include <clang/AST/ExprCXX.h>
#include <clang/ASTMatchers/ASTMatchFinder.h>
#include <clang/Basic/CharInfo.h>
#include <clang/Lex/Lexer.h>

#include <algorithm>
#include <cstdint>
#include <string>

using namespace clang::ast_matchers;

namespace clang::tidy::eats {

namespace {

// Strips parentheses, implicit casts, '&' of std::get_if and '*' of a dereferenced pointer, so that
// std::holds_alternative<A>(value) and std::get_if<B>(&value) refer to the same variant.
const Expr* variantOperand(const Expr* expr) {
    expr = expr->IgnoreParenImpCasts();
    while (const auto* unary = dyn_cast<UnaryOperator>(expr)) {
        if (unary->getOpcode() != UO_AddrOf && unary->getOpcode() != UO_Deref) {
            break;
        }
        expr = unary->getSubExpr()->IgnoreParenImpCasts();
    }
    return expr;
}

// Identity of the variant expression within one function: the referenced declaration chain for
// variables and members, the spelling for anything else. An empty key means the call is not grouped.
std::string variantKey(const Expr* expr, const SourceManager& sourceManager, const LangOptions& langOpts) {
    expr = variantOperand(expr);
    if (const auto* ref = dyn_cast<DeclRefExpr>(expr)) {
        return "decl:" + std::to_string(reinterpret_cast<std::uintptr_t>(ref->getDecl()->getCanonicalDecl()));
    }
    if (isa<CXXThisExpr>(expr)) {
        return "this";
    }
    if (const auto* member = dyn_cast<MemberExpr>(expr)) {
        const std::string base = variantKey(member->getBase(), sourceManager, langOpts);
        if (base.empty()) {
            return {};
        }
        return base + ".member:" +
               std::to_string(reinterpret_cast<std::uintptr_t>(member->getMemberDecl()->getCanonicalDecl()));
    }
    const CharSourceRange range =
        Lexer::makeFileCharRange(CharSourceRange::getTokenRange(expr->getSourceRange()), sourceManager, langOpts);
    if (range.isInvalid()) {
        return {};
    }
    std::string text = Lexer::getSourceText(range, sourceManager, langOpts).str();
    text.erase(std::remove_if(text.begin(), text.end(), [](char c) { return isWhitespace(c); }), text.end());
    return text.empty() ? std::string{} : "text:" + text;
}

// The alternative type selected by the first template argument: a type, or an index into the
// alternatives pack.
std::string alternativeKey(const FunctionDecl& function) {
    const TemplateArgumentList* args = function.getTemplateSpecializationArgs();
    if (!args || args->size() < 2) {
        return {};
    }
    const TemplateArgument& selector = args->get(0);
    if (selector.getKind() == TemplateArgument::Type) {
        return selector.getAsType().getCanonicalType().getAsString();
    }
    const TemplateArgument& alternatives = args->get(1);
    if (selector.getKind() != TemplateArgument::Integral || alternatives.getKind() != TemplateArgument::Pack) {
        return {};
    }
    const std::uint64_t index = selector.getAsIntegral().getZExtValue();
    const ArrayRef<TemplateArgument> pack = alternatives.pack_elements();
    if (index >= pack.size() || pack[index].getKind() != TemplateArgument::Type) {
        return {};
    }
    return pack[index].getAsType().getCanonicalType().getAsString();
}

}  // namespace

VariantVisitCheck::VariantVisitCheck(StringRef name, ClangTidyContext* context)
    : ClangTidyCheck(name, context)
    , excludedPathRegex_(Options.get("ExcludedPathRegex", ""))
    , excludeRegex_(excludedPathRegex_)
{
    std::string error;
    if (!excludedPathRegex_.empty() && !excludeRegex_.isValid(error)) {
        configurationDiag("ExcludedPathRegex must be a valid regex");
    }
}

void VariantVisitCheck::storeOptions(ClangTidyOptions::OptionMap& options) {
    Options.store(options, "ExcludedPathRegex", excludedPathRegex_);
}

void VariantVisitCheck::registerMatchers(MatchFinder* finder) {
    // std::get also serves tuples, pairs and arrays: only calls on a variant or a pointer to it count.
    const auto variantType = qualType(hasUnqualifiedDesugaredType(
        recordType(hasDeclaration(classTemplateSpecializationDecl(hasName("::std::variant"))))));
    finder->addMatcher(
        callExpr(
            callee(functionDecl(hasAnyName("::std::holds_alternative", "::std::get_if", "::std::get"))
                       .bind("function")),
            hasArgument(0, hasType(qualType(anyOf(variantType, pointsTo(variantType))))),
            forFunction(functionDecl().bind("scope")))
            .bind("call"),
        this);
}

void VariantVisitCheck::check(const MatchFinder::MatchResult& result) {
    const auto* call = result.Nodes.getNodeAs<CallExpr>("call");
    const auto* function = result.Nodes.getNodeAs<FunctionDecl>("function");
    const auto* scope = result.Nodes.getNodeAs<FunctionDecl>("scope");
    const SourceManager& sourceManager = *result.SourceManager;
    const SourceLocation location = sourceManager.getExpansionLoc(call->getBeginLoc());
    if (location.isInvalid() || sourceManager.isInSystemHeader(location) || call->getNumArgs() == 0) {
        return;
    }
    if (!excludedPathRegex_.empty() && excludeRegex_.match(sourceManager.getFilename(location))) {
        return;
    }
    std::string alternative = alternativeKey(*function);
    std::string variant = variantKey(call->getArg(0), sourceManager, result.Context->getLangOpts());
    if (alternative.empty() || variant.empty()) {
        return;
    }
    sourceManager_ = &sourceManager;
    const auto [it, inserted] = groupIndex_.try_emplace({scope->getCanonicalDecl(), std::move(variant)}, groups_.size());
    if (inserted) {
        groups_.emplace_back();
    }
    groups_[it->second].push_back(Access{location, std::move(alternative), function->getName() != "get"});
}

void VariantVisitCheck::onEndOfTranslationUnit() {
    for (std::vector<Access>& accesses : groups_) {
        if (std::none_of(accesses.begin(), accesses.end(), [](const Access& access) { return access.isCheck; })) {
            continue;
        }
        std::stable_sort(accesses.begin(), accesses.end(), [this](const Access& lhs, const Access& rhs) {
            return sourceManager_->isBeforeInTranslationUnit(lhs.location, rhs.location);
        });
        const std::string& first = accesses.front().alternative;
        const auto second = std::find_if(accesses.begin(), accesses.end(), [&first](const Access& access) {
            return access.alternative != first;
        });
        if (second != accesses.end()) {
            diag(second->location,
                 "handle several alternatives of a std::variant with std::visit instead of "
                 "std::holds_alternative, std::get_if or std::get");
        }
    }
    groupIndex_.clear();
    groups_.clear();
    sourceManager_ = nullptr;
}

}  // namespace clang::tidy::eats

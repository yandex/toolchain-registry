#include "parameter_count_check.h"

#include <clang/AST/DeclCXX.h>
#include <clang/AST/DeclTemplate.h>
#include <clang/AST/ExprCXX.h>
#include <clang/ASTMatchers/ASTMatchFinder.h>

using namespace clang::ast_matchers;

namespace clang::tidy::eats {

namespace {

// Wrappers like Maybe<Context> or std::vector<Context> nest a context at most this deep.
constexpr unsigned kMaxWrapperDepth = 3;

bool isFrameworkContext(QualType type, unsigned depth);

bool firstArgumentIsFrameworkContext(ArrayRef<TemplateArgument> arguments, unsigned depth) {
    if (arguments.empty()) {
        return false;
    }
    const TemplateArgument& first = arguments.front();
    switch (first.getKind()) {
        case TemplateArgument::Type:
            return isFrameworkContext(first.getAsType(), depth + 1);
        case TemplateArgument::Pack:
            return firstArgumentIsFrameworkContext(first.pack_elements(), depth);
        default:
            return false;
    }
}

// A context of cargo-finance-toolkit is a class with an enum field `context_kind`. The library passes
// contexts to a fetcher by their types, so the caller cannot mix them up and their number is not limited.
// A context also comes wrapped as the first template argument: Maybe, OptionalRef, std::vector,
// std::variant, std::tuple.
bool isFrameworkContext(QualType type, unsigned depth) {
    if (depth > kMaxWrapperDepth) {
        return false;
    }
    const CXXRecordDecl* record = type.getNonReferenceType().getCanonicalType()->getAsCXXRecordDecl();
    if (!record) {
        return false;
    }
    if (const CXXRecordDecl* definition = record->getDefinition()) {
        const bool hasContextKind = llvm::any_of(definition->fields(), [](const FieldDecl* field) {
            return field->getName() == "context_kind" && field->getType()->isEnumeralType();
        });
        if (hasContextKind) {
            return true;
        }
    }
    const auto* specialization = dyn_cast<ClassTemplateSpecializationDecl>(record);
    return specialization && firstArgumentIsFrameworkContext(specialization->getTemplateArgs().asArray(), depth);
}

unsigned countFrameworkContexts(ArrayRef<ParmVarDecl*> parameters) {
    return static_cast<unsigned>(llvm::count_if(parameters, [](const ParmVarDecl* parameter) {
        return isFrameworkContext(parameter->getType(), 0);
    }));
}

}  // namespace

void ParameterCountCheck::storeOptions(ClangTidyOptions::OptionMap& options) {
    Options.store(options, "ParameterThreshold", parameterThreshold_);
}

void ParameterCountCheck::registerMatchers(MatchFinder* finder) {
    finder->addMatcher(functionDecl(unless(isImplicit())).bind("function"), this);
    // The call operator of a lambda is not spelled in source, so the lambda is matched itself.
    finder->addMatcher(lambdaExpr().bind("lambda"), this);
}

void ParameterCountCheck::check(const MatchFinder::MatchResult& result) {
    if (const auto* lambda = result.Nodes.getNodeAs<LambdaExpr>("lambda")) {
        const ArrayRef<ParmVarDecl*> parameters = lambda->getCallOperator()->parameters();
        if (parameters.size() <= parameterThreshold_) {
            return;
        }
        const unsigned contexts = countFrameworkContexts(parameters);
        const unsigned counted = static_cast<unsigned>(parameters.size()) - contexts;
        if (counted > parameterThreshold_) {
            diag(lambda->getBeginLoc(), "lambda has %0 parameters%select{| besides framework contexts}2 "
                                        "(threshold %1); group the parameters into a struct")
                << counted << parameterThreshold_ << (contexts != 0);
        }
        return;
    }

    const auto* function = result.Nodes.getNodeAs<FunctionDecl>("function");
    // Redeclarations repeat the first declaration, and an override takes its signature from the base.
    if (function->getCanonicalDecl() != function || function->getNumParams() <= parameterThreshold_) {
        return;
    }
    if (const auto* method = dyn_cast<CXXMethodDecl>(function); method && method->size_overridden_methods() != 0) {
        return;
    }
    const unsigned contexts = countFrameworkContexts(function->parameters());
    const unsigned counted = function->getNumParams() - contexts;
    if (counted <= parameterThreshold_) {
        return;
    }
    diag(function->getLocation(), "function %0 has %1 parameters%select{| besides framework contexts}3 "
                                  "(threshold %2); split it or group the parameters into a struct")
        << function << counted << parameterThreshold_ << (contexts != 0);
}

}  // namespace clang::tidy::eats

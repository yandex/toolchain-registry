#include "namespace_path_check.h"

namespace clang::tidy::eats {
    namespace {

        bool namespacePrefix(StringRef prefix, StringRef name) {
            return prefix.empty() || name == prefix || (name.starts_with(prefix) && name.drop_front(prefix.size()).starts_with("::"));
        }

        bool containsOnlyNamespaces(const NamespaceDecl& declaration) {
            for (const auto* child_ptr : declaration.decls()) {
                if (!isa<NamespaceDecl, EmptyDecl>(child_ptr)) {
                    return false;
                }
            }
            return true;
        }

        bool isTypeForwardDeclaration(const Decl& declaration) {
            if (const auto* tag_ptr = dyn_cast<TagDecl>(&declaration)) {
                return !tag_ptr->isThisDeclarationADefinition();
            }
            if (const auto* template_ptr = dyn_cast<ClassTemplateDecl>(&declaration)) {
                return !template_ptr->getTemplatedDecl()->isThisDeclarationADefinition();
            }
            return false;
        }

        // An explicit specialization or instantiation must be declared in the namespace of its template,
        // e.g. std::hash or storages::postgres::io::CppToUserPg, so the file path cannot decide it.
        bool isSpecialization(const Decl& declaration) {
            if (const auto* record_ptr = dyn_cast<ClassTemplateSpecializationDecl>(&declaration)) {
                return isTemplateExplicitInstantiationOrSpecialization(record_ptr->getSpecializationKind());
            }
            if (const auto* variable_ptr = dyn_cast<VarTemplateSpecializationDecl>(&declaration)) {
                return isTemplateExplicitInstantiationOrSpecialization(variable_ptr->getSpecializationKind());
            }
            if (const auto* function_ptr = dyn_cast<FunctionDecl>(&declaration)) {
                return isTemplateExplicitInstantiationOrSpecialization(function_ptr->getTemplateSpecializationKind());
            }
            return false;
        }

        // Forward declarations of external types and specializations of external templates declare nothing new,
        // so a namespace holding only them may differ from the path.
        bool containsOnlyExternalDeclarations(const NamespaceDecl& declaration) {
            for (const auto* child_ptr : declaration.decls()) {
                if (const auto* namespace_ptr = dyn_cast<NamespaceDecl>(child_ptr)) {
                    if (!containsOnlyExternalDeclarations(*namespace_ptr)) {
                        return false;
                    }
                } else if (!isa<EmptyDecl>(child_ptr) && !isTypeForwardDeclaration(*child_ptr) &&
                           !isSpecialization(*child_ptr)) {
                    return false;
                }
            }
            return true;
        }

        // The namespace follows the path, is nested in it, or is an intermediate wrapper of nothing but namespaces.
        bool followsPath(const NamespaceDecl& declaration, StringRef actual, StringRef expected) {
            return namespacePrefix(expected, actual) || (namespacePrefix(actual, expected) && containsOnlyNamespaces(declaration));
        }

        bool onPathToNamespace(StringRef parent, StringRef expected) {
            return namespacePrefix(parent, expected) || namespacePrefix(expected, parent);
        }

    } // namespace

    void NamespacePathCheck::registerMatchers(ast_matchers::MatchFinder* finder_ptr) {
        using namespace ast_matchers;
        finder_ptr->addMatcher(namespaceDecl(unless(isAnonymous())).bind("namespace"), this);
        // A parameter of a function type, as in std::function<void(int value)>, belongs to no function, so clang
        // keeps the translation unit as its context even inside a namespace.
        finder_ptr->addMatcher(namedDecl(anyOf(functionDecl(unless(isMain())), varDecl(unless(parmVarDecl())),
                                               cxxRecordDecl(), enumDecl(), typedefNameDecl(), conceptDecl()),
                                         hasDeclContext(translationUnitDecl()), unless(isImplicit()))
                                   .bind("global"), this);
    }

    void NamespacePathCheck::check(const ast_matchers::MatchFinder::MatchResult& result) {
        const auto* declaration_ptr = result.Nodes.getNodeAs<NamespaceDecl>("namespace");
        const auto* global_ptr = result.Nodes.getNodeAs<NamedDecl>("global");
        const SourceLocation loc = declaration_ptr ? declaration_ptr->getLocation() : global_ptr->getLocation();
        const auto path_opt = filePath(*result.SourceManager, loc);
        if (!path_opt.has_value() || (global_ptr && isTypeForwardDeclaration(*global_ptr))) {
            return;
        }
        // Both service::models and models are valid for src/models/, see FilePathInfo::isPathNamespace.
        const StringRef expected(path_opt.value().expectedNamespace);
        const StringRef rootless(path_opt.value().rootlessNamespace);
        if (declaration_ptr) {
            const std::string actual = namedNamespace(declaration_ptr);
            const std::string parent = namedNamespace(declaration_ptr->getParent());
            if (containsOnlyExternalDeclarations(*declaration_ptr) || followsPath(*declaration_ptr, actual, expected) ||
                (!rootless.empty() && followsPath(*declaration_ptr, actual, rootless))) {
                return;
            }
            // A parent off the path to both namespaces is reported itself, so its children are not.
            if (!onPathToNamespace(parent, expected) && (rootless.empty() || !onPathToNamespace(parent, rootless))) {
                return;
            }
        }
        if (rootless.empty()) {
            diag(loc, "declarations in this file should be in namespace '%0'") << expected;
        } else {
            diag(loc, "declarations in this file should be in namespace '%0' or '%1'") << expected << rootless;
        }
    }

} // namespace clang::tidy::eats

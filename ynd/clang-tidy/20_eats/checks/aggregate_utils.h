#pragma once

#include <clang/AST/DeclCXX.h>
#include <clang/AST/Expr.h>

namespace clang::tidy::eats {

    // An aggregate that designated initializers can fill completely: a non-union class from user code
    // with named fields, no anonymous struct or union members and no base class with fields.
    // Types from system headers are skipped: their field names are not a public interface.
    const CXXRecordDecl* getDesignatableAggregate(QualType type, const SourceManager& source_manager);

} // namespace clang::tidy::eats

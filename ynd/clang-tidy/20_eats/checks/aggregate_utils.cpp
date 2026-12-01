#include "aggregate_utils.h"

#include <clang/Basic/SourceManager.h>

namespace clang::tidy::eats {

    const CXXRecordDecl* getDesignatableAggregate(QualType type, const SourceManager& source_manager) {
        if (type.isNull() || type->isDependentType()) {
            return nullptr;
        }
        const auto* record_ptr = type.getCanonicalType()->getAsCXXRecordDecl();
        if (!record_ptr || !record_ptr->hasDefinition()) {
            return nullptr;
        }
        record_ptr = record_ptr->getDefinition();
        if (record_ptr->isUnion() || record_ptr->isLambda() || !record_ptr->isAggregate()) {
            return nullptr;
        }
        if (source_manager.isInSystemHeader(record_ptr->getLocation())) {
            return nullptr;
        }
        for (const CXXBaseSpecifier& base : record_ptr->bases()) {
            const auto* base_ptr = base.getType()->getAsCXXRecordDecl();
            if (!base_ptr || !base_ptr->hasDefinition() || !base_ptr->isEmpty()) {
                return nullptr;
            }
        }
        bool has_named_field = false;
        for (const FieldDecl* field_ptr : record_ptr->fields()) {
            if (field_ptr->isAnonymousStructOrUnion()) {
                return nullptr;
            }
            if (!field_ptr->isUnnamedBitField()) {
                has_named_field = true;
            }
        }
        return has_named_field ? record_ptr : nullptr;
    }

} // namespace clang::tidy::eats

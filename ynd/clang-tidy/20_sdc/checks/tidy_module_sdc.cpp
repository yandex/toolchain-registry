#include "SdcNoCommentLineSplicingCheck.h"
#include "SdcSmartPointerRawConstructorCheck.h"
#include "bridge_header.h"

#include "taxi_async_use_after_free_check.h"
#include "taxi_coroutine_unsafe_check.h"
#include "taxi_dangling_config_ref_check.h"

#include "ascii_compare_ignore_case_check.h"
#include "missing_reserve_check.h"
#include "uneeded_temporary_string_check.h"
#include "usage_restriction_checks.h"
#include "using_namespace_in_header_check.h"
#include "util_tstring_methods.h"

#include "SdcAlgorithmResultUsedCheck.h"
#include "SdcAssertConstantCheck.h"
#include "SdcAssignmentResultUnusedCheck.h"
#include "SdcBannedIdentifierNameCheck.h"
#include "SdcBannedMainCheck.h"
#include "SdcBitFieldAppropriateTypeCheck.h"
#include "SdcBitwiseOperandsUnsignedCheck.h"
#include "SdcBlockScopeFunctionDeclarationCheck.h"
#include "SdcBlockScopeRedundantParenthesesCheck.h"
#include "SdcBracesAroundStatementsCheck.h"
#include "SdcConsistentTypeAliasCheck.h"
#include "SdcConstParametersCheck.h"
#include "SdcCopyMoveSignaturesCheck.h"
#include "SdcDeleteIncompletePtrCheck.h"
#include "SdcDeprecatedFeaturesCheck.h"
#include "SdcDynamicMemoryAutomaticCheck.h"
#include "SdcEllipsisArgTypeCheck.h"
#include "SdcEmptyThrowInCatchCheck.h"
#include "SdcEnumExplicitUnderlyingTypeCheck.h"
#include "SdcErrnoZeroAssignCheck.h"
#include "SdcEscapeSequenceCheck.h"
#include "SdcExceptionUnfriendlyNoexceptCheck.h"
#include "SdcExplicitExpressionParenthesesCheck.h"
#include "SdcExplicitLambdaCaptureCheck.h"
#include "SdcExplicitSingleArgCtorCheck.h"
#include "SdcExternalArraySizeCheck.h"
#include "SdcFixedWidthTypesCheck.h"
#include "SdcForRangeInitOneCallCheck.h"
#include "SdcForwardingReferenceCheck.h"
#include "SdcFuncTryBlockMemberRefCheck.h"
#include "SdcFunctionToPointerContextCheck.h"
#include "SdcGetenvPointerConstQualifiedCheck.h"
#include "SdcGlobalNamespaceCheck.h"
#include "SdcHeaderIntroductionCheck.h"
#include "SdcIdentifierLeadingUnderscoreCheck.h"
#include "SdcIfElseIfFinalElseCheck.h"
#include "SdcIfEndifSameFileCheck.h"
#include "SdcIfIdentifierDefinedCheck.h"
#include "SdcImplicitEnumConstantUniqueValueCheck.h"
#include "SdcIncludeFilenameCharsCheck.h"
#include "SdcIncludeFormatCheck.h"
#include "SdcIncludeOrderCheck.h"
#include "SdcIncludeWhatYouUseCheck.h"
#include "SdcInitializeBasesCheck.h"
#include "SdcInitializeMembersCheck.h"
#include "SdcInitializeVariablesCheck.h"
#include "SdcInitializerListOnlyConstructorCheck.h"
#include "SdcIntegerLiteralSuffixLongLongCheck.h"
#include "SdcIntegerLiteralSuffixUnsignedCheck.h"
#include "SdcInternalLinkageCheck.h"
#include "SdcInvalidDirectiveCheck.h"
#include "SdcMacroDirectiveInArgCheck.h"
#include "SdcMacroHashHashCheck.h"
#include "SdcMacroMixedUseCheck.h"
#include "SdcMacroParensCheck.h"
#include "SdcConsistentParameterNamesCheck.h"
#include "SdcConsistentNoreturnCheck.h"
#include "SdcSpecializationLocationCheck.h"
#include "SdcNoLocalRecursionCheck.h"
#include "SdcNoCtorDtorDynamicTypeCheck.h"
#include "SdcPredicateSideEffectsCheck.h"
#include "SdcShortCircuitSideEffectsCheck.h"
#include "SdcInvariantConditionCheck.h"
#include "SdcMainCatchAllCheck.h"
#include "SdcMemberAccessCheck.h"
#include "SdcMovedFromStateCheck.h"
#include "SdcNoAddressofOperatorOverloadCheck.h"
#include "SdcNoAdvancedMemoryManagementCheck.h"
#include "SdcNoArithmeticCategoryChangeCheck.h"
#include "SdcNoArrayDecayInCallCheck.h"
#include "SdcNoArrayVariablesCheck.h"
#include "SdcCatchClassByReferenceCheck.h"
#include "SdcNoAsmCheck.h"
#include "SdcNoAtoFunctionsCheck.h"
#include "SdcNoBitFieldsCheck.h"
#include "SdcNoBoolConversionCheck.h"
#include "SdcNoBuiltInUnaryPlusCheck.h"
#include "SdcNoCStyleFunctionalCastsCheck.h"
#include "SdcNoCharacterConversionCheck.h"
#include "SdcNoCharacterFunctionsCheck.h"
#include "SdcNoCommaOperatorCheck.h"
#include "SdcNoConstantUnsignedWrapCheck.h"
#include "SdcNoCsetjmpFacilitiesCheck.h"
#include "SdcNoCsignalFacilitiesCheck.h"
#include "SdcNoCstdargFacilitiesCheck.h"
#include "SdcNoCvQualificationRemovalCastCheck.h"
#include "SdcNoDependentBaseUnqualifiedLookupCheck.h"
#include "SdcNoFunctionLikeMacrosCheck.h"
#include "SdcNoFunctionPointerCastsCheck.h"
#include "SdcNoFunctionTemplateSpecializationCheck.h"
#include "SdcNoFunctionalCastStatementCheck.h"
#include "SdcNoGlobalVariablesCheck.h"
#include "SdcNoGotoCheck.h"
#include "SdcNoImplicitThisCaptureCheck.h"
#include "SdcNoInheritedFunctionConcealingCheck.h"
#include "SdcNoIntEnumVoidPtrToPointerCastCheck.h"
#include "SdcNoIoFunctionsCheck.h"
#include "SdcNoLogicalOperatorOverloadCheck.h"
#include "SdcNoLowercaseLSuffixCheck.h"
#include "SdcNoMacroOperatorsCheck.h"
#include "SdcNoMemFunctionsCheck.h"
#include "SdcNoObjectPointerToIntegralCastCheck.h"
#include "SdcNoOctalConstantsCheck.h"
#include "SdcNoOffsetofCheck.h"
#include "SdcNoPointerExceptionCheck.h"
#include "SdcNoPointerToIntegralCastCheck.h"
#include "SdcNoPragmaCheck.h"
#include "SdcNoReinterpretCastCheck.h"
#include "SdcNoReturnStackAddressCheck.h"
#include "SdcNoSetlocaleGlobalCheck.h"
#include "SdcNoStackAddressAssignCheck.h"
#include "SdcNoStaticLocalVariablesCheck.h"
#include "SdcNoStringFunctionsCheck.h"
#include "SdcNoSystemCheck.h"
#include "SdcNoTerminatingFunctionsCheck.h"
#include "SdcUnusedParametersCheck.h"
#include "SdcNestedCommentsCheck.h"
#include "SdcZeroWidthIdentifierCheck.h"
#include "SdcLiteralSuffixSpacingCheck.h"
#include "SdcLiteralSuffixFormCheck.h"
#include "SdcDoubleUnderscoreCheck.h"
#include "SdcDefinitionsInHeadersCheck.h"
#include "SdcReturnOnAllPathsCheck.h"
#include "SdcOverrideSpecifiersCheck.h"
#include "SdcExpansionToDefinedCheck.h"
#include "SdcNoThrowStackAddressCheck.h"
#include "SdcNoTrigraphSequencesCheck.h"
#include "SdcNoTypeidPolymorphicCheck.h"
#include "SdcNoUnionCheck.h"
#include "SdcNoUnnamedHeaderNamespaceCheck.h"
#include "SdcNoUnscopedEnumCheck.h"
#include "SdcNoUnsignedUnaryMinusCheck.h"
#include "SdcNoVariableShadowingCheck.h"
#include "SdcNoVectorBoolCheck.h"
#include "SdcNoVirtualInheritanceCheck.h"
#include "SdcNumericAssignmentCheck.h"
#include "SdcPairedGlobalDeleteCheck.h"
#include "SdcOverrideDefaultArgCheck.h"
#include "SdcPointerIndirectionCheck.h"
#include "SdcPragmaOnceCheck.h"
#include "SdcRefQualifiedReturnCheck.h"
#include "SdcReservedNamespaceDefinitionCheck.h"
#include "SdcReturnValueUsedCheck.h"
#include "SdcSignedOneBitBitFieldCheck.h"
#include "SdcSimpleForCheck.h"
#include "SdcSingleVariableDeclarationCheck.h"
#include "SdcSpecialMemberFunctionsCheck.h"
#include "SdcStdMoveNonConstLvalueCheck.h"
#include "SdcStringLiteralConcatenationCheck.h"
#include "SdcSwitchStructureCheck.h"
#include "SdcSymmetricalOperatorsCheck.h"
#include "SdcTerminatedEscapeSequenceCheck.h"
#include "SdcUndefSameFileCheck.h"
#include "SdcUnreachableCodeCheck.h"
#include "SdcUnscopedEnumNumericUseCheck.h"
#include "SdcUnusedTypesCheck.h"
#include "SdcUnusedVariablesCheck.h"
#include "SdcUseNullptrCheck.h"
#include "SdcVirtualAndNonVirtualBaseCheck.h"
#include "SdcVirtualBaseCastViaDynamicCheck.h"
#include "SdcVirtualFinalNonOverrideCheck.h"
#include "SdcVirtualPMFNullCompareCheck.h"
#include "SdcVolatileAppropriateCheck.h"



using namespace clang::ast_matchers;

namespace clang::tidy::arcadia {
class ArcadiaModule : public ClangTidyModule {
public:
    void addCheckFactories(ClangTidyCheckFactories& CheckFactories) override {
        CheckFactories.registerCheck<misc::TaxiCoroutineUnsafeCheck>("arcadia-taxi-coroutine-unsafe");
        CheckFactories.registerCheck<misc::TaxiDanglingConfigRefCheck>("arcadia-taxi-dangling-config-ref");
        CheckFactories.registerCheck<bugprone::TaxiAsyncUseAfterFreeCheck>("arcadia-taxi-async-use-after-free");

        // IGNF-1863
        CheckFactories.registerCheck<TypeidNameRestrictionCheck>("arcadia-typeid-name-restriction");
        CheckFactories.registerCheck<AsciiCompareIgnoreCaseCheck>("arcadia-ascii-compare-ignorecase");
        CheckFactories.registerCheck<MissingReserveCheck>("arcadia-missing-reserve");
        CheckFactories.registerCheck<UnneededTemporaryStringCheck>("arcadia-unneeded-temporary-string");
        CheckFactories.registerCheck<UsingNamespaceInHeaderCheck>("arcadia-using-namespace-in-header");
        CheckFactories.registerCheck<UtilTStringUpperCaseMethodsCheck>("arcadia-util-tstring-methods");

        CheckFactories.registerCheck<sdc::SdcAlgorithmResultUsedCheck>("sdc-algorithm-result-used");
        CheckFactories.registerCheck<sdc::SdcAssertConstantCheck>("sdc-assert-constant");
        CheckFactories.registerCheck<sdc::SdcAssignmentResultUnusedCheck>("sdc-assignment-result-unused");
        CheckFactories.registerCheck<sdc::SdcBannedIdentifierNameCheck>("sdc-banned-identifier-name");
        CheckFactories.registerCheck<sdc::SdcBannedMainCheck>("sdc-banned-main");
        CheckFactories.registerCheck<sdc::SdcBitFieldAppropriateTypeCheck>("sdc-bit-field-appropriate-type");
        CheckFactories.registerCheck<sdc::SdcBitwiseOperandsUnsignedCheck>("sdc-bitwise-operands-unsigned");
        CheckFactories.registerCheck<sdc::SdcBlockScopeFunctionDeclarationCheck>("sdc-block-scope-function-declaration");
        CheckFactories.registerCheck<sdc::SdcBlockScopeRedundantParenthesesCheck>("sdc-block-scope-redundant-parentheses");
        CheckFactories.registerCheck<sdc::SdcBracesAroundStatementsCheck>("sdc-braces-around-statements");
        CheckFactories.registerCheck<sdc::SdcConsistentTypeAliasCheck>("sdc-consistent-type-alias");
        CheckFactories.registerCheck<sdc::SdcConstParametersCheck>("sdc-const-parameters");
        CheckFactories.registerCheck<sdc::SdcCopyMoveSignaturesCheck>("sdc-copy-move-signatures");
        CheckFactories.registerCheck<sdc::SdcDeleteIncompletePtrCheck>("sdc-delete-incomplete-ptr");
        CheckFactories.registerCheck<sdc::SdcDeprecatedFeaturesCheck>("sdc-deprecated-features");
        CheckFactories.registerCheck<sdc::SdcDynamicMemoryAutomaticCheck>("sdc-dynamic-memory-automatic");
        CheckFactories.registerCheck<sdc::SdcEllipsisArgTypeCheck>("sdc-ellipsis-arg-type");
        CheckFactories.registerCheck<sdc::SdcEmptyThrowInCatchCheck>("sdc-empty-throw-in-catch");
        CheckFactories.registerCheck<sdc::SdcEnumExplicitUnderlyingTypeCheck>("sdc-enum-explicit-underlying-type");
        CheckFactories.registerCheck<sdc::SdcErrnoZeroAssignCheck>("sdc-errno-zero-assign");
        CheckFactories.registerCheck<sdc::SdcEscapeSequenceCheck>("sdc-escape-sequence");
        CheckFactories.registerCheck<sdc::SdcExceptionUnfriendlyNoexceptCheck>("sdc-exception-unfriendly-noexcept");
        CheckFactories.registerCheck<sdc::SdcExplicitExpressionParenthesesCheck>("sdc-explicit-expression-parentheses");
        CheckFactories.registerCheck<sdc::SdcExplicitLambdaCaptureCheck>("sdc-explicit-lambda-capture");
        CheckFactories.registerCheck<sdc::SdcExplicitSingleArgCtorCheck>("sdc-explicit-single-arg-ctor");
        CheckFactories.registerCheck<sdc::SdcExternalArraySizeCheck>("sdc-external-array-size");
        CheckFactories.registerCheck<sdc::SdcFixedWidthTypesCheck>("sdc-fixed-width-types");
        CheckFactories.registerCheck<sdc::SdcForRangeInitOneCallCheck>("sdc-for-range-init-one-call");
        CheckFactories.registerCheck<sdc::SdcForwardingReferenceCheck>("sdc-forwarding-reference");
        CheckFactories.registerCheck<sdc::SdcFuncTryBlockMemberRefCheck>("sdc-func-try-block-member-ref");
        CheckFactories.registerCheck<sdc::SdcFunctionToPointerContextCheck>("sdc-function-to-pointer-context");
        CheckFactories.registerCheck<sdc::SdcGetenvPointerConstQualifiedCheck>("sdc-getenv-pointer-const-qualified");
        CheckFactories.registerCheck<sdc::SdcGlobalNamespaceCheck>("sdc-global-namespace");
        CheckFactories.registerCheck<sdc::SdcHeaderIntroductionCheck>("sdc-header-introduction");
        CheckFactories.registerCheck<sdc::SdcIdentifierLeadingUnderscoreCheck>("sdc-identifier-leading-underscore");
        CheckFactories.registerCheck<sdc::SdcIfElseIfFinalElseCheck>("sdc-if-else-if-final-else");
        CheckFactories.registerCheck<sdc::SdcIfEndifSameFileCheck>("sdc-if-endif-same-file");
        CheckFactories.registerCheck<sdc::SdcIfIdentifierDefinedCheck>("sdc-if-identifier-defined");
        CheckFactories.registerCheck<sdc::SdcImplicitEnumConstantUniqueValueCheck>("sdc-implicit-enum-constant-unique-value");
        CheckFactories.registerCheck<sdc::SdcIncludeFilenameCharsCheck>("sdc-include-filename-chars");
        CheckFactories.registerCheck<sdc::SdcIncludeFormatCheck>("sdc-include-format");
        CheckFactories.registerCheck<sdc::SdcIncludeOrderCheck>("sdc-include-order");
        CheckFactories.registerCheck<sdc::SdcIncludeWhatYouUseCheck>("sdc-include-what-you-use");
        CheckFactories.registerCheck<sdc::SdcInitializeBasesCheck>("sdc-initialize-bases");
        CheckFactories.registerCheck<sdc::SdcInitializeMembersCheck>("sdc-initialize-members");
        CheckFactories.registerCheck<sdc::SdcInitializeVariablesCheck>("sdc-initialize-variables");
        CheckFactories.registerCheck<sdc::SdcInitializerListOnlyConstructorCheck>("sdc-initializer-list-only-constructor");
        CheckFactories.registerCheck<sdc::SdcIntegerLiteralSuffixLongLongCheck>("sdc-integer-literal-suffix-longlong");
        CheckFactories.registerCheck<sdc::SdcIntegerLiteralSuffixUnsignedCheck>("sdc-integer-literal-suffix-unsigned");
        CheckFactories.registerCheck<sdc::SdcInternalLinkageCheck>("sdc-internal-linkage");
        CheckFactories.registerCheck<sdc::SdcInvalidDirectiveCheck>("sdc-invalid-directive");
        CheckFactories.registerCheck<sdc::SdcMacroDirectiveInArgCheck>("sdc-macro-directive-in-arg");
        CheckFactories.registerCheck<sdc::SdcMacroHashHashCheck>("sdc-macro-hash-hash");
        CheckFactories.registerCheck<sdc::SdcMacroMixedUseCheck>("sdc-macro-mixed-use");
        CheckFactories.registerCheck<sdc::SdcMacroParensCheck>("sdc-macro-parens");
        CheckFactories.registerCheck<sdc::SdcConsistentParameterNamesCheck>("sdc-consistent-parameter-names");
        CheckFactories.registerCheck<sdc::SdcConsistentNoreturnCheck>("sdc-consistent-noreturn");
        CheckFactories.registerCheck<sdc::SdcSpecializationLocationCheck>("sdc-specialization-location");
        CheckFactories.registerCheck<sdc::SdcNoLocalRecursionCheck>("sdc-no-local-recursion");
        CheckFactories.registerCheck<sdc::SdcNoCtorDtorDynamicTypeCheck>("sdc-no-ctor-dtor-dynamic-type");
        CheckFactories.registerCheck<sdc::SdcPredicateSideEffectsCheck>("sdc-predicate-side-effects");
        CheckFactories.registerCheck<sdc::SdcShortCircuitSideEffectsCheck>("sdc-short-circuit-side-effects");
        CheckFactories.registerCheck<sdc::SdcInvariantConditionCheck>("sdc-invariant-condition");
        CheckFactories.registerCheck<sdc::SdcMainCatchAllCheck>("sdc-main-catch-all");
        CheckFactories.registerCheck<sdc::SdcMemberAccessCheck>("sdc-member-access");
        CheckFactories.registerCheck<sdc::SdcMovedFromStateCheck>("sdc-moved-from-state");
        CheckFactories.registerCheck<sdc::SdcNoAddressofOperatorOverloadCheck>("sdc-no-addressof-operator-overload");
        CheckFactories.registerCheck<sdc::SdcNoAdvancedMemoryManagementCheck>("sdc-no-advanced-memory-management");
        CheckFactories.registerCheck<sdc::SdcNoArithmeticCategoryChangeCheck>("sdc-no-arithmetic-category-change");
        CheckFactories.registerCheck<sdc::SdcNoArrayDecayInCallCheck>("sdc-no-array-decay-in-call");
        CheckFactories.registerCheck<sdc::SdcNoArrayVariablesCheck>("sdc-no-array-variables");
        CheckFactories.registerCheck<sdc::SdcCatchClassByReferenceCheck>("sdc-catch-class-by-reference");
        CheckFactories.registerCheck<sdc::SdcNoAsmCheck>("sdc-no-asm");
        CheckFactories.registerCheck<sdc::SdcNoAtoFunctionsCheck>("sdc-no-ato-functions");
        CheckFactories.registerCheck<sdc::SdcNoBitFieldsCheck>("sdc-no-bit-fields");
        CheckFactories.registerCheck<sdc::SdcNoBoolConversionCheck>("sdc-no-bool-conversion");
        CheckFactories.registerCheck<sdc::SdcNoBuiltInUnaryPlusCheck>("sdc-no-built-in-unary-plus");
        CheckFactories.registerCheck<sdc::SdcNoCStyleFunctionalCastsCheck>("sdc-no-cstyle-functional-casts");
        CheckFactories.registerCheck<sdc::SdcNoCharacterConversionCheck>("sdc-no-character-conversion");
        CheckFactories.registerCheck<sdc::SdcNoCharacterFunctionsCheck>("sdc-no-character-functions");
        CheckFactories.registerCheck<sdc::SdcNoCommaOperatorCheck>("sdc-no-comma-operator");
        CheckFactories.registerCheck<sdc::SdcNoConstantUnsignedWrapCheck>("sdc-no-constant-unsigned-wrap");
        CheckFactories.registerCheck<sdc::SdcNoCsetjmpFacilitiesCheck>("sdc-no-csetjmp-facilities");
        CheckFactories.registerCheck<sdc::SdcNoCsignalFacilitiesCheck>("sdc-no-csignal-facilities");
        CheckFactories.registerCheck<sdc::SdcNoCstdargFacilitiesCheck>("sdc-no-cstdarg-facilities");
        CheckFactories.registerCheck<sdc::SdcNoCvQualificationRemovalCastCheck>("sdc-no-cv-qualification-removal-cast");
        CheckFactories.registerCheck<sdc::SdcNoDependentBaseUnqualifiedLookupCheck>("sdc-no-dependent-base-unqualified-lookup");
        CheckFactories.registerCheck<sdc::SdcNoFunctionLikeMacrosCheck>("sdc-no-function-like-macros");
        CheckFactories.registerCheck<sdc::SdcNoFunctionPointerCastsCheck>("sdc-no-function-pointer-casts");
        CheckFactories.registerCheck<sdc::SdcNoFunctionTemplateSpecializationCheck>("sdc-no-function-template-specialization");
        CheckFactories.registerCheck<sdc::SdcNoFunctionalCastStatementCheck>("sdc-no-functional-cast-statement");
        CheckFactories.registerCheck<sdc::SdcNoGlobalVariablesCheck>("sdc-no-global-variables");
        CheckFactories.registerCheck<sdc::SdcNoGotoCheck>("sdc-no-goto");
        CheckFactories.registerCheck<sdc::SdcNoGotoCheck>("sdc-goto-enclosure");
        CheckFactories.registerCheck<sdc::SdcNoImplicitThisCaptureCheck>("sdc-no-implicit-this-capture");
        CheckFactories.registerCheck<sdc::SdcNoInheritedFunctionConcealingCheck>("sdc-no-inherited-function-concealing");
        CheckFactories.registerCheck<sdc::SdcNoIntEnumVoidPtrToPointerCastCheck>("sdc-no-int-enum-voidptr-to-pointer-cast");
        CheckFactories.registerCheck<sdc::SdcNoIoFunctionsCheck>("sdc-no-io-functions");
        CheckFactories.registerCheck<sdc::SdcNoLogicalOperatorOverloadCheck>("sdc-no-logical-operator-overload");
        CheckFactories.registerCheck<sdc::SdcNoLowercaseLSuffixCheck>("sdc-no-lowercase-l-suffix");
        CheckFactories.registerCheck<sdc::SdcNoMacroOperatorsCheck>("sdc-no-macro-operators");
        CheckFactories.registerCheck<sdc::SdcNoMemFunctionsCheck>("sdc-no-mem-functions");
        CheckFactories.registerCheck<sdc::SdcNoObjectPointerToIntegralCastCheck>("sdc-no-object-pointer-to-integral-cast");
        CheckFactories.registerCheck<sdc::SdcNoOctalConstantsCheck>("sdc-no-octal-constants");
        CheckFactories.registerCheck<sdc::SdcNoOffsetofCheck>("sdc-no-offsetof");
        CheckFactories.registerCheck<sdc::SdcNoPointerExceptionCheck>("sdc-no-pointer-exception");
        CheckFactories.registerCheck<sdc::SdcNoPointerToIntegralCastCheck>("sdc-no-pointer-to-integral-cast");
        CheckFactories.registerCheck<sdc::SdcNoCommentLineSplicingCheck>("sdc-no-comment-line-splicing");
        CheckFactories.registerCheck<sdc::SdcSmartPointerRawConstructorCheck>("sdc-smart-pointer-raw-constructor");
        CheckFactories.registerCheck<sdc::SdcNoPragmaCheck>("sdc-no-pragma");
        CheckFactories.registerCheck<sdc::SdcNoReinterpretCastCheck>("sdc-no-reinterpret-cast");
        CheckFactories.registerCheck<sdc::SdcNoReturnStackAddressCheck>("sdc-no-return-stack-address");
        CheckFactories.registerCheck<sdc::SdcNoSetlocaleGlobalCheck>("sdc-no-setlocale-global");
        CheckFactories.registerCheck<sdc::SdcNoStackAddressAssignCheck>("sdc-no-stack-address-assign");
        CheckFactories.registerCheck<sdc::SdcNoStaticLocalVariablesCheck>("sdc-no-static-local-variables");
        CheckFactories.registerCheck<sdc::SdcNoStringFunctionsCheck>("sdc-no-string-functions");
        CheckFactories.registerCheck<sdc::SdcNoSystemCheck>("sdc-no-system");
        CheckFactories.registerCheck<sdc::SdcNoTerminatingFunctionsCheck>("sdc-no-terminating-functions");
        CheckFactories.registerCheck<sdc::SdcUnusedParametersCheck>("sdc-unused-parameters");
        CheckFactories.registerCheck<sdc::SdcNestedCommentsCheck>("sdc-nested-comments");
        CheckFactories.registerCheck<sdc::SdcZeroWidthIdentifierCheck>("sdc-zero-width-identifier");
        CheckFactories.registerCheck<sdc::SdcLiteralSuffixSpacingCheck>("sdc-literal-suffix-spacing");
        CheckFactories.registerCheck<sdc::SdcLiteralSuffixFormCheck>("sdc-literal-suffix-form");
        CheckFactories.registerCheck<sdc::SdcDoubleUnderscoreCheck>("sdc-double-underscore");
        CheckFactories.registerCheck<sdc::SdcDefinitionsInHeadersCheck>("sdc-definitions-in-headers");
        CheckFactories.registerCheck<sdc::SdcReturnOnAllPathsCheck>("sdc-return-on-all-paths");
        CheckFactories.registerCheck<sdc::SdcOverrideSpecifiersCheck>("sdc-override-specifiers");
        CheckFactories.registerCheck<sdc::SdcExpansionToDefinedCheck>("sdc-expansion-to-defined");
        CheckFactories.registerCheck<sdc::SdcNoThrowStackAddressCheck>("sdc-no-throw-stack-address");
        CheckFactories.registerCheck<sdc::SdcNoTrigraphSequencesCheck>("sdc-no-trigraph-sequences");
        CheckFactories.registerCheck<sdc::SdcNoTypeidPolymorphicCheck>("sdc-no-typeid-polymorphic");
        CheckFactories.registerCheck<sdc::SdcNoUnionCheck>("sdc-no-union");
        CheckFactories.registerCheck<sdc::SdcNoUnnamedHeaderNamespaceCheck>("sdc-no-unnamed-header-namespace");
        CheckFactories.registerCheck<sdc::SdcNoUnscopedEnumCheck>("sdc-no-unscoped-enum");
        CheckFactories.registerCheck<sdc::SdcNoUnsignedUnaryMinusCheck>("sdc-no-unsigned-unary-minus");
        CheckFactories.registerCheck<sdc::SdcNoVariableShadowingCheck>("sdc-no-variable-shadowing");
        CheckFactories.registerCheck<sdc::SdcNoVectorBoolCheck>("sdc-no-vector-bool");
        CheckFactories.registerCheck<sdc::SdcNoVirtualInheritanceCheck>("sdc-no-virtual-inheritance");
        CheckFactories.registerCheck<sdc::SdcNumericAssignmentCheck>("sdc-numeric-assignment");
        CheckFactories.registerCheck<sdc::SdcPairedGlobalDeleteCheck>("sdc-paired-global-delete");
        CheckFactories.registerCheck<sdc::SdcOverrideDefaultArgCheck>("sdc-override-default-arg");
        CheckFactories.registerCheck<sdc::SdcPointerIndirectionCheck>("sdc-pointer-indirection");
        CheckFactories.registerCheck<sdc::SdcPragmaOnceCheck>("sdc-pragma-once");
        CheckFactories.registerCheck<sdc::SdcRefQualifiedReturnCheck>("sdc-ref-qualified-return");
        CheckFactories.registerCheck<sdc::SdcReservedNamespaceDefinitionCheck>("sdc-reserved-namespace-definition");
        CheckFactories.registerCheck<sdc::SdcReturnValueUsedCheck>("sdc-return-value-used");
        CheckFactories.registerCheck<sdc::SdcSignedOneBitBitFieldCheck>("sdc-signed-one-bit-bit-field");
        CheckFactories.registerCheck<sdc::SdcSimpleForCheck>("sdc-simple-for");
        CheckFactories.registerCheck<sdc::SdcSingleVariableDeclarationCheck>("sdc-single-variable-declaration");
        CheckFactories.registerCheck<sdc::SdcSpecialMemberFunctionsCheck>("sdc-special-member-functions");
        CheckFactories.registerCheck<sdc::SdcStdMoveNonConstLvalueCheck>("sdc-std-move-non-const-lvalue");
        CheckFactories.registerCheck<sdc::SdcStringLiteralConcatenationCheck>("sdc-string-literal-concatenation");
        CheckFactories.registerCheck<sdc::SdcSwitchStructureCheck>("sdc-switch-structure");
        CheckFactories.registerCheck<sdc::SdcSymmetricalOperatorsCheck>("sdc-symmetrical-operators");
        CheckFactories.registerCheck<sdc::SdcTerminatedEscapeSequenceCheck>("sdc-terminated-escape-sequence");
        CheckFactories.registerCheck<sdc::SdcUndefSameFileCheck>("sdc-undef-same-file");
        CheckFactories.registerCheck<sdc::SdcUnreachableCodeCheck>("sdc-unreachable-code");
        CheckFactories.registerCheck<sdc::SdcUnscopedEnumNumericUseCheck>("sdc-no-unscoped-enum-numeric-use");
        CheckFactories.registerCheck<sdc::SdcUnusedTypesCheck>("sdc-unused-types");
        CheckFactories.registerCheck<sdc::SdcUnusedVariablesCheck>("sdc-unused-variables");
        CheckFactories.registerCheck<sdc::SdcUseNullptrCheck>("sdc-use-nullptr");
        CheckFactories.registerCheck<sdc::SdcVirtualAndNonVirtualBaseCheck>("sdc-virtual-and-nonvirtual-base");
        CheckFactories.registerCheck<sdc::SdcVirtualBaseCastViaDynamicCheck>("sdc-virtual-base-cast-via-dynamic");
        CheckFactories.registerCheck<sdc::SdcVirtualFinalNonOverrideCheck>("sdc-virtual-final-non-override");
        CheckFactories.registerCheck<sdc::SdcVirtualPMFNullCompareCheck>("sdc-virtual-pmf-null-compare");
        CheckFactories.registerCheck<sdc::SdcVolatileAppropriateCheck>("sdc-volatile-appropriate");
    }
};

// Register the ArcadiaTidyModule using this statically initialized variable.
static ClangTidyModuleRegistry::Add<ArcadiaModule> X("arcadia-module", "Adds Arcadia specific lint checks.");

}  // namespace clang::tidy::arcadia

namespace clang::tidy {
// This anchor is used to force the linker to link in the generated object file
// and thus register the YandexModule.
volatile int YandexModuleAnchorSource = 0;
}  // namespace clang::tidy

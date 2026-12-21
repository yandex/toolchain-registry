#ifndef CTU_EXTRACTOR_BASELINE_H
#define CTU_EXTRACTOR_BASELINE_H

#include "clang/AST/ASTContext.h"
#include "llvm/ADT/StringRef.h"

bool isIntentionalBooleanCondition(const clang::Expr *condition);
bool isLiteralZero(const clang::Expr *expression);
bool isMacroSwitchWrapper(const clang::SwitchStmt *statement, const clang::SourceManager &sm);
void emitBaselineCandidate(clang::ASTContext &ctx, llvm::StringRef rule,
                           clang::SourceLocation loc, llvm::StringRef reason,
                           bool coverageGap = false, const clang::Expr *read = nullptr,
                           const clang::FunctionDecl *effectCallee = nullptr);
// Resolve only direct calls or immutable function pointers initialized by an
// exact function address. Mutable/externally supplied target sets stay unknown.
const clang::FunctionDecl *exactFunctionPointerTarget(const clang::VarDecl *var);
const clang::FunctionDecl *exactDirectCallee(const clang::CallExpr *call);
// Return-value initialization only: no purity, range or input-memory claim.
bool hasDefinedMathReturn(const clang::FunctionDecl *function, clang::ASTContext &ctx);
void emitPositiveWitness(clang::ASTContext &ctx, llvm::StringRef rule,
                         llvm::StringRef kind, clang::SourceLocation location,
                         clang::SourceLocation evidence, llvm::StringRef detail = "");
bool collectPositiveWitnessFacts(clang::ASTContext &ctx);
void collectMemoryBaselineFacts(clang::ASTContext &ctx);
void collectSemanticBaselineFacts(clang::ASTContext &ctx);

#endif

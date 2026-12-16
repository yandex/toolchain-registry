#include "SdcNumericAssignmentCheck.h"
#include "clang/AST/ASTContext.h"
#include "clang/AST/Decl.h"
#include "clang/AST/DeclCXX.h"
#include "clang/AST/DeclTemplate.h"
#include "clang/AST/Expr.h"
#include "clang/AST/ExprCXX.h"
#include "clang/AST/Stmt.h"
#include "clang/ASTMatchers/ASTMatchFinder.h"
#include "llvm/ADT/APSInt.h"

using namespace clang::ast_matchers;

namespace clang {
    namespace tidy {
        namespace sdc {

            namespace {

                enum class NumCat { Signed, Unsigned, Floating, NonNumeric };

                bool isCharacter(QualType T) {
                    const auto* BT = T->getAs<BuiltinType>();
                    if (!BT) return false;
                    switch (BT->getKind()) {
                        case BuiltinType::Char_S:
                        case BuiltinType::Char_U:
                        case BuiltinType::WChar_S:
                        case BuiltinType::WChar_U:
                        case BuiltinType::Char8:
                        case BuiltinType::Char16:
                        case BuiltinType::Char32:
                            return true;
                        default:
                            return false;
                    }
                }

                NumCat classify(QualType T) {
                    T = T.getCanonicalType().getUnqualifiedType();
                    if (const auto* ET = T->getAs<EnumType>()) {
                        // An inferred underlying integer type does not make the enum numeric.
                        if (!ET->getDecl()->isFixed()) return NumCat::NonNumeric;
                    }
                    if (T->isBooleanType()) return NumCat::NonNumeric;
                    if (isCharacter(T)) return NumCat::NonNumeric;
                    if (T->isFloatingType()) return NumCat::Floating;
                    if (T->isUnsignedIntegerType()) return NumCat::Unsigned;
                    if (T->isSignedIntegerType()) return NumCat::Signed;
                    return NumCat::NonNumeric;
                }

                unsigned bitSize(QualType T, ASTContext& Ctx) {
                    return static_cast<unsigned>(Ctx.getTypeSize(T));
                }

                bool isWideningSource(const Expr* E) {
                    if (!E) return false;
                    const Expr* Stripped = E->IgnoreParenImpCasts();
                    return isa<DeclRefExpr>(Stripped) ||
                           isa<MemberExpr>(Stripped);
                }

                bool intConstFits(const Expr* E, QualType Target,
                                  ASTContext& Ctx) {
                    Expr::EvalResult R;
                    if (!E->EvaluateAsInt(R, Ctx)) return false;
                    // Per rule 3a, an integer constant may target any numeric
                    // type with a range large enough to represent the value;
                    // for a floating target, the rule explicitly allows the
                    // value even if not exactly representable.
                    if (Target->isFloatingType()) return true;
                    if (!Target->isIntegerType()) return false;
                    llvm::APSInt V = R.Val.getInt();
                    unsigned TBits = bitSize(Target, Ctx);
                    bool TUnsigned = Target->isUnsignedIntegerType();
                    if (TUnsigned) {
                        if (V.isNegative()) return false;
                        // Value fits if its unsigned representation needs
                        // <= TBits bits.
                        return V.getActiveBits() <= TBits;
                    } else {
                        // Signed target: value range is
                        // [-(2^(TBits-1)), 2^(TBits-1) - 1].
                        return V.getSignificantBits() <= TBits;
                    }
                }

                // Same type at the rule's "shall have the same type"
                // granularity. We compare canonical, unqualified types.
                bool sameType(QualType A, QualType B) {
                    return A.getCanonicalType().getUnqualifiedType() ==
                           B.getCanonicalType().getUnqualifiedType();
                }

                // ---------- overload-independence -----------

                // Default arguments and the implicit object of operator() are
                // represented as arguments in Clang's AST.
                unsigned writtenArgumentCount(const CallExpr* Call,
                                              const CXXMethodDecl* Method) {
                    unsigned Count = Call->getNumArgs();
                    while (Count && isa<CXXDefaultArgExpr>(Call->getArg(Count - 1)))
                        --Count;
                    if (isa<CXXOperatorCallExpr>(Call) &&
                        Method->isImplicitObjectMemberFunction())
                        --Count;
                    return Count;
                }

                bool argIsOverloadIndependent(const CallExpr* Call,
                                              unsigned ArgIdx) {
                    const auto* Method = dyn_cast_or_null<CXXMethodDecl>(Call->getDirectCallee());
                    if (!Call->getDirectCallee()) return true;
                    if (!Method) return false;

                    const Expr* Callee = Call->getCallee()->IgnoreParenImpCasts();
                    const NamedDecl* Found = Method;
                    if (const auto* Member = dyn_cast<MemberExpr>(Callee)) {
                        if (Member->isImplicitAccess() && !Member->hasQualifier() &&
                            Method->getOverloadedOperator() != OO_Call)
                            return false;
                        Found = Member->getFoundDecl().getDecl();
                    } else if (const auto* Ref = dyn_cast<DeclRefExpr>(Callee)) {
                        if (!Ref->hasQualifier() && Method->getOverloadedOperator() != OO_Call)
                            return false;
                        Found = Ref->getFoundDecl();
                    } else {
                        return false;
                    }

                    const unsigned Arity = writtenArgumentCount(Call, Method);
                    const QualType Selected = Method->getParamDecl(ArgIdx)->getType();
                    for (const NamedDecl* D : Found->getDeclContext()->lookup(Method->getDeclName())) {
                        D = D->getUnderlyingDecl();
                        const auto* Template = dyn_cast<FunctionTemplateDecl>(D);
                        const auto* F = Template ? Template->getTemplatedDecl() : dyn_cast<FunctionDecl>(D);
                        if (!F || F->isDeleted() || Arity < F->getMinRequiredArguments())
                            continue;
                        const bool HasPack = llvm::any_of(F->parameters(), [](const ParmVarDecl* P) {
                            return P->isParameterPack();
                        });
                        if (!F->isVariadic() && !HasPack && Arity > F->getNumParams())
                            continue;
                        if (ArgIdx >= F->getNumParams() ||
                            !sameType(Selected, F->getParamDecl(ArgIdx)->getType()))
                            return false;
                    }
                    return true;
                }

                // ---------- constructor widening exception -----------

                // Returns true if RD has exactly one non-copy/move ctor that
                // takes a single argument and IT IS Ctor. Used to gate the
                // "constructor widening" exception.
                bool isSoleSingleArgCtor(const CXXConstructorDecl* Ctor) {
                    if (!Ctor) return false;
                    const CXXRecordDecl* RD = Ctor->getParent();
                    if (!RD) return false;
                    RD = RD->getDefinition();
                    if (!RD) return false;
                    unsigned Count = 0;
                    bool Found = false;
                    for (const CXXConstructorDecl* C : RD->ctors()) {
                        if (C->isCopyOrMoveConstructor()) continue;
                        // Callable with a single argument means at least one
                        // required parameter and the rest defaulted, with
                        // total arity at least 1.
                        unsigned Min = C->getMinRequiredArguments();
                        unsigned Max = C->getNumParams();
                        if (Min <= 1 && Max >= 1) {
                            ++Count;
                            if (C->getCanonicalDecl() ==
                                Ctor->getCanonicalDecl()) {
                                Found = true;
                            }
                        }
                    }
                    return Found && Count == 1;
                }

            } // namespace

            SdcNumericAssignmentCheck::SdcNumericAssignmentCheck(
                StringRef Name, ClangTidyContext* Context)
                : ClangTidyCheck(Name, Context)
            {
            }

            void SdcNumericAssignmentCheck::registerMatchers(MatchFinder* Finder) {
                Finder->addMatcher(
                    varDecl(unless(isExpansionInSystemHeader()),
                            hasInitializer(expr().bind("init")))
                        .bind("var"),
                    this);
                Finder->addMatcher(
                    binaryOperator(unless(isExpansionInSystemHeader()),
                                   hasOperatorName("="))
                        .bind("assign"),
                    this);
                Finder->addMatcher(
                    returnStmt(unless(isExpansionInSystemHeader()),
                               hasReturnValue(expr().bind("retval")))
                        .bind("ret"),
                    this);
                Finder->addMatcher(
                    callExpr(unless(isExpansionInSystemHeader())).bind("call"),
                    this);
                Finder->addMatcher(initListExpr(unless(isExpansionInSystemHeader())).bind("aggregate"), this);
                Finder->addMatcher(switchStmt(unless(isExpansionInSystemHeader())).bind("switch"), this);
                Finder->addMatcher(
                    cxxConstructExpr(unless(isExpansionInSystemHeader()))
                        .bind("ctor"),
                    this);
            }

            namespace {

                struct Report {
                    SourceLocation Loc;
                    std::string Msg;
                };

                // Apply the "all other assignments" rules (clauses 1-3) for a
                // source expression and a target type. AllowNonIdWiden is set
                // by the constructor-widening exception.
                void checkGeneralAssignment(const Expr* Src, QualType Dst,
                                            ASTContext& Ctx,
                                            ClangTidyCheck& Check,
                                            const char* ContextLabel,
                                            bool AllowNonIdWiden = false) {
                    if (!Src) return;
                    // ParenListExpr is a placeholder for T x(args...) in
                    // uninstantiated templates.  The dependency guards below
                    // catch most cases, but when the args are concrete (e.g.
                    // T tmp(std::move(concreteVal))) the ParenListExpr may not
                    // be flagged as type-dependent even though T is — leading
                    // to a crash when we try to inspect its unresolved type.
                    // Skip unconditionally; the instantiated CXXConstructExpr
                    // is handled separately.
                    if (isa<ParenListExpr>(Src)) return;
                    // In an uninstantiated template, initializers/operands can
                    // be dependent placeholders (e.g. ParenListExpr for
                    // `T a2(args)`) whose type is unresolved/null. Dereferencing
                    // such a type crashes; defer to the instantiation, which is
                    // re-matched with concrete types.
                    if (Src->isTypeDependent() || Src->isValueDependent()) return;
                    if (Dst.isNull() || Dst->isDependentType()) return;
                    QualType RawSrcTy = Src->IgnoreImpCasts()->getType();
                    if (RawSrcTy.isNull()) return;
                    QualType SrcT = RawSrcTy.getCanonicalType()
                                        .getUnqualifiedType();
                    QualType DstT =
                        Dst.getCanonicalType().getUnqualifiedType();
                    if (sameType(SrcT, DstT)) return;
                    NumCat SC = classify(SrcT);
                    NumCat DC = classify(DstT);
                    if (SC == NumCat::NonNumeric || DC == NumCat::NonNumeric) {
                        return;
                    }
                    // Rule 3: integer constant that fits.
                    if (intConstFits(Src->IgnoreImpCasts(), DstT, Ctx)) return;
                    // Same category and signedness?
                    if (SC == DC) {
                        unsigned SS = bitSize(SrcT, Ctx);
                        unsigned DS = bitSize(DstT, Ctx);
                        if (SS == DS) return; // already same type at this point
                        if (SS < DS) {
                            // Widening: per rule 2, an identifier or class member access is permitted.
                            if (AllowNonIdWiden ||
                                isWideningSource(Src)) {
                                return;
                            }
                            Check.diag(
                                Src->getExprLoc(),
                                "implicit widening of a non-id-expression "
                                "from %0 to %1 in %2; widening is permitted "
                                "only from an id-expression or a class member access")
                                << Src->IgnoreImpCasts()->getType() << Dst
                                << ContextLabel;
                            return;
                        }
                        // Narrowing.
                        Check.diag(Src->getExprLoc(),
                                   "implicit narrowing from %0 to %1 in %2")
                            << Src->IgnoreImpCasts()->getType() << Dst
                            << ContextLabel;
                        return;
                    }
                    // Different numeric category or signedness.
                    Check.diag(Src->getExprLoc(),
                               "implicit conversion from %0 to %1 in %2 "
                               "changes type category or signedness")
                        << Src->IgnoreImpCasts()->getType() << Dst
                        << ContextLabel;
                }

                void checkCallArg(const CallExpr* CE, unsigned ArgIdx,
                                  const Expr* Arg, QualType ParamTy,
                                  bool Variadic, ASTContext& Ctx,
                                  ClangTidyCheck& Check) {
                    if (!Arg) return;
                    // Skip dependent operands in uninstantiated templates (see
                    // checkGeneralAssignment); their types are unresolved.
                    if (Arg->isTypeDependent() || Arg->isValueDependent()) return;
                    QualType RawArgTy = Arg->IgnoreImpCasts()->getType();
                    if (RawArgTy.isNull()) return;
                    QualType SrcT =
                        RawArgTy.getCanonicalType().getUnqualifiedType();
                    if (Variadic) {
                        // For ellipsis, the rule requires the source type to
                        // equal the *promoted* type of the argument, i.e. the
                        // type the argument actually has at the boundary.
                        // After default argument promotions clang fills in
                        // the cast; if the *original* type already matches
                        // the promoted type we're fine - otherwise flag.
                        QualType Promoted =
                            Arg->getType().getCanonicalType().getUnqualifiedType();
                        if (!sameType(SrcT, Promoted)) {
                            if (classify(SrcT) == NumCat::NonNumeric) return;
                            Check.diag(Arg->getExprLoc(),
                                       "argument passed through ellipsis "
                                       "undergoes default promotion from %0 "
                                       "to %1; the source must already have "
                                       "the promoted type")
                                << Arg->IgnoreImpCasts()->getType()
                                << Arg->getType();
                        }
                        return;
                    }
                    if (argIsOverloadIndependent(CE, ArgIdx)) {
                        checkGeneralAssignment(Arg, ParamTy, Ctx, Check,
                                               "call argument");
                        return;
                    }
                    // Non-overload-independent: require strict same-type.
                    QualType DstT =
                        ParamTy.getCanonicalType().getUnqualifiedType();
                    if (sameType(SrcT, DstT)) return;
                    if (classify(SrcT) == NumCat::NonNumeric ||
                        classify(DstT) == NumCat::NonNumeric) {
                        return;
                    }
                    Check.diag(Arg->getExprLoc(),
                               "argument type %0 does not match parameter "
                               "type %1; the call site is not "
                               "overload-independent, so the types must be "
                               "identical")
                        << Arg->IgnoreImpCasts()->getType() << ParamTy;
                }

            } // namespace

            void SdcNumericAssignmentCheck::check(
                const MatchFinder::MatchResult& Result) {
                ASTContext& Ctx = *Result.Context;

                if (const auto* SS = Result.Nodes.getNodeAs<SwitchStmt>("switch")) {
                    for (auto* L = SS->getSwitchCaseList(); L; L = L->getNextSwitchCase()) {
                        const auto* Case = dyn_cast<CaseStmt>(L);
                        if (!Case) continue;
                        const Expr* Value = Case->getLHS();
                        if (const auto* K = dyn_cast<ConstantExpr>(Value)) Value = K->getSubExpr();
                        checkGeneralAssignment(Value, SS->getCond()->getType(), Ctx, *this, "case label");
                    }
                    return;
                }
                if (const auto* List = Result.Nodes.getNodeAs<InitListExpr>("aggregate")) {
                    if (!List->isSemanticForm() || List->getType().isNull() ||
                        List->getType()->isDependentType()) return;
                    if (const auto* Array = Ctx.getAsArrayType(List->getType())) {
                        for (const Expr* Init : List->inits())
                            checkGeneralAssignment(Init, Array->getElementType(), Ctx, *this, "array initialization");
                    } else if (const auto* RD = List->getType()->getAsCXXRecordDecl()) {
                        // A braced reference can bind to an incomplete class.
                        RD = RD->getDefinition();
                        if (!RD) return;
                        if (RD->isUnion()) {
                            const auto* Field = List->getInitializedFieldInUnion();
                            if (Field && List->getNumInits())
                                checkGeneralAssignment(List->getInit(0), Field->getType(), Ctx, *this, "field initialization");
                        } else {
                            unsigned I = RD->getNumBases();
                            for (const auto* Field : RD->fields()) {
                                if (Field->isUnnamedBitField()) continue;
                                if (I >= List->getNumInits()) break;
                                checkGeneralAssignment(List->getInit(I++), Field->getType(), Ctx, *this, "field initialization");
                            }
                        }
                    }
                    return;
                }

                if (const auto* VD = Result.Nodes.getNodeAs<VarDecl>("var")) {
                    if (VD->isImplicit()) return;
                    if (isa<ParmVarDecl>(VD)) return; // default-arg init
                    if (VD->getInitStyle() == VarDecl::CallInit) {
                        // T x(expr) for class types is a CXXConstructExpr we
                        // handle separately; for built-ins (rare in real
                        // code) it's a builtin conversion which we want to
                        // check.
                    }
                    if (const Expr* Init =
                            Result.Nodes.getNodeAs<Expr>("init")) {
                        checkGeneralAssignment(Init, VD->getType(), Ctx, *this,
                                               "initialization");
                    }
                    return;
                }

                if (const auto* BO =
                        Result.Nodes.getNodeAs<BinaryOperator>("assign")) {
                    checkGeneralAssignment(BO->getRHS(), BO->getLHS()->getType(),
                                           Ctx, *this, "assignment");
                    return;
                }

                if (const auto* RS =
                        Result.Nodes.getNodeAs<ReturnStmt>("ret")) {
                    const FunctionDecl* FD = nullptr;
                    auto Parents = Ctx.getParents(*RS);
                    while (!Parents.empty()) {
                        if (const auto* F =
                                Parents[0].get<FunctionDecl>()) {
                            FD = F;
                            break;
                        }
                        if (const auto* D = Parents[0].get<Decl>()) {
                            Parents = Ctx.getParents(*D);
                        } else if (const auto* S =
                                       Parents[0].get<Stmt>()) {
                            Parents = Ctx.getParents(*S);
                        } else {
                            break;
                        }
                    }
                    if (!FD) return;
                    if (const Expr* Val =
                            Result.Nodes.getNodeAs<Expr>("retval")) {
                        checkGeneralAssignment(Val, FD->getReturnType(), Ctx,
                                               *this, "return");
                    }
                    return;
                }

                if (const auto* CE =
                        Result.Nodes.getNodeAs<CallExpr>("call")) {
                    const FunctionDecl* FD = CE->getDirectCallee();
                    const FunctionProtoType* Proto = CE->getCallee()->getType()->getAs<FunctionProtoType>();
                    if (!Proto && CE->getCallee()->getType()->isFunctionPointerType())
                        Proto = CE->getCallee()->getType()->getPointeeType()->getAs<FunctionProtoType>();
                    if (!Proto && !FD) {
                        const auto* Member = dyn_cast<BinaryOperator>(CE->getCallee()->IgnoreParens());
                        if (Member && Member->isPtrMemOp()) {
                            // The RHS may still have a dependent type in a template pattern.
                            if (const auto* Pointer = Member->getRHS()->getType()->getAs<MemberPointerType>())
                                Proto = Pointer->getPointeeType()->getAs<FunctionProtoType>();
                        }
                    }
                    if (!FD && !Proto) return;
                    unsigned NumParams = FD ? FD->getNumParams() : Proto->getNumParams();
                    bool Variadic = FD ? FD->isVariadic() : Proto->isVariadic();
                    const auto* Method = dyn_cast_or_null<CXXMethodDecl>(FD);
                    unsigned ArgOffset = 0;
                    if (isa<CXXOperatorCallExpr>(CE) && Method &&
                        Method->isImplicitObjectMemberFunction()) {
                        ArgOffset = 1;
                    }
                    for (unsigned I = ArgOffset; I < CE->getNumArgs(); ++I) {
                        const Expr* Arg = CE->getArg(I);
                        if (!Arg) continue;
                        if (const auto* Default = dyn_cast<CXXDefaultArgExpr>(Arg)) Arg = Default->getExpr();
                        if (!Arg) continue;
                        unsigned ParamIdx = I - ArgOffset;
                        if (ParamIdx < NumParams) {
                            checkCallArg(CE, ParamIdx, Arg,
                                         FD ? FD->getParamDecl(ParamIdx)->getType() : Proto->getParamType(ParamIdx),
                                         /*Variadic=*/false, Ctx, *this);
                        } else if (Variadic) {
                            checkCallArg(CE, ParamIdx, Arg, QualType(),
                                         /*Variadic=*/true, Ctx, *this);
                        }
                    }
                    return;
                }

                if (const auto* CXXC =
                        Result.Nodes.getNodeAs<CXXConstructExpr>("ctor")) {
                    const CXXConstructorDecl* Ctor = CXXC->getConstructor();
                    if (!Ctor) return;
                    // Constructor-widening exception applies when the ctor is
                    // a single-arg ctor and there are no other single-arg
                    // ctors apart from copy/move.
                    bool SoleSingleArg = isSoleSingleArgCtor(Ctor);
                    for (unsigned I = 0; I < CXXC->getNumArgs(); ++I) {
                        if (I >= Ctor->getNumParams()) break;
                        const Expr* Arg = CXXC->getArg(I);
                        if (!Arg) continue;
                        QualType ParamTy = Ctor->getParamDecl(I)->getType();
                        bool AllowNonIdWiden = false;
                        if (SoleSingleArg && CXXC->getNumArgs() == 1) {
                            // Determine if this is a widening within same
                            // category and signedness; if so allow even for
                            // non-id sources.
                            QualType SrcT = Arg->IgnoreImpCasts()
                                                ->getType()
                                                .getCanonicalType()
                                                .getUnqualifiedType();
                            QualType DstT = ParamTy.getCanonicalType()
                                                .getUnqualifiedType();
                            if (classify(SrcT) != NumCat::NonNumeric &&
                                classify(DstT) != NumCat::NonNumeric &&
                                classify(SrcT) == classify(DstT) &&
                                bitSize(SrcT, Ctx) < bitSize(DstT, Ctx)) {
                                AllowNonIdWiden = true;
                            }
                        }
                        checkGeneralAssignment(Arg, ParamTy, Ctx, *this,
                                               "construction",
                                               AllowNonIdWiden);
                    }
                    return;
                }
            }

        } // namespace sdc
    } // namespace tidy
} // namespace clang

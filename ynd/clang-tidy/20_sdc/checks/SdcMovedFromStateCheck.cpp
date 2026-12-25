#include "SdcMovedFromStateCheck.h"
#include "SdcMacroTokenLocation.h"

#include "clang/AST/ASTContext.h"
#include "clang/AST/DeclCXX.h"
#include "clang/AST/Expr.h"
#include "clang/AST/ExprConcepts.h"
#include "clang/AST/ExprCXX.h"
#include "clang/AST/RecursiveASTVisitor.h"
#include "clang/AST/ParentMapContext.h"
#include "clang/AST/Stmt.h"
#include "clang/AST/Type.h"
#include "clang/Analysis/Analyses/ExprMutationAnalyzer.h"
#include "clang/Analysis/CFG.h"
#include "clang/ASTMatchers/ASTMatchFinder.h"
#include "clang/ASTMatchers/ASTMatchers.h"
#include "llvm/ADT/SmallPtrSet.h"
#include "llvm/ADT/StringSwitch.h"

using namespace clang::ast_matchers;

namespace clang {
namespace tidy {
namespace sdc {

SdcMovedFromStateCheck::SdcMovedFromStateCheck(StringRef Name,
                                                ClangTidyContext* Context)
    : ClangTidyCheck(Name, Context) {}

// ─── Helpers ────────────────────────────────────────────────────────────────

static bool isStdMoveExpression(const CallExpr* CE) {
    const Expr* Callee = CE->getCallee()->IgnoreParenCasts();

    auto isMoveName = [CE](StringRef N) {
        // Reference collapsing makes forward<T&>(x) an ordinary lvalue use.
        return N == "move" || N == "move_if_noexcept" || (N == "forward" && !CE->isLValue());
    };
    auto inStd = [](const NamedDecl* D) -> bool {
        if (!D) return false;
        return D->isInStdNamespace();
    };

    if (const auto* DRE = dyn_cast<DeclRefExpr>(Callee)) {
        const NamedDecl* D = DRE->getDecl();
        return D->getIdentifier() && isMoveName(D->getName()) && inStd(D);
    }
    if (const auto* ULE = dyn_cast<UnresolvedLookupExpr>(Callee)) {
        const std::string N = ULE->getName().getAsString();
        if (!isMoveName(N)) return false;
        for (const NamedDecl* D : ULE->decls())
            if (inStd(D)) return true;
    }
    return false;
}

// Returns true if E is a static_cast<T&&>(expr) — equivalent to move.
// NOTE: SC->getType() strips the reference (returns the value type with
// xvalue category). We must check getTypeAsWritten() which preserves the
// written T&& type.
static bool isRValueCast(const Expr* E) {
    const auto* SC = dyn_cast<CXXStaticCastExpr>(E);
    if (!SC) return false;
    return SC->getTypeAsWritten()->isRValueReferenceType() &&
           SC->getType().getCanonicalType().getUnqualifiedType() ==
               SC->getSubExpr()->IgnoreParenImpCasts()->getType().getCanonicalType().getUnqualifiedType();
}

// Returns the VarDecl being moved/forwarded, or nullptr.
static const VarDecl* getMovedVarDecl(const Expr* MoveExpr) {
    const Expr* Arg = nullptr;

    if (const auto* CE = dyn_cast<CallExpr>(MoveExpr)) {
        if (CE->getNumArgs() == 0) return nullptr;
        Arg = CE->getArg(0)->IgnoreParenImpCasts();
    } else if (const auto* SC = dyn_cast<CXXStaticCastExpr>(MoveExpr)) {
        Arg = SC->getSubExpr()->IgnoreParenImpCasts();
    }

    if (!Arg) return nullptr;
    const auto* DRE = dyn_cast<DeclRefExpr>(Arg);
    if (!DRE) return nullptr;
    return dyn_cast<VarDecl>(DRE->getDecl());
}

static const VarDecl* getDirectVarDecl(const Expr* E) {
    if (!E) return nullptr;
    const auto* DRE = dyn_cast<DeclRefExpr>(E->IgnoreParenImpCasts());
    return DRE ? dyn_cast<VarDecl>(DRE->getDecl()) : nullptr;
}

static const VarDecl* clearedContainer(const CXXMemberCallExpr* Call) {
    const auto* Method = Call->getMethodDecl();
    if (!Method || !Method->getIdentifier() || Method->getName() != "clear" || Call->getNumArgs() != 0)
        return nullptr;
    const auto* VD = getDirectVarDecl(Call->getImplicitObjectArgument());
    if (!VD) return nullptr;
    const auto* RD = VD->getType().getNonReferenceType().getCanonicalType()->getAsCXXRecordDecl();
    if (!RD || !RD->getIdentifier() || !RD->isInStdNamespace()) return nullptr;
    return llvm::StringSwitch<const VarDecl*>(RD->getName())
        .Cases("basic_string", "vector", "deque", "list", "forward_list", VD)
        .Cases("set", "multiset", "map", "multimap", VD)
        .Cases("unordered_set", "unordered_multiset", "unordered_map", "unordered_multimap", VD)
        .Cases("flat_set", "flat_multiset", "flat_map", "flat_multimap", VD)
        .Default(nullptr);
}

// Standard smart pointers have a specified empty/null state after move and
// may be queried or moved again safely.
static bool hasSpecifiedMovedFromState(const VarDecl* VD) {
    QualType T = VD->getType().getNonReferenceType().getCanonicalType();
    const auto* RD = T->getAsCXXRecordDecl();
    if (!RD) return false;
    if (!RD->getIdentifier() ||
        (RD->getName() != "unique_ptr" && RD->getName() != "shared_ptr" && RD->getName() != "weak_ptr"))
        return false;
    return RD->isInStdNamespace();
}

// Only source-level named objects can subsequently be referred to by user
// code.  Compiler-generated and unnamed parameters otherwise produce blank,
// unactionable diagnostics at their enclosing declaration.
static bool isTrackableMovedObject(const VarDecl* VD) {
    return VD && VD->isLocalVarDeclOrParm() && !VD->hasExternalStorage() && !VD->isImplicit() && VD->getIdentifier();
}

// ─── Per-function visitor ────────────────────────────────────────────────────

class MovedFromVisitor : public RecursiveASTVisitor<MovedFromVisitor> {
    ASTContext& Ctx;
    ClangTidyCheck& Check;

    // VD → source location of the move that put it in the moved-from state.
    using MoveState = llvm::DenseMap<const VarDecl*, SourceLocation>;
    MoveState MovedFrom;
    bool Reachable = true;

    struct FlowState {
        MoveState Moved = MoveState();
        bool Reachable = false;
    };
    struct ControlFrame {
        bool IsLoop;
        FlowState Breaks;
        FlowState Continues;
    };
    llvm::SmallVector<ControlFrame, 4> Controls;
    llvm::SmallVector<FlowState, 2> Exceptions;

    FlowState flow() const { return {MovedFrom, Reachable}; }
    void restore(const FlowState& F) {
        MovedFrom = F.Moved;
        Reachable = F.Reachable;
    }
    static void join(FlowState& Into, const FlowState& From) {
        if (!From.Reachable) return;
        if (!Into.Reachable) {
            Into = From;
            return;
        }
        Into.Reachable = true;
        for (const auto& [VD, Location] : From.Moved)
            Into.Moved.try_emplace(VD, Location);
    }

    // Loop re-traversal deliberately visits some AST nodes more than once.
    // Keep diagnostics unique by diagnostic location.
    llvm::DenseSet<unsigned> ReportedUses;

public:
    MovedFromVisitor(ASTContext& C, ClangTidyCheck& Ch) : Ctx(C), Check(Ch) {}

    bool dataTraverseStmtPre(Stmt* S) {
        // Type queries and requirements do not execute their operands. Prune
        // before any use, move or assignment callback can change the state.
        // Clang retains evaluated operands such as polymorphic typeid.
        return Reachable && !isa<RequiresExpr>(S) &&
               !ExprMutationAnalyzer::isUnevaluated(S, Ctx);
    }

    static bool containsGoto(const Stmt* S) {
        if (!S || isa<LambdaExpr>(S)) return false;
        if (isa<GotoStmt, IndirectGotoStmt>(S)) return true;
        return llvm::any_of(S->children(), containsGoto);
    }

    // Jumps may enter a nested statement or bypass a reinitialization. Use
    // basic-block successors for functions that cannot be walked structurally.
    void runWithJumps(const FunctionDecl* FD, Stmt* Body) {
        CFG::BuildOptions Options;
        Options.PruneTriviallyFalseEdges = false;
        Options.AddEHEdges = true;
        Options.setAllAlwaysAdd();
        auto Graph = CFG::buildCFG(FD, Body, &Ctx, Options);
        if (!Graph) return;
        llvm::DenseMap<const CFGBlock*, FlowState> Entries;
        const CFGBlock* Entry = &Graph->getEntry();
        Entries[Entry] = flow();
        llvm::SmallVector<const CFGBlock*, 16> Pending{Entry};
        while (!Pending.empty()) {
            const CFGBlock* Block = Pending.pop_back_val();
            restore(Entries.lookup(Block));
            bool Returning = false;
            for (const auto& Element : *Block) {
                auto Node = Element.getAs<CFGStmt>();
                if (!Node) continue;
                const Stmt* S = Node->getStmt();
                if (const auto* D = dyn_cast<DeclStmt>(S)) {
                    for (const Decl* V : D->decls())
                        if (const auto* Var = dyn_cast<VarDecl>(V)) MovedFrom.erase(Var);
                } else if (const auto* R = dyn_cast<ReturnStmt>(S)) {
                    checkReturn(R->getReturnLoc());
                    Returning = true;
                } else if (const auto* E = dyn_cast<Expr>(S)) {
                    transferJumpExpression(E);
                    Returning |= isa<CXXThrowExpr>(E);
                }
            }
            for (auto Next : Block->succs()) {
                const CFGBlock* Target = Next.getReachableBlock();
                if (!Target) continue;
                if (Target == &Graph->getExit()) {
                    if (!Returning && !Block->hasNoReturnElement()) checkReturn(Body->getEndLoc());
                    continue;
                }
                auto& In = Entries[Target];
                const bool WasReachable = In.Reachable;
                const auto OldSize = In.Moved.size();
                join(In, flow());
                if (!WasReachable || OldSize != In.Moved.size()) Pending.push_back(Target);
            }
        }
    }

    void transferJumpExpression(const Expr* E) {
        if (const auto* Ref = dyn_cast<DeclRefExpr>(E)) {
            const Expr* Current = Ref;
            for (;;) {
                auto Parents = Ctx.getParents(*Current);
                if (Parents.empty()) break;
                if (const auto* Op = Parents[0].get<BinaryOperator>()) {
                    if (Op->getOpcode() == BO_Assign && Op->getLHS() == Current) return;
                }
                if (const auto* Op = Parents[0].get<CXXOperatorCallExpr>()) {
                    if (Op->getOperator() == OO_Equal && Op->getArg(0) == Current) return;
                }
                if (const auto* Member = Parents[0].get<MemberExpr>()) {
                    auto CallParents = Ctx.getParents(*Member);
                    if (!CallParents.empty()) {
                        if (const auto* Call = CallParents[0].get<CXXMemberCallExpr>())
                            if (clearedContainer(Call) == Ref->getDecl()) return;
                    }
                }
                if (const auto* P = Parents[0].get<ParenExpr>()) Current = P;
                else if (const auto* C = Parents[0].get<ImplicitCastExpr>()) Current = C;
                else break;
            }
            checkUse(Ref);
        } else if (const auto* Op = dyn_cast<BinaryOperator>(E)) {
            if (Op->getOpcode() == BO_Assign) MovedFrom.erase(getDirectVarDecl(Op->getLHS()));
        } else if (const auto* Op = dyn_cast<CXXOperatorCallExpr>(E)) {
            if (Op->getOperator() == OO_Equal) MovedFrom.erase(getDirectVarDecl(Op->getArg(0)));
        } else {
            if (const auto* Member = dyn_cast<CXXMemberCallExpr>(E)) {
                if (const auto* VD = clearedContainer(Member)) MovedFrom.erase(VD);
                return;
            }
            const auto* Call = dyn_cast<CallExpr>(E);
            if ((!Call || !isStdMoveExpression(Call)) && !isRValueCast(E)) return;
            const auto* V = getMovedVarDecl(E);
            if (isTrackableMovedObject(V) && !hasSpecifiedMovedFromState(V))
                MovedFrom[V] = E->getBeginLoc();
        }
    }

    void run(const FunctionDecl* FD) {
        if (auto* Body = FD->getBody()) {
            if (containsGoto(Body)) return runWithJumps(FD, Body);
            TraverseStmt(Body);
            if (Reachable) checkReturn(Body->getEndLoc());
        }
    }

    bool VisitDeclRefExpr(DeclRefExpr* E) {
        checkUse(E);
        return true;
    }

    // ── CallExpr: detect std::move/forward and use-of-moved-from ─────────────
    bool TraverseCallExpr(CallExpr* CE) {
        if (isStdMoveExpression(CE)) {
            const VarDecl* VD = getMovedVarDecl(CE);
            if (isTrackableMovedObject(VD) &&
                !hasSpecifiedMovedFromState(VD)) {
                if (MovedFrom.count(VD) != 0 && CE->getNumArgs() != 0)
                    checkUse(CE->getArg(0));
                MovedFrom[VD] = CE->getBeginLoc();
                // Do NOT recurse into the argument — we don't want to
                // flag the DeclRefExpr inside the move call as a "use".
                return true;
            }
        }

        return traverseCall(CE);
    }

    bool TraverseCXXMemberCallExpr(CXXMemberCallExpr* CE) {
        if (const auto* VD = clearedContainer(CE)) {
            rememberExceptionalExit(CE->getDirectCallee());
            MovedFrom.erase(VD);
            return true;
        }
        return traverseCall(CE);
    }

    void rememberExceptionalExit(const FunctionDecl* Callee) {
        if (Exceptions.empty()) return;
        const auto* Proto = Callee ? Callee->getType()->getAs<FunctionProtoType>() : nullptr;
        if (!Proto || Proto->hasDependentExceptionSpec() || !Proto->isNothrow())
            join(Exceptions.back(), flow());
    }

    bool TraverseCXXConstructExpr(CXXConstructExpr* CE) {
        // List-initialization evaluates its clauses in declaration order.
        const bool OK = CE->isListInitialization() ? RecursiveASTVisitor::TraverseCXXConstructExpr(CE)
            : traverseArguments({CE->getArgs(), CE->getNumArgs()});
        if (OK) rememberExceptionalExit(CE->getConstructor());
        return OK;
    }

    bool TraverseCXXTemporaryObjectExpr(CXXTemporaryObjectExpr* CE) {
        return TraverseCXXConstructExpr(CE);
    }

    bool traverseCall(CallExpr* CE) {
        if (!TraverseStmt(CE->getCallee()) ||
            !traverseArguments({CE->getArgs(), CE->getNumArgs()})) return false;
        rememberExceptionalExit(CE->getDirectCallee());
        return true;
    }

    // Each argument may be evaluated last. A use within one argument may
    // see a move from any sibling, while sequencing within each is preserved.
    bool traverseArguments(ArrayRef<Expr*> Args) {
        if (Args.empty()) return true;
        if (Args.size() == 1) return TraverseStmt(*Args.begin());
        const MoveState Entry = MovedFrom;
        MoveState Exit = Entry;
        llvm::SmallVector<MoveState, 4> Generated;
        for (Expr* Arg : Args) {
            MovedFrom = Entry;
            if (!TraverseStmt(Arg)) return false;
            for (const auto& Item : Entry)
                if (!MovedFrom.count(Item.first)) Exit.erase(Item.first);
            auto& Gen = Generated.emplace_back();
            for (const auto& Item : MovedFrom)
                if (Entry.lookup(Item.first) != Item.second) Gen.insert(Item);
        }
        for (const auto& Gen : Generated) Exit.insert(Gen.begin(), Gen.end());

        unsigned Index = 0;
        for (Expr* Arg : Args) {
            MovedFrom = Entry;
            for (unsigned J = 0; J < Generated.size(); ++J)
                if (J != Index) MovedFrom.insert(Generated[J].begin(), Generated[J].end());
            if (MovedFrom.size() != Entry.size() && !TraverseStmt(Arg)) return false;
            ++Index;
        }
        MovedFrom = std::move(Exit);
        return true;
    }

    bool TraverseCXXStaticCastExpr(CXXStaticCastExpr* SC) {
        if (isRValueCast(SC)) {
            const VarDecl* VD = getMovedVarDecl(SC);
            if (isTrackableMovedObject(VD) &&
                !hasSpecifiedMovedFromState(VD)) {
                if (MovedFrom.count(VD) != 0)
                    checkUse(SC->getSubExpr());
                MovedFrom[VD] = SC->getBeginLoc();
                return true; // Don't recurse into operand
            }
        }
        return RecursiveASTVisitor::TraverseCXXStaticCastExpr(SC);
    }

    bool TraverseCXXOperatorCallExpr(CXXOperatorCallExpr* OC) {
        if (OC->getOperator() == OO_Equal && OC->getNumArgs() == 2) {
            if (const auto* Destination = getDirectVarDecl(OC->getArg(0))) {
                // In assignment syntax the RHS is evaluated before the LHS.
                // Its reads see the old state; only completion restores the
                // destination, including x = transform(std::move(x)).
                checkUse(OC->getArg(1));
                if (!TraverseStmt(OC->getArg(1)) || !TraverseStmt(OC->getCallee())) return false;
                MovedFrom.erase(Destination);
                return true;
            }
        }
        if (OC->getOperator() != OO_Equal)
            for (const Expr* Arg : OC->arguments()) checkUse(Arg);
        return RecursiveASTVisitor::TraverseCXXOperatorCallExpr(OC);
    }

    // Sequence only paths which can still reach the next statement. Abrupt
    // exits retain their state in the destination frame, not in this sequence.
    bool TraverseCompoundStmt(CompoundStmt* S) {
        for (Stmt* Child : S->body()) {
            if (!Reachable) break;
            if (!TraverseStmt(Child)) return false;
        }
        return true;
    }

    bool TraverseReturnStmt(ReturnStmt* S) {
        if (!RecursiveASTVisitor::TraverseReturnStmt(S)) return false;
        checkReturn(S->getReturnLoc());
        Reachable = false;
        return true;
    }
    bool TraverseContinueStmt(ContinueStmt*) {
        for (auto I = Controls.rbegin(); I != Controls.rend(); ++I) {
            if (!I->IsLoop) continue;
            join(I->Continues, flow());
            Reachable = false;
            break;
        }
        return true;
    }
    bool TraverseBreakStmt(BreakStmt*) {
        if (!Controls.empty()) {
            join(Controls.back().Breaks, flow());
            Reachable = false;
        }
        return true;
    }
    bool TraverseCXXThrowExpr(CXXThrowExpr* S) {
        if (!RecursiveASTVisitor::TraverseCXXThrowExpr(S)) return false;
        if (!Exceptions.empty()) join(Exceptions.back(), flow());
        Reachable = false;
        return true;
    }
    bool TraverseCXXTryStmt(CXXTryStmt* S) {
        const auto Entry = flow();
        Exceptions.emplace_back();
        if (!TraverseStmt(S->getTryBlock())) return false;
        auto Normal = flow();
        auto Exceptional = Exceptions.pop_back_val();
        // A handler may also be entered before a tracked move.
        join(Exceptional, Entry);
        for (unsigned I = 0; I < S->getNumHandlers(); ++I) {
            restore(Exceptional);
            if (!TraverseStmt(S->getHandler(I))) return false;
            join(Normal, flow());
        }
        restore(Normal);
        return true;
    }

    // Function bodies have their own matcher invocation. Their return/break
    // state must never change the enclosing function merely by declaring them.
    bool TraverseLambdaExpr(LambdaExpr* E) {
        for (Expr* Init : E->capture_inits())
            if (!TraverseStmt(Init)) return false;
        return true;
    }
    bool TraverseDecl(Decl* D) {
        if (D && isa<FunctionDecl>(D)) return true;
        return RecursiveASTVisitor::TraverseDecl(D);
    }

    bool TraverseIfStmt(IfStmt* S) {
        if (!TraverseStmt(S->getInit()) ||
            !TraverseStmt(S->getConditionVariableDeclStmt()) ||
            !TraverseStmt(S->getCond())) return false;
        if (S->isConstexpr()) {
            if (auto Selected = S->getNondiscardedCase(Ctx))
                return TraverseStmt(*Selected);
            return true;
        }
        const auto Entry = flow();
        if (!TraverseStmt(S->getThen())) return false;
        auto Exit = flow();
        restore(Entry);
        if (!TraverseStmt(S->getElse())) return false;
        join(Exit, flow());
        restore(Exit);
        return true;
    }

    bool TraverseConditionalOperator(ConditionalOperator* E) {
        if (!TraverseStmt(E->getCond())) return false;
        const auto Entry = flow();
        if (!TraverseStmt(E->getTrueExpr())) return false;
        auto Exit = flow();
        restore(Entry);
        if (!TraverseStmt(E->getFalseExpr())) return false;
        join(Exit, flow());
        restore(Exit);
        return true;
    }

    bool TraverseSwitchStmt(SwitchStmt* S) {
        if (!TraverseStmt(S->getInit()) ||
            !TraverseStmt(S->getConditionVariableDeclStmt()) ||
            !TraverseStmt(S->getCond())) return false;
        // An unbraced switch can start directly with stacked case/default
        // labels, as in the dangling-else guard used by GoogleTest.
        Stmt* Body = S->getBody();
        const auto* Block = dyn_cast<CompoundStmt>(Body);
        const auto Statements = Block ? ArrayRef<Stmt*>(Block->body_begin(), Block->size())
                                      : ArrayRef<Stmt*>(Body);

        struct Arm { llvm::SmallVector<Stmt*, 4> Statements; };
        llvm::SmallVector<Arm, 8> Arms;
        llvm::SmallPtrSet<const SwitchCase*, 16> Labels;
        bool HasDefault = false;
        for (Stmt* Child : Statements) {
            if (isa<SwitchCase>(Child)) {
                Arms.emplace_back();
                while (auto* Label = dyn_cast<SwitchCase>(Child)) {
                    Labels.insert(Label);
                    HasDefault |= isa<DefaultStmt>(Label);
                    Child = Label->getSubStmt();
                }
            }
            if (!Arms.empty()) Arms.back().Statements.push_back(Child);
        }
        // Labels nested in arbitrary blocks/loops need a CFG (e.g. Duff's
        // device). Do not invent sequential edges for unsupported dispatch.
        for (const SwitchCase* Label = S->getSwitchCaseList(); Label;
             Label = Label->getNextSwitchCase())
            if (!Labels.count(Label)) return true;

        const auto Entry = flow();
        Controls.push_back({false, {}, {}});
        FlowState Falling;
        for (const auto& Arm : Arms) {
            auto Incoming = Entry;
            join(Incoming, Falling); // Actual fallthrough from the previous arm.
            restore(Incoming);
            for (Stmt* Child : Arm.Statements) {
                if (!Reachable) break;
                if (!TraverseStmt(Child)) return false;
            }
            Falling = flow();
        }
        auto Exit = Controls.pop_back_val().Breaks;
        join(Exit, Falling);
        if (!HasDefault) join(Exit, Entry); // No matching case.
        restore(Exit);
        return true;
    }

    // Iterate until no new moved variable reaches the loop header. Route continue through the
    // increment/condition and break directly to the exit. Range bindings and
    // body-local declarations are recreated each iteration.
    bool traverseLoop(Stmt* Body, Stmt* Condition, Stmt* Increment,
                      Stmt* ConditionVariable, Stmt* LoopVariable, bool IsDo) {
        Controls.push_back({true, {}, {}});
        FlowState Exit;
        auto Test = [&]() {
            if (!TraverseStmt(ConditionVariable) || !TraverseStmt(Condition)) return false;
            if (Condition) join(Exit, flow());
            return true;
        };
        if (!IsDo && !Test()) return false;
        auto Header = flow();
        while (Reachable) {
            Controls.back().Continues = {};
            if (!TraverseStmt(LoopVariable) || !TraverseStmt(Body)) return false;
            auto Next = flow();
            join(Next, Controls.back().Continues);
            restore(Next);
            if (!Reachable) break;
            if (!TraverseStmt(Increment) || !Test()) return false;
            auto OldSize = Header.Moved.size();
            join(Header, flow());
            if (Header.Moved.size() == OldSize) break;
            restore(Header);
        }
        join(Exit, Controls.pop_back_val().Breaks);
        restore(Exit);
        return true;
    }
    bool TraverseForStmt(ForStmt* S) {
        if (!TraverseStmt(S->getInit())) return false;
        return traverseLoop(S->getBody(), S->getCond(), S->getInc(),
                            S->getConditionVariableDeclStmt(), nullptr, false);
    }
    bool TraverseCXXForRangeStmt(CXXForRangeStmt* S) {
        if (!TraverseStmt(S->getInit()) || !TraverseStmt(S->getRangeStmt()) ||
            !TraverseStmt(S->getBeginStmt()) || !TraverseStmt(S->getEndStmt())) return false;
        return traverseLoop(S->getBody(), S->getCond(), S->getInc(),
                            nullptr, S->getLoopVarStmt(), false);
    }
    bool TraverseWhileStmt(WhileStmt* S) {
        return traverseLoop(S->getBody(), S->getCond(), nullptr,
                            S->getConditionVariableDeclStmt(), nullptr, false);
    }
    bool TraverseDoStmt(DoStmt* S) {
        return traverseLoop(S->getBody(), S->getCond(), nullptr, nullptr, nullptr, true);
    }

    // Each execution of a declaration creates a fresh object.  This is
    // especially important during the bounded second traversal of loop
    // bodies: a variable declared inside the body is not moved-from merely
    // because the previous iteration's distinct object was moved.
    bool VisitVarDecl(VarDecl* VD) {
        MovedFrom.erase(VD);
        return true;
    }

    bool TraverseBinaryOperator(BinaryOperator* BO) {
        if (BO->getOpcode() == BO_LAnd || BO->getOpcode() == BO_LOr) {
            if (!TraverseStmt(BO->getLHS())) return false;
            auto Exit = flow();
            if (!TraverseStmt(BO->getRHS())) return false;
            join(Exit, flow());
            restore(Exit);
            return true;
        }
        if (BO->getOpcode() == BO_Assign) {
            if (const auto* Destination = getDirectVarDecl(BO->getLHS())) {
                checkUse(BO->getRHS());
                if (!TraverseStmt(BO->getRHS())) return false;
                MovedFrom.erase(Destination);
                return true;
            }
        }
        return RecursiveASTVisitor::TraverseBinaryOperator(BO);
    }

private:
    void checkReturn(SourceLocation Exit) {
        for (const auto& [VD, Move] : MovedFrom) {
            if (!isa<ParmVarDecl>(VD) || !VD->getType()->isLValueReferenceType()) continue;
            if (!ReportedExits.insert({Exit.getRawEncoding(), VD}).second) continue;
            Check.diag(Exit, "reference parameter %0 is in a potentially moved-from state on return") << VD;
            Check.diag(Move, "move occurred here", DiagnosticIDs::Note);
        }
    }
    llvm::DenseSet<std::pair<unsigned, const VarDecl*>> ReportedExits;

    // Check if E refers to a moved-from variable and report a violation.
    void checkUse(const Expr* E) {
        if (!E) return;
        const Expr* Inner = E->IgnoreParenImpCasts();
        const auto* DRE = dyn_cast<DeclRefExpr>(Inner);
        if (!DRE) return;
        const auto* VD = dyn_cast<VarDecl>(DRE->getDecl());
        if (!VD) return;

        auto It = MovedFrom.find(VD);
        if (It == MovedFrom.end()) return;

        const auto& SM = Ctx.getSourceManager();
        SourceLocation UseLoc = SM.getSpellingLoc(DRE->getBeginLoc());
        if (SM.isWrittenInScratchSpace(UseLoc))
            UseLoc = skipScratchExpansions(DRE->getBeginLoc(), SM);
        if (!ReportedUses.insert(UseLoc.getRawEncoding()).second) return;

        Check.diag(UseLoc,
                   "%0 used while in a potentially moved-from state "
                   "(moved from here)")
            << VD;
        Check.diag(It->second, "move occurred here",
                   DiagnosticIDs::Note);
    }

};

// ─── Check registration ─────────────────────────────────────────────────────

void SdcMovedFromStateCheck::registerMatchers(MatchFinder* Finder) {
    // Match every non-system-header function definition.
    // The visitor does the data-flow analysis inside each function body.
    Finder->addMatcher(
        functionDecl(
            isDefinition(),
            unless(isExpansionInSystemHeader())
        ).bind("func"),
        this
    );
}

void SdcMovedFromStateCheck::check(const MatchFinder::MatchResult& Result) {
    const auto* FD = Result.Nodes.getNodeAs<FunctionDecl>("func");
    // Defaulted bodies are synthesized by Clang. Their memberwise moves use
    // repeated xvalue casts of the enclosing parameter to access distinct
    // subobjects, not repeated source-level moves of that whole parameter.
    if (!FD || FD->isDependentContext() || FD->isDefaulted()) return;

    MovedFromVisitor V(*Result.Context, *this);
    V.run(FD);
}

} // namespace sdc
} // namespace tidy
} // namespace clang

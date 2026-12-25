#include "SdcSwitchStructureCheck.h"

#include "clang/AST/ASTContext.h"
#include "clang/AST/Decl.h"
#include "clang/AST/DeclCXX.h"
#include "clang/AST/Expr.h"
#include "clang/AST/ExprCXX.h"
#include "clang/AST/Stmt.h"
#include "clang/ASTMatchers/ASTMatchFinder.h"
#include "clang/Basic/Builtins.h"
#include "clang/Basic/SourceManager.h"
#include "llvm/ADT/SmallVector.h"

#include <cstdint>
#include <map>
#include <string>

using namespace clang::ast_matchers;

namespace clang {
namespace tidy {
namespace sdc {

SdcSwitchStructureCheck::SdcSwitchStructureCheck(
    StringRef Name, ClangTidyContext* Context)
    : ClangTidyCheck(Name, Context) {}

void SdcSwitchStructureCheck::registerMatchers(MatchFinder* Finder) {
    Finder->addMatcher(
        switchStmt(unless(isExpansionInSystemHeader())).bind("sw"),
        this);
}

namespace {

// ── Termination helpers ────────────────────────────────────────────────────

// A switch can have a single labelled statement instead of a compound body.
// Bracing is checked separately and does not change control flow.
llvm::SmallVector<const Stmt*, 16> switchChildren(const SwitchStmt* Switch) {
    if (const auto* Block = dyn_cast<CompoundStmt>(Switch->getBody()))
        return {Block->body_begin(), Block->body_end()};
    return {Switch->getBody()};
}

// The destination of a jump depends on the innermost enclosing construct.
// At the top level, both break and continue leave the current switch branch.
struct ExitTargets {
    bool Break = true;
    bool Continue = true;
    bool NestedSwitch = false;
    bool RequireProof = false;
};

bool isTerminalCall(const Expr* E, bool RequireProof) {
    const auto* Call = dyn_cast<CallExpr>(E->IgnoreParenImpCasts());
    const auto* FD = Call ? Call->getDirectCallee() : nullptr;
    if (!FD) return false;

    // Preserve the usual noreturn classification of a direct call. When
    // proving a compound exit, an assumption alone cannot establish one.
    if (RequireProof && FD->getBuiltinID() == Builtin::BI__builtin_unreachable) return false;
    return FD->isNoReturn();
}

// A jump to a local label can bypass an otherwise terminal suffix. Do not
// infer termination through such jumps without resolving their destinations.
bool containsGoto(const Stmt* S) {
    if (!S || isa<LambdaExpr>(S)) return false;
    return isa<GotoStmt, IndirectGotoStmt>(S) || llvm::any_of(S->children(), containsGoto);
}

// Work backwards. Next says whether normal completion of S reaches a
// terminating suffix. A jump bypasses that suffix and uses its own target.
bool terminates(const Stmt* S, bool Next, ExitTargets Targets) {
    if (!S) return Next;
    if (isa<BreakStmt>(S)) return Targets.Break;
    if (isa<ContinueStmt>(S)) return Targets.Continue;
    if (isa<ReturnStmt, CXXThrowExpr>(S)) return true;
    if (isa<GotoStmt>(S)) return !Targets.RequireProof;

    if (const auto* AS = dyn_cast<AttributedStmt>(S)) {
        for (const Attr* A : AS->getAttrs())
            if (isa<FallThroughAttr>(A)) return Targets.NestedSwitch ? Next : true;
        return terminates(AS->getSubStmt(), Next, Targets);
    }
    if (const auto* EWC = dyn_cast<ExprWithCleanups>(S))
        return terminates(EWC->getSubExpr(), Next, Targets);
    if (const auto* E = dyn_cast<Expr>(S))
        return Next || isTerminalCall(E, Targets.RequireProof);
    if (const auto* LS = dyn_cast<LabelStmt>(S))
        return terminates(LS->getSubStmt(), Next, Targets);
    if (const auto* CS = dyn_cast<CompoundStmt>(S)) {
        for (const Stmt* Child : llvm::reverse(CS->body()))
            Next = terminates(Child, Next, Targets);
        return Next;
    }
    if (const auto* IS = dyn_cast<IfStmt>(S))
        return terminates(IS->getThen(), Next, Targets) &&
               terminates(IS->getElse(), Next, Targets);

    if (isa<DoStmt, CXXTryStmt, SwitchStmt>(S) && !Targets.RequireProof) {
        if (containsGoto(S)) return false;
        Targets.RequireProof = true;
    }
    if (const auto* Loop = dyn_cast<DoStmt>(S)) {
        // The body runs at least once. Both break and a false condition
        // after continue can reach the statement following the loop.
        Targets.Break = Targets.Continue = Next;
        return terminates(Loop->getBody(), Next, Targets);
    }
    if (const auto* Try = dyn_cast<CXXTryStmt>(S)) {
        for (unsigned I = 0; I < Try->getNumHandlers(); ++I)
            if (!terminates(Try->getHandler(I)->getHandlerBlock(), Next, Targets))
                return false;
        return terminates(Try->getTryBlock(), Next, Targets);
    }
    if (const auto* Nested = dyn_cast<SwitchStmt>(S)) {
        const auto Children = switchChildren(Nested);
        Targets.Break = Next;
        Targets.NestedSwitch = true;
        bool Suffix = Next;
        bool HasDefault = false;
        unsigned DirectLabels = 0;
        for (const Stmt* Child : llvm::reverse(Children)) {
            const Stmt* Last = Child;
            while (const auto* Label = dyn_cast<SwitchCase>(Last)) {
                ++DirectLabels;
                if (isa<DefaultStmt>(Label)) HasDefault = true;
                Last = Label->getSubStmt();
            }
            Suffix = terminates(Last, Suffix, Targets);
            if (isa<SwitchCase>(Child) && !Suffix) return false;
        }
        // Reject unexamined entry points buried inside other statements.
        for (const SwitchCase* Label = Nested->getSwitchCaseList(); Label;
             Label = Label->getNextSwitchCase()) {
            if (DirectLabels == 0) return false;
            --DirectLabels;
        }
        return HasDefault || Next;
    }
    return Next;
}

// Walk a label chain (case/default nested as substatements) and return the
// deepest non-label substatement, or null if the chain is empty.
const Stmt* unwrapLabelChain(const Stmt* S) {
    while (S) {
        if (const auto* CS = dyn_cast<CaseStmt>(S))  { S = CS->getSubStmt(); continue; }
        if (const auto* DS = dyn_cast<DefaultStmt>(S)){ S = DS->getSubStmt(); continue; }
        break;
    }
    return S;
}

// Returns the "effective last statement" that determines whether a branch
// terminates.  BranchStmts is the flat list of CompoundStmt children that
// belong to this branch (starting with the leading case/default label).
const Stmt* effectiveLastStmt(
    const llvm::SmallVector<const Stmt*, 8>& Branch) {

    if (Branch.empty()) return nullptr;
    const Stmt* Last = Branch.back();

    // If the last element of the branch is itself a case/default label
    // (happens when the branch has no code after the label chain, e.g.
    // `case 1: case 2:` with only the inner chain and no siblings),
    // unwrap the label chain to get the innermost body.
    if (isa<CaseStmt>(Last) || isa<DefaultStmt>(Last))
        return unwrapLabelChain(Last);

    return Last;
}

// ── Default label helpers ─────────────────────────────────────────────────

// Returns true if S (or the start of its label chain) is or contains a
// DefaultStmt.
bool chainHasDefault(const Stmt* S) {
    while (S) {
        if (isa<DefaultStmt>(S)) return true;
        if (const auto* CS = dyn_cast<CaseStmt>(S)) { S = CS->getSubStmt(); continue; }
        break;
    }
    return false;
}

// Returns true if the DEFAULT is the FIRST label in the label chain of S.
bool defaultIsFirstInChain(const Stmt* S) {
    return isa<DefaultStmt>(S);
}

// Returns true if the DEFAULT is the LAST label in the label chain of S
// (i.e. the immediate predecessor of the actual code).
bool defaultIsLastInChain(const Stmt* S) {
    while (S) {
        if (const auto* DS = dyn_cast<DefaultStmt>(S)) {
            // default is here; check that its substatement is NOT a case/default
            const Stmt* Sub = DS->getSubStmt();
            return !Sub || (!isa<CaseStmt>(Sub) && !isa<DefaultStmt>(Sub));
        }
        if (const auto* CS = dyn_cast<CaseStmt>(S)) { S = CS->getSubStmt(); continue; }
        break;
    }
    return false;
}

// ── Enum coverage helper ──────────────────────────────────────────────────

// SDCDEVIATION-21: protoc appends two int32 bounds to open enums.
// Keep schema aliases of the same numeric values in the coverage check.
const EnumConstantDecl* protobufBoundsBegin(const EnumDecl* ED, const SourceManager& SM) {
    const SourceLocation Loc = SM.getSpellingLoc(ED->getLocation());
    if (Loc.isInvalid() || !SM.getFilename(Loc).ends_with(".pb.h") ||
        !SM.getBufferData(SM.getFileID(Loc)).starts_with(
            "// Generated by the protocol buffer compiler.")) {
        return nullptr;
    }

    const EnumConstantDecl* Min = nullptr;
    const EnumConstantDecl* Max = nullptr;
    for (const auto* E : ED->enumerators()) {
        Min = Max;
        Max = E;
    }
    if (!Min || Min->getInitVal() != INT32_MIN || Max->getInitVal() != INT32_MAX)
        return nullptr;

    StringRef Prefix = Min->getName();
    StringRef Other = Max->getName();
    if (!Prefix.consume_back("_INT_MIN_SENTINEL_DO_NOT_USE_") ||
        !Other.consume_back("_INT_MAX_SENTINEL_DO_NOT_USE_") || Prefix != Other)
        return nullptr;

    // Nested enums repeat the flattened name in the generated prefix.
    const StringRef Name = ED->getName();
    return Prefix == Name || Prefix == (Name + "_" + Name).str() ? Min : nullptr;
}

std::string missingEnumerators(const SwitchStmt* SS, ASTContext& Ctx) {
    const Expr* Cond = SS->getCond()->IgnoreParenImpCasts();
    if (Cond->isTypeDependent()) return {};
    const auto* ET = Cond->getType()->getAs<EnumType>();
    const auto* ED = ET ? ET->getDecl()->getDefinition() : nullptr;
    if (!ED || ED->isDependentContext()) return {};

    // A single case covers all aliases. Compare values across integral
    // promotions without truncating wide unsigned enumerators.
    auto Less = [](const llvm::APSInt& A, const llvm::APSInt& B) {
        return llvm::APSInt::compareValues(A, B) < 0;
    };
    std::map<llvm::APSInt, StringRef, decltype(Less)> Missing(Less);
    const auto* Bounds = protobufBoundsBegin(ED, Ctx.getSourceManager());
    for (const auto* E : ED->enumerators()) {
        if (E == Bounds) break;
        Missing.emplace(E->getInitVal(), E->getName());
    }

    for (const SwitchCase* SC = SS->getSwitchCaseList(); SC && !Missing.empty();
         SC = SC->getNextSwitchCase()) {
        const auto* CS = dyn_cast<CaseStmt>(SC);
        if (!CS) continue;
        // Defer dependent labels until template instantiation.
        Expr::EvalResult Low, High;
        if (CS->getLHS()->isValueDependent() || !CS->getLHS()->EvaluateAsInt(Low, Ctx))
            return {};
        if (const Expr* End = CS->getRHS()) {
            if (End->isValueDependent() || !End->EvaluateAsInt(High, Ctx))
                return {};
            if (!Less(High.Val.getInt(), Low.Val.getInt()))
                Missing.erase(Missing.lower_bound(Low.Val.getInt()),
                              Missing.upper_bound(High.Val.getInt()));
        } else {
            Missing.erase(Low.Val.getInt());
        }
    }

    std::string Names;
    for (const auto& Entry : Missing) {
        if (!Names.empty()) Names += ", ";
        Names += Entry.second.str();
    }
    return Names;
}

} // namespace

void SdcSwitchStructureCheck::check(
    const MatchFinder::MatchResult& Result) {

    const auto* SS = Result.Nodes.getNodeAs<SwitchStmt>("sw");
    if (!SS) return;

    ASTContext& Ctx = *Result.Context;

    const auto Children = switchChildren(SS);

    const std::string Missing = missingEnumerators(SS, Ctx);
    if (!Missing.empty())
        diag(SS->getSwitchLoc(), "switch statement shall have explicit case labels "
             "for all named enum values; missing: %0") << Missing;

    // ── Sub-clause 4: first statement is a switch label group ─────────────
    if (!Children.empty() && !isa<CaseStmt, DefaultStmt>(Children.front())) {
        diag(Children[0]->getBeginLoc(),
             "first statement in switch body shall be a case or default label");
    }

    // ── Partition into branches ───────────────────────────────────────────
    using Branch = llvm::SmallVector<const Stmt*, 8>;
    llvm::SmallVector<Branch, 8> Branches;

    for (const Stmt* S : Children) {
        if (isa<CaseStmt>(S) || isa<DefaultStmt>(S))
            Branches.emplace_back();
        if (!Branches.empty())
            Branches.back().push_back(S);
    }

    // ── Sub-clause 6: at least two branches ──────────────────────────────
    if (Branches.size() < 2) {
        diag(SS->getSwitchLoc(),
             "switch statement shall have at least two branches");
    }

    // ── Sub-clause 3: label groups shall only contain case/default labels ─
    for (const Branch& Br : Branches) {
        const Stmt* S = Br.front();
        // Walk the label chain
        while (S) {
            if (isa<CaseStmt>(S)) { S = cast<CaseStmt>(S)->getSubStmt(); continue; }
            if (isa<DefaultStmt>(S)) { S = cast<DefaultStmt>(S)->getSubStmt(); continue; }
            if (isa<LabelStmt>(S)) {
                diag(S->getBeginLoc(),
                     "only case and default labels are permitted in a "
                     "switch label group");
            }
            break;
        }
    }

    // ── Sub-clause 5: every branch shall be unconditionally terminated ────
    for (const Branch& Br : Branches) {
        const Stmt* Last = effectiveLastStmt(Br);
        if (Last && !terminates(Last, false, {})) {
            diag(Br.front()->getBeginLoc(),
                 "switch branch shall be unconditionally terminated "
                 "(break, return, continue, goto, throw, [[noreturn]] call, "
                 "or [[fallthrough]])");
        }
    }

    // ── Sub-clause 7: default label required ──────────────────────────────
    // Locate the default (if any) and check its placement.
    int  defaultBranchIdx = -1;
    bool defaultIsFirst   = false;  // first label of its branch
    bool defaultIsLast    = false;  // last label of its branch

    for (int i = 0; i < (int)Branches.size(); ++i) {
        const Stmt* Head = Branches[i].front();
        if (chainHasDefault(Head)) {
            defaultBranchIdx = i;
            defaultIsFirst   = defaultIsFirstInChain(Head);
            defaultIsLast    = defaultIsLastInChain(Head);
            break;
        }
    }

    if (defaultBranchIdx == -1) {
        diag(SS->getSwitchLoc(),
             "switch statement shall have a default label");
    } else {
        // Default exists — check placement: first label of first branch OR
        // last label of last branch.
        bool correctPlacement =
            (defaultBranchIdx == 0 && defaultIsFirst) ||
            (defaultBranchIdx == (int)Branches.size() - 1 && defaultIsLast);

        if (!correctPlacement) {
            diag(Branches[defaultBranchIdx].front()->getBeginLoc(),
                 "default label shall appear as the first label of the first "
                 "switch branch or the last label of the last switch branch");
        }
    }
}

} // namespace sdc
} // namespace tidy
} // namespace clang

#include "SdcSwitchStructureCheck.h"

#include "clang/AST/ASTContext.h"
#include "clang/AST/Decl.h"
#include "clang/AST/DeclCXX.h"
#include "clang/AST/Expr.h"
#include "clang/AST/ExprCXX.h"
#include "clang/AST/Stmt.h"
#include "clang/ASTMatchers/ASTMatchFinder.h"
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

// Returns true if E is a call to a [[noreturn]] (or _Noreturn) function.
bool isNoReturnCall(const Expr* E) {
    E = E->IgnoreImpCasts();
    if (const auto* EWC = dyn_cast<ExprWithCleanups>(E))
        E = EWC->getSubExpr()->IgnoreImpCasts();
    if (const auto* CE = dyn_cast<CallExpr>(E)) {
        if (const FunctionDecl* FD = CE->getDirectCallee())
            return FD->isNoReturn();
    }
    return false;
}

// Returns true when S (or the last statement it contains) unconditionally
// exits control: break, continue, return, goto, throw, [[noreturn]] call,
// or [[fallthrough]].  Recursively descends into compound and if-else nodes.
bool containsLocalExit(const Stmt* S) {
    if (!S) return false;
    if (isa<BreakStmt, GotoStmt, IndirectGotoStmt>(S)) return true;
    if (const auto* AS = dyn_cast<AttributedStmt>(S))
        for (const Attr* A : AS->getAttrs())
            if (isa<FallThroughAttr>(A)) return true;
    return llvm::any_of(S->children(), containsLocalExit);
}

bool isUnconditionalTerminator(const Stmt* S) {
    if (!S) return false;

    if (isa<BreakStmt>(S) || isa<ContinueStmt>(S) ||
        isa<ReturnStmt>(S) || isa<GotoStmt>(S))
        return true;

    if (isa<CXXThrowExpr>(S)) return true;

    // [[fallthrough]]; — AttributedStmt wrapping a NullStmt
    if (const auto* AS = dyn_cast<AttributedStmt>(S)) {
        for (const auto* Attr : AS->getAttrs())
            if (isa<FallThroughAttr>(Attr)) return true;
        // Also check the inner statement for other terminator patterns
        return isUnconditionalTerminator(AS->getSubStmt());
    }

    // Clang wraps expressions that need cleanup (e.g. throw with a temporary
    // argument) in ExprWithCleanups.  Unwrap to reach the actual expression.
    if (const auto* EWC = dyn_cast<ExprWithCleanups>(S))
        return isUnconditionalTerminator(EWC->getSubExpr());

    // Call to [[noreturn]] function used as a statement
    if (const auto* E = dyn_cast<Expr>(S))
        if (isNoReturnCall(E)) return true;

    // User-defined label wrapping another statement (e.g. myLabel: break;)
    if (const auto* LS = dyn_cast<LabelStmt>(S))
        return isUnconditionalTerminator(LS->getSubStmt());

    if (const auto* Nested = dyn_cast<SwitchStmt>(S)) {
        const auto* Body = dyn_cast<CompoundStmt>(Nested->getBody());
        if (!Body || containsLocalExit(Body)) return false;
        // A missing default leaves an unmatched path. Labels buried inside
        // other statements would introduce additional entries we didn't scan.
        unsigned DirectLabels = 0;
        bool HasDefault = false;
        bool Exits = false;
        for (const Stmt* Child : llvm::reverse(Body->body())) {
            const Stmt* Last = Child;
            while (const auto* Label = dyn_cast<SwitchCase>(Last)) {
                ++DirectLabels;
                if (isa<DefaultStmt>(Label)) HasDefault = true;
                Last = Label->getSubStmt();
            }
            if (isUnconditionalTerminator(Last)) Exits = true;
            if (isa<SwitchCase>(Child) && !Exits) return false;
        }
        for (const SwitchCase* Label = Nested->getSwitchCaseList(); Label;
             Label = Label->getNextSwitchCase()) {
            if (DirectLabels == 0) return false;
            --DirectLabels;
        }
        return HasDefault && Exits;
    }

    // Compound statement — last child must terminate
    if (const auto* CS = dyn_cast<CompoundStmt>(S))
        return !CS->body_empty() &&
               isUnconditionalTerminator(CS->body_back());

    // if-else where BOTH branches terminate
    if (const auto* IS = dyn_cast<IfStmt>(S))
        return IS->getElse() &&
               isUnconditionalTerminator(IS->getThen()) &&
               isUnconditionalTerminator(IS->getElse());

    return false;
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

    // The braces-around-statements check diagnoses a non-compound body.
    llvm::SmallVector<const Stmt*, 16> Children;
    if (const auto* Body = dyn_cast<CompoundStmt>(SS->getBody())) {
        Children.append(Body->body_begin(), Body->body_end());
    } else {
        Children.push_back(SS->getBody());
    }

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
        if (Last && !isUnconditionalTerminator(Last)) {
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

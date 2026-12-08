#pragma once

#include "clang/Basic/SourceManager.h"

namespace clang::tidy::sdc {
// Pasted tokens are spelled in a scratch buffer. Keep the expansion chain
// of the first token with a physical spelling so callers can inspect its
// owner while diagnostics still point to the invocation.
inline SourceLocation skipScratchExpansions(SourceLocation Loc, const SourceManager &SM) {
    while (Loc.isMacroID() && SM.isWrittenInScratchSpace(SM.getSpellingLoc(Loc))) {
        const auto Caller = SM.getImmediateMacroCallerLoc(Loc);
        if (Caller.isInvalid() || Caller == Loc) break;
        Loc = Caller;
    }
    return Loc;
}
} // namespace clang::tidy::sdc

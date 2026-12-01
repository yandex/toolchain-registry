#pragma once

#include <clang/AST/ASTContext.h>
#include <clang/AST/Expr.h>

#include <optional>
#include <string>

namespace clang::tidy::eats {

    // Why the result of a call is not handled, or nothing if it is.
    // `required_member` is the member that handles the result: `Get` of a commit future, `failed` of a
    // bulk result. Without it any use counts. A result passed on — to a function, by `std::move`, by
    // `return` — counts as handled: the receiver is responsible for it.
    std::optional<std::string> findUnhandledResult(
        const CallExpr& call, ASTContext& context, StringRef required_member);

} // namespace clang::tidy::eats

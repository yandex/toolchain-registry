#include "SdcNoMemFunctionsCheck.h"

namespace clang {
    namespace tidy {
        namespace sdc {

            static const StringRef ProhibitedMemFunctions[] = {
                "::memcpy", "::std::memcpy",
                "::memmove", "::std::memmove",
                "::memcmp", "::std::memcmp",
                "::memchr", "::std::memchr",
                "::wmemcpy", "::std::wmemcpy",
                "::wmemmove", "::std::wmemmove",
                "::wmemcmp", "::std::wmemcmp",
                "::wmemchr", "::std::wmemchr",
                "::memcpy_s", "::std::memcpy_s",
                "::memmove_s", "::std::memmove_s",
                "::wmemcpy_s", "::std::wmemcpy_s",
                "::wmemmove_s", "::std::wmemmove_s",
            };

            SdcNoMemFunctionsCheck::SdcNoMemFunctionsCheck(
                StringRef Name, ClangTidyContext* Context)
                : SdcProhibitedFunctionsCheck(Name, Context)
            {
            }

            ArrayRef<StringRef> SdcNoMemFunctionsCheck::getProhibitedFunctions() const {
                return ProhibitedMemFunctions;
            }

            std::string SdcNoMemFunctionsCheck::getDiagnosticMessage(StringRef FunctionName) const {
                std::string Suggestion;
                if (FunctionName == "memcpy" || FunctionName == "memmove") {
                    Suggestion = "; consider using type-safe alternatives like std::copy, assignment operators, or manual loops";
                } else if (FunctionName == "memcmp") {
                    Suggestion = "; consider using type-safe alternatives like comparison operators, std::equal, or manual element-wise comparison";
                }

                return "The C++ Standard Library function '" + FunctionName.str() + "' shall not be used" + Suggestion;
            }

        } // namespace sdc
    } // namespace tidy
} // namespace clang

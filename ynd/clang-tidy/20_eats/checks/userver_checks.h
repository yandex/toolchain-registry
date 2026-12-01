#pragma once

#include "bridge_header.h"

namespace clang::tidy::eats {

    // Checks of the userver technology rules of the Eats backend guide.
    class UserverCheck: public ClangTidyCheck {
    public:
        using ClangTidyCheck::ClangTidyCheck;

        bool isLanguageVersionSupported(const LangOptions& lang_options) const override {
            return lang_options.CPlusPlus;
        }
    };

    // `catch (...)` without `throw;`: userver controls coroutines and resources with exceptions that do not
    // derive from std::exception. An empty handler is left to EATS_CPP_EMPTY_CATCH_ALL.
    class DontSwallowExceptionsCheck: public UserverCheck {
    public:
        using UserverCheck::UserverCheck;

        std::optional<TraversalKind> getCheckTraversalKind() const override {
            return TK_IgnoreUnlessSpelledInSource;
        }

        void registerMatchers(ast_matchers::MatchFinder* finder_ptr) override;
        void check(const ast_matchers::MatchFinder::MatchResult& result) override;
    };

    // engine::TaskWithResult converted to engine::Task: construction, assignment or insertion into a
    // container of engine::Task. engine::Task has no Get(), so the exception of the task is lost.
    class KeepTaskWithResultCheck: public UserverCheck {
    public:
        using UserverCheck::UserverCheck;

        void registerMatchers(ast_matchers::MatchFinder* finder_ptr) override;
        void check(const ast_matchers::MatchFinder::MatchResult& result) override;
    };

    // Errors of a bulk STQ enqueue are not checked: PutTasks() of an STQv2 client and CallMany() of a
    // queue client, whose `failed` holds the errors.
    class StqBatchResultCheck: public UserverCheck {
    public:
        using UserverCheck::UserverCheck;

        void registerMatchers(ast_matchers::MatchFinder* finder_ptr) override;
        void check(const ast_matchers::MatchFinder::MatchResult& result) override;
    };

    // A Logbroker commit future without Get(): the result of a Publish*() call that returns
    // logbroker_producer::CommitFuture or a vector of them.
    class LogbrokerPublishResultCheck: public UserverCheck {
    public:
        using UserverCheck::UserverCheck;

        void registerMatchers(ast_matchers::MatchFinder* finder_ptr) override;
        void check(const ast_matchers::MatchFinder::MatchResult& result) override;
    };

    // A low-level YT client in service code: ytlib::Connection, its CreateClient() and CreateRawClient(),
    // NYT::CreateClient(). Clients come from ytlib::component::YtLib::GetYtClient().
    class YtClientFromYtLibCheck: public UserverCheck {
    public:
        using UserverCheck::UserverCheck;

        void registerMatchers(ast_matchers::MatchFinder* finder_ptr) override;
        void check(const ast_matchers::MatchFinder::MatchResult& result) override;
    };

} // namespace clang::tidy::eats

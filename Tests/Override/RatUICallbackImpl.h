#pragma once
// Replaces Callback with a type of our own that counts its calls, to check RatUI goes through CoreTraits.
#include <functional>

namespace RatUITest
{
    inline int g_Invocations = 0;

    template<typename _Signature>
    struct TestFunction;

    template<typename R, typename... Args>
    struct TestFunction<R( Args... )>
    {
        std::function<R( Args... )> Fn;

        TestFunction() = default;
        template<typename F> requires std::is_invocable_r_v<R, F&, Args...>
        TestFunction( F a_Fn ) : Fn( std::move( a_Fn ) ) {}
    };
}

#define RATUI_OVERRIDE_CALLBACK_IMPL

namespace RatUI
{
    template<typename _Signature>
    using CallbackImpl = RatUITest::TestFunction<_Signature>;

    template<typename R, typename... Args>
    struct CoreTraits<RatUITest::TestFunction<R( Args... )>>
    {
        using Type       = RatUITest::TestFunction<R( Args... )>;
        using Signature  = R( Args... );
        using ReturnType = R;

        static bool IsBound( const Type& a_Callback ) noexcept { return static_cast<bool>( a_Callback.Fn ); }
        static void Unbind( Type& a_Callback ) noexcept { a_Callback.Fn = nullptr; }

        template<typename... A>
        static R Invoke( const Type& a_Callback, A&&... a_Args )
        {
            ++RatUITest::g_Invocations;
            return a_Callback.Fn( std::forward<A>( a_Args )... );
        }
    };
}

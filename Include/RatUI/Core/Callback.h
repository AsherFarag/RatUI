#pragma once
#include "Types.h"
#include "Debug.h"
#include <tuple>
#include <type_traits>
#include <utility>

/**
 * @file Callback.h
 * @brief Callback: holds at most one target, which may return a value. For many targets, see Signal.h.
 *
 * @code
 *  Callback<bool( int )> isValid = []( int a_Value ) { return a_Value > 0; };
 *  bool ok = InvokeOr( isValid, false, 5 );
 * @endcode
 *
 * To use your own type, provide RatUICallbackImpl.h on the include path, and in it define
 * RATUI_OVERRIDE_CALLBACK_IMPL, a `CallbackImpl<Signature>` template and its CoreTraits
 * (Signature, ReturnType, IsBound, Unbind, Invoke), as below for std::function.
 * The free functions deduce the signature from the callback, so `CallbackImpl<Sig>` must name a template whose
 * parameter is the signature (e.g. `my_function<Sig>` or `inplace_function<Sig, 64>`).
 * Callbacks are called through a const reference, so the type's call operator must work on a const object
 * (std::move_only_function, whose operator() is non-const for a plain signature, does not fit).
 *
 * @warning Callbacks are not thread-safe and are meant for a single thread (e.g. the main UI thread).
 */

#if defined(__has_include)
    #if __has_include("RatUICallbackImpl.h")
        #include "RatUICallbackImpl.h"
    #elif __has_include(<RatUICallbackImpl.h>)
        #include <RatUICallbackImpl.h>
    #endif
#endif

namespace RatUI
{
    /** @brief Splits a function signature `R( Args... )` into its return type and arguments. */
    template<typename _Signature>
    struct SignatureTraits;

    template<typename R, typename... Args>
    struct SignatureTraits<R( Args... )>
    {
        using ReturnType = R;
        using ArgsTuple  = std::tuple<std::decay_t<Args>...>;
        static constexpr size ArgCount = sizeof...( Args );
    };

    template<typename _Signature>
    using SignatureReturnType = typename SignatureTraits<_Signature>::ReturnType;

} // namespace RatUI

// === Default Callback: std::function ===

#ifndef RATUI_OVERRIDE_CALLBACK_IMPL
#include <functional>

namespace RatUI
{
    template<typename _Signature>
    using CallbackImpl = std::function<_Signature>;

    template<typename R, typename... Args>
    struct CoreTraits<std::function<R( Args... )>>
    {
        using Type       = std::function<R( Args... )>;
        using Signature  = R( Args... );
        using ReturnType = R;

        static bool IsBound( const Type& a_Callback ) noexcept { return static_cast<bool>( a_Callback ); }
        static void Unbind( Type& a_Callback ) noexcept { a_Callback = nullptr; }

        /** @brief Calls the target. The free functions check IsBound first, so this may assume a target. */
        template<typename... A>
        static R Invoke( const Type& a_Callback, A&&... a_Args )
        {
            return a_Callback( std::forward<A>( a_Args )... );
        }
    };
} // namespace RatUI

#endif // Default to std::function if no custom callback implementation is provided.

namespace RatUI
{
    /**
     * @brief Callback holds at most one target: a function, lambda or other callable with the given signature.
     * It is implemented using std::function by default, but can be customized by defining RATUI_OVERRIDE_CALLBACK_IMPL in RatUICallbackImpl.h.
     * @tparam _Signature The function signature, e.g. `void( int )` or `bool( const InputEvent& )`.
     * @see Signal for more than one target.
     */
    template<typename _Signature>
    using Callback = CallbackImpl<_Signature>;

    /** @brief True if the callback has a target. */
    template<typename _Signature>
    RATUI_NODISCARD bool IsBound( const Callback<_Signature>& a_Callback )
    {
        return CoreTraits<Callback<_Signature>>::IsBound( a_Callback );
    }

    /** @brief Removes the callback's target. */
    template<typename _Signature>
    void Unbind( Callback<_Signature>& a_Callback )
    {
        CoreTraits<Callback<_Signature>>::Unbind( a_Callback );
    }

    /**
     * @brief Calls the callback and returns its result.
     * A void callback without a target does nothing. A callback that returns a value must have a target
     * (a user assert): use TryInvoke or InvokeOr when it may not.
     */
    template<typename _Signature, typename... A>
    auto Invoke( const Callback<_Signature>& a_Callback, A&&... a_Args ) -> SignatureReturnType<_Signature>
    {
        using Traits = CoreTraits<Callback<_Signature>>;
        if constexpr ( std::is_void_v<SignatureReturnType<_Signature>> )
        {
            if ( Traits::IsBound( a_Callback ) )
                Traits::Invoke( a_Callback, std::forward<A>( a_Args )... );
        }
        else
        {
            RATUI_USER_ASSERT( Traits::IsBound( a_Callback ),
                "Invoke on a Callback with no target that returns a value. Use TryInvoke or InvokeOr instead." );
            return Traits::Invoke( a_Callback, std::forward<A>( a_Args )... );
        }
    }

    /**
     * @brief Calls a void callback if it has a target.
     * @return True if the callback was called.
     */
    template<typename _Signature, typename... A>
        requires std::is_void_v<SignatureReturnType<_Signature>>
    bool TryInvoke( const Callback<_Signature>& a_Callback, A&&... a_Args )
    {
        using Traits = CoreTraits<Callback<_Signature>>;
        if ( !Traits::IsBound( a_Callback ) )
            return false;

        Traits::Invoke( a_Callback, std::forward<A>( a_Args )... );
        return true;
    }

    /**
     * @brief Calls a callback that returns a value if it has a target, and assigns the result to a_OutResult.
     * a_OutResult is left untouched when there is no target.
     * @return True if the callback was called.
     */
    template<typename _Signature, typename... A>
        requires ( !std::is_void_v<SignatureReturnType<_Signature>> )
    bool TryInvoke( const Callback<_Signature>& a_Callback, std::remove_reference_t<SignatureReturnType<_Signature>>& a_OutResult, A&&... a_Args )
    {
        static_assert( !std::is_reference_v<SignatureReturnType<_Signature>>,
            "TryInvoke cannot rebind a reference. Check IsBound and use Invoke for callbacks that return a reference." );

        using Traits = CoreTraits<Callback<_Signature>>;
        if ( !Traits::IsBound( a_Callback ) )
            return false;

        a_OutResult = Traits::Invoke( a_Callback, std::forward<A>( a_Args )... );
        return true;
    }

    /** @brief Calls the callback and returns its result, or a_Fallback if it has no target. */
    template<typename _Signature, typename... A>
        requires ( !std::is_void_v<SignatureReturnType<_Signature>> )
    auto InvokeOr( const Callback<_Signature>& a_Callback, std::type_identity_t<SignatureReturnType<_Signature>> a_Fallback, A&&... a_Args )
        -> SignatureReturnType<_Signature>
    {
        using Traits = CoreTraits<Callback<_Signature>>;
        if ( !Traits::IsBound( a_Callback ) )
            return std::forward<SignatureReturnType<_Signature>>( a_Fallback ); // Moves a value, so move-only results work.

        return Traits::Invoke( a_Callback, std::forward<A>( a_Args )... );
    }

} // namespace RatUI

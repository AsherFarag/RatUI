#pragma once
// The smallest Signal a user could plug in: a vector of callbacks, no disconnecting, no reentrancy guards.
// RatUI's own code must build and work against this, using only Connect and Emit.
#include <vector>

#define RATUI_OVERRIDE_SIGNAL_IMPL

namespace RatUI
{
    template<typename _Signature>
    struct SignalImpl
    {
        std::vector<Callback<_Signature>> Targets;
    };

    struct ConnectionImpl {}; // No handle: this signal can't disconnect.

    template<typename R, typename... Args>
    struct CoreTraits<SignalImpl<R( Args... )>>
    {
        using Type = SignalImpl<R( Args... )>;

        static ConnectionImpl Connect( Type& a_Signal, Callback<R( Args... )> a_Callback )
        {
            a_Signal.Targets.push_back( std::move( a_Callback ) );
            return {};
        }

        template<typename... A>
        static void Emit( const Type& a_Signal, A&&... a_Args )
        {
            for ( const Callback<R( Args... )>& target : a_Signal.Targets )
                target( a_Args... );
        }
    };
}

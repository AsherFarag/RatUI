#pragma once
#include "Callback.h"
#include "Containers.h"
#include <concepts>
#include <type_traits>
#include <utility>

/**
 * @file Signal.h
 * @brief Signal: holds any number of targets, called in the order they connected, plus Connection,
 * the EmitWith collectors and Observable.
 *
 * @code
 *  Signal<void( ButtonBaseWidget& )> onClick;
 *  Connection connection = Connect( onClick, []( ButtonBaseWidget& ) { ... } );
 *  Emit( onClick, button );
 * @endcode
 *
 * To use your own type, provide RatUISignalImpl.h on the include path, and in it define
 * RATUI_OVERRIDE_SIGNAL_IMPL, `SignalImpl<Signature>` (a template whose parameter is the signature) with its
 * CoreTraits, and `ConnectionImpl`: whatever handle your Connect returns (an id, or an empty struct). Connections are
 * only ever passed back to the signal they came from, so ConnectionImpl needs no CoreTraits.
 *
 * RatUI's own code (widgets, animation, Observable) only needs the minimum, so a simple signal is enough:
 *  - `CoreTraits<SignalImpl<Sig>>::Connect( signal, Callback<Sig> )`, returning a ConnectionImpl. It is only given
 *    bound callbacks.
 *  - `CoreTraits<SignalImpl<Sig>>::Emit( signal, args... )`, calling every target. It must cope with Emit being
 *    called again from inside a target (a plain loop over the targets does).
 * RatUI never connects, disconnects or destroys a signal from inside its emit, and never keeps a Connection.
 * The rest is optional and only compiled where your code uses it:
 *  - `CoreTraits<SignalImpl<Sig>>`: Disconnect( signal, connection ), IsConnected( signal, connection ),
 *    DisconnectAll, Size, Empty, EmitWith( signal, collector, args... ).
 * The default below adds the safety features on top: targets may connect, disconnect or destroy the signal during
 * an emit, and a Connection that is stale or from another signal is ignored.
 *
 * @warning Signals are not thread-safe and are meant for a single thread (e.g. the main UI thread).
 */

#if defined(__has_include)
    #if __has_include("RatUISignalImpl.h")
        #include "RatUISignalImpl.h"
    #elif __has_include(<RatUISignalImpl.h>)
        #include <RatUISignalImpl.h>
    #endif
#endif

// === Default Signal ===

#ifndef RATUI_OVERRIDE_SIGNAL_IMPL
#include <atomic>

namespace RatUI
{
    /**
     * @brief A handle to one target connected to a signal: plain data, trivially copyable and destructible.
     * Pass it back to the signal it came from to disconnect. Ids are unique across all signals, so a handle that is
     * stale, empty or from another signal matches nothing and is harmless.
     */
    struct ConnectionImpl
    {
        u64 Id{ 0 }; ///< 0 for an empty handle.

        friend bool operator==( const ConnectionImpl&, const ConnectionImpl& ) = default;
    };

    static_assert( std::is_trivially_copyable_v<ConnectionImpl> && std::is_trivially_destructible_v<ConnectionImpl> );

    namespace Detail
    {
        /** @brief Connection ids, never reused. Atomic, as signals on different threads share it. */
        inline std::atomic<u64> g_NextConnectionId{ 1 };

        /**
         * @brief The slots of one signal, on the heap so an emit can carry on if a slot destroys the signal: the
         * signal then hands its core over to the running emit, which frees it when the emit returns.
         *
         * While an emit is running, Slots never changes size, so a running slot is never moved or destroyed:
         * a slot disconnected mid-emit only has its Id cleared, and one connected mid-emit waits in Pending.
         * Both are settled once the outermost emit returns.
         */
        template<typename _Signature>
        struct SignalCore
        {
            struct Slot
            {
                u64                  Id{ 0 }; ///< 0 once disconnected.
                Callback<_Signature> Fn;
            };

            Array<Slot> Slots;
            Array<Slot> Pending;   ///< Connected during an emit; joins Slots when it ends.
            u32         Live     { 0 };
            u32         EmitDepth{ 0 };
            bool        HasDead  { false };
            bool        Orphaned { false }; ///< The signal is gone; the running emit, or Settle, frees this.

            /** @brief Frees a core whose signal is going away, or leaves that to the emit running on it. */
            static void Destroy( SignalCore* a_Core )
            {
                if ( !a_Core )
                    return;

                a_Core->Orphaned = true;
                a_Core->DisconnectAll(); // Outside an emit, this settles and frees the core.
            }

            u64 Add( Callback<_Signature> a_Fn )
            {
                const u64 id = g_NextConnectionId.fetch_add( 1, std::memory_order_relaxed );
                PushBack( EmitDepth > 0 ? Pending : Slots, Slot{ id, std::move( a_Fn ) } );
                ++Live;
                return id;
            }

            void Disconnect( u64 a_Id )
            {
                if ( a_Id == 0 )
                    return;

                for ( Slot& slot : Slots )
                {
                    if ( slot.Id != a_Id )
                        continue;

                    slot.Id = 0;
                    --Live;
                    HasDead = true;
                    if ( EmitDepth == 0 )
                        Settle();
                    return;
                }

                for ( Slot& slot : Pending )
                {
                    if ( slot.Id != a_Id )
                        continue;

                    slot.Id = 0; // Not running yet, dropped when Pending joins Slots.
                    --Live;
                    return;
                }
            }

            bool IsConnected( u64 a_Id ) const
            {
                if ( a_Id == 0 )
                    return false;

                for ( const Slot& slot : Slots )
                    if ( slot.Id == a_Id ) return true;
                for ( const Slot& slot : Pending )
                    if ( slot.Id == a_Id ) return true;
                return false;
            }

            void DisconnectAll()
            {
                for ( Slot& slot : Slots )
                    slot.Id = 0;
                for ( Slot& slot : Pending )
                    slot.Id = 0;
                Live = 0;
                HasDead = true;
                if ( EmitDepth == 0 )
                    Settle();
            }

            /** @brief Calls a_Visit with each slot's callback in connection order; a false return stops early. */
            template<typename _Visit>
            void Run( _Visit&& a_Visit )
            {
                struct DepthGuard
                {
                    SignalCore* Core;
                    ~DepthGuard()
                    {
                        if ( --Core->EmitDepth == 0 )
                            Core->Settle(); // May free the core: Run touches nothing after the guard.
                    }
                };

                const size count = Size( Slots ); // Slots connected during this emit wait for the next one.
                ++EmitDepth;
                DepthGuard guard{ this };

                for ( size i = 0; i < count; ++i )
                {
                    const Slot& slot = RawAt( Slots, i );
                    if ( slot.Id == 0 )
                        continue;
                    if ( !a_Visit( slot.Fn ) )
                        break;
                }
            }

        private:
            /**
             * @brief Drops disconnected slots and moves Pending into Slots, then frees the core if its signal is gone.
             * Only called outside an emit, and may free the core, so callers touch nothing after it.
             *
             * Destroying a closure runs arbitrary destructors, which may connect, disconnect, or destroy the signal.
             * So dead closures are moved into a local array and destroyed with EmitDepth held, once Slots is
             * consistent: what they connect waits in Pending, and a signal they destroy leaves the core orphaned.
             * Repeated until a pass leaves nothing to settle.
             */
            void Settle()
            {
                while ( HasDead || !Empty( Pending ) )
                {
                    ++EmitDepth;
                    {
                        Array<Slot> dead;
                        if ( HasDead )
                            CompactInto( dead );

                        Array<Slot> pending = std::move( Pending );
                        Clear( Pending );
                        for ( Slot& slot : pending )
                            PushBack( slot.Id != 0 ? Slots : dead, std::move( slot ) );
                    }
                    --EmitDepth;
                }

                if ( Orphaned )
                    delete this;
            }

            void CompactInto( Array<Slot>& a_Dead )
            {
                size kept = 0;
                const size count = Size( Slots );
                for ( size i = 0; i < count; ++i )
                {
                    Slot& slot = RawAt( Slots, i );
                    if ( slot.Id == 0 )
                    {
                        PushBack( a_Dead, std::move( slot ) );
                        Unbind( slot.Fn ); // Leaves nothing for the moves and Resize below to destroy.
                        continue;
                    }
                    if ( kept != i )
                        RawAt( Slots, kept ) = std::move( slot );
                    ++kept;
                }
                Resize( Slots, kept );
                HasDead = false;
            }
        };
    } // namespace Detail

    template<typename _Signature>
    class SignalImpl;

    /**
     * @brief The default Signal. Its state is created on the first Connect, so an unused signal costs no allocation.
     * Non-copyable; moving it keeps its connections.
     */
    template<typename R, typename... Args>
    class SignalImpl<R( Args... )>
    {
    public:
        SignalImpl() = default;
        ~SignalImpl() { Core::Destroy( m_Core ); }

        SignalImpl( const SignalImpl& ) = delete;
        SignalImpl& operator=( const SignalImpl& ) = delete;

        SignalImpl( SignalImpl&& a_Other ) noexcept : m_Core( std::exchange( a_Other.m_Core, nullptr ) ) {}

        SignalImpl& operator=( SignalImpl&& a_Other ) noexcept
        {
            if ( this != &a_Other )
            {
                Core::Destroy( m_Core );
                m_Core = std::exchange( a_Other.m_Core, nullptr );
            }
            return *this;
        }

    private:
        template<typename> friend struct CoreTraits;
        using Core = Detail::SignalCore<R( Args... )>;

        Core* m_Core{ nullptr }; ///< Owned. A raw pointer so it can be handed to a running emit (see Core::Destroy).
    };

    template<typename R, typename... Args>
    struct CoreTraits<SignalImpl<R( Args... )>>
    {
        using Type       = SignalImpl<R( Args... )>;
        using Signature  = R( Args... );
        using ReturnType = R;
        using SizeType   = size;

        static ConnectionImpl Connect( Type& a_Signal, Callback<Signature> a_Callback )
        {
            if ( !IsBound( a_Callback ) )
                return {};

            if ( !a_Signal.m_Core )
                a_Signal.m_Core = new typename Type::Core();

            return ConnectionImpl{ a_Signal.m_Core->Add( std::move( a_Callback ) ) };
        }

        static void Disconnect( Type& a_Signal, ConnectionImpl& a_Connection )
        {
            // Empty first: the closure freed below may own a_Connection.
            const u64 id = std::exchange( a_Connection.Id, 0 );
            if ( a_Signal.m_Core )
                a_Signal.m_Core->Disconnect( id );
        }

        static bool IsConnected( const Type& a_Signal, const ConnectionImpl& a_Connection )
        {
            return a_Signal.m_Core && a_Signal.m_Core->IsConnected( a_Connection.Id );
        }

        static void DisconnectAll( Type& a_Signal )
        {
            if ( a_Signal.m_Core )
                a_Signal.m_Core->DisconnectAll();
        }

        static SizeType Size( const Type& a_Signal ) { return a_Signal.m_Core ? a_Signal.m_Core->Live : 0; }
        static bool Empty( const Type& a_Signal ) { return Size( a_Signal ) == 0; }

        template<typename... A>
        static void Emit( const Type& a_Signal, A&&... a_Args )
        {
            if ( !a_Signal.m_Core )
                return;

            // Run on the core, not through a_Signal: a slot may destroy the signal, which leaves the core to this emit.
            a_Signal.m_Core->Run( [&]( const Callback<Signature>& a_Fn )
            {
                CoreTraits<Callback<Signature>>::Invoke( a_Fn, a_Args... );
                return true;
            } );
        }

        template<typename _Collector, typename... A>
        static void EmitWith( const Type& a_Signal, _Collector& a_Collector, A&&... a_Args )
        {
            if ( !a_Signal.m_Core )
                return;

            a_Signal.m_Core->Run( [&]( const Callback<Signature>& a_Fn ) -> bool
            {
                if constexpr ( std::is_void_v<decltype( a_Collector( CoreTraits<Callback<Signature>>::Invoke( a_Fn, a_Args... ) ) )> )
                {
                    a_Collector( CoreTraits<Callback<Signature>>::Invoke( a_Fn, a_Args... ) );
                    return true;
                }
                else
                {
                    return static_cast<bool>( a_Collector( CoreTraits<Callback<Signature>>::Invoke( a_Fn, a_Args... ) ) );
                }
            } );
        }
    };

} // namespace RatUI

#endif // Default to RatUI's own signal if no custom signal implementation is provided.

namespace RatUI
{
    /**
     * @brief Signal holds any number of targets and calls each of them, in the order they connected, on Emit.
     * Connecting or disconnecting from inside a target is safe: a target connected during an emit is first called by
     * the next emit, and one disconnected during an emit isn't called again. A target may also destroy the signal.
     * These are the default's guarantees; it can be replaced by defining RATUI_OVERRIDE_SIGNAL_IMPL in RatUISignalImpl.h.
     * @tparam _Signature The function signature, e.g. `void( ButtonBaseWidget& )`. For a return value, see EmitWith.
     * @note Every target is given the same arguments, as lvalues, so a signature can't take an rvalue reference or a
     *       move-only type by value: take those by reference instead.
     */
    template<typename _Signature>
    using Signal = SignalImpl<_Signature>;

    /** @brief A handle to one connected target, for disconnecting it from the signal it came from. */
    using Connection = ConnectionImpl;

    /**
     * @brief Connects a target to the signal. A Callback with no target is ignored and gives an empty Connection.
     * @return A handle for disconnecting it. Keeping it is optional.
     */
    template<typename _Signature>
    Connection Connect( Signal<_Signature>& a_Signal, std::type_identity_t<Callback<_Signature>> a_Callback )
    {
        return CoreTraits<Signal<_Signature>>::Connect( a_Signal, std::move( a_Callback ) );
    }

    /**
     * @brief Disconnects a target from this signal, and empties a_Connection.
     * A connection that is empty, stale or from another signal is ignored.
     */
    template<typename _Signature>
    void Disconnect( Signal<_Signature>& a_Signal, Connection& a_Connection )
    {
        CoreTraits<Signal<_Signature>>::Disconnect( a_Signal, a_Connection );
    }

    /** @brief True if a_Connection's target is still connected to this signal. */
    template<typename _Signature>
    RATUI_NODISCARD bool IsConnected( const Signal<_Signature>& a_Signal, const Connection& a_Connection )
    {
        return CoreTraits<Signal<_Signature>>::IsConnected( a_Signal, a_Connection );
    }

    /** @brief Disconnects every target from the signal. */
    template<typename _Signature>
    void DisconnectAll( Signal<_Signature>& a_Signal )
    {
        CoreTraits<Signal<_Signature>>::DisconnectAll( a_Signal );
    }

    /** @brief Calls every target in connection order. Return values, if any, are ignored: see EmitWith. */
    template<typename _Signature, typename... A>
    void Emit( const Signal<_Signature>& a_Signal, A&&... a_Args )
    {
        CoreTraits<Signal<_Signature>>::Emit( a_Signal, std::forward<A>( a_Args )... );
    }

    /**
     * @brief Calls every target in connection order and hands each result to a_Collector.
     * The collector is called with each target's result. If it returns a bool, false stops the emit early.
     * See the collectors in RatUI::Collect.
     */
    template<typename _Signature, typename _Collector, typename... A>
    void EmitWith( const Signal<_Signature>& a_Signal, _Collector&& a_Collector, A&&... a_Args )
    {
        static_assert( !std::is_void_v<SignatureReturnType<_Signature>>, "EmitWith needs a signal whose targets return a value. Use Emit." );
        CoreTraits<Signal<_Signature>>::EmitWith( a_Signal, a_Collector, std::forward<A>( a_Args )... );
    }

    /** @brief Ready-made collectors for EmitWith. */
    namespace Collect
    {
        /** @brief Keeps every result, in connection order. */
        template<typename T>
        struct All
        {
            Array<T> Results;
            void operator()( T a_Result ) { PushBack( Results, std::move( a_Result ) ); }
        };

        /** @brief Keeps the last result, if any target ran. */
        template<typename T>
        struct Last
        {
            Optional<T> Result;
            void operator()( T a_Result ) { Result = std::move( a_Result ); }
        };

        /** @brief For `bool(...)` signals: stops at the first target that returns true, e.g. "handled". */
        struct UntilTrue
        {
            bool Handled{ false };
            bool operator()( bool a_Result ) { Handled = a_Result; return !a_Result; }
        };
    } // namespace Collect

    /**
     * @brief A simple helper class that holds a value and lets clients subscribe to changes.
     * @tparam T The type of the value being observed.
     * @tparam _CompareBeforeNotify If true, the Observable will compare the new value with the current value before notifying,
     *         and only notify if the value has changed. Default is true.
     * @example
     *  Observable<float> health{ 100.f };
     *
     *  // Subscribe to changes in health. The callback is invoked immediately with the current value (100) upon subscription.
     *  // (Pass false as the second argument to Subscribe if you don't want that.)
     *  Connection connection = health.Subscribe( []( const float& a_Health ) { ... } );
     *
     *  health.Set( 75.0f ); // Notifies every subscriber with 75.
     *
     * @warning This class is not thread-safe and should only be used from a single thread (e.g. the main UI thread).
     * @warning A subscriber that sets the Observable's value notifies again from inside the notification,
     *          which can recurse without end if the values never settle.
     */
    template<typename T, bool _CompareBeforeNotify = true>
    class Observable
    {
    public:
        using ValueType    = T;
        using CallbackType = Callback<void( const T& )>;
        using SignalType   = Signal<void( const T& )>;

        /**
         * @brief Will compare the new value with the current value before notifying, and only notify if the value has changed.
         * If T is not equality comparable, this will be ignored and subscribers are always notified on Set().
         */
        static constexpr bool CompareBeforeNotify = _CompareBeforeNotify;

        Observable() = default;
        Observable( const Observable& ) = delete;
        Observable& operator=( const Observable& ) = delete;
        Observable( Observable&& ) = default;
        Observable& operator=( Observable&& ) = default;

        template<std::convertible_to<T> U>
        Observable& operator=( U&& a_Value )
        {
            Set( std::forward<U>( a_Value ) );
            return *this;
        }

        /** @brief Constructs an Observable with an initial value. */
        template<typename... Args> requires std::constructible_from<T, Args...>
        Observable( Args&&... a_Args )
            : m_Value( std::forward<Args>( a_Args )... )
        {}

        /**
         * @brief Adds a subscriber that is called whenever the value changes. Earlier subscribers are kept.
         * @param a_Callback The callback to invoke when the value changes.
         * @param a_InvokeImmediately If true, the callback is called at once with the current value. Default is true.
         * @return A handle for unsubscribing.
         */
        Connection Subscribe( CallbackType a_Callback, bool a_InvokeImmediately = true )
        {
            if ( !IsBound( a_Callback ) )
                return Connection{};
            if ( a_InvokeImmediately )
                Invoke( a_Callback, m_Value );
            return Connect( m_OnChanged, std::move( a_Callback ) );
        }

        /** @brief Removes a subscriber added by Subscribe, and empties a_Connection. */
        void Unsubscribe( Connection& a_Connection ) { Disconnect( m_OnChanged, a_Connection ); }


        /** @brief Retrieves the current value. */
        const T& Get() const noexcept { return m_Value; }

        /**
         * @brief Sets a new value and notifies every subscriber.
         * @note Subscribers get a reference to the stored value. If one of them calls Set, every subscriber is notified
         *       of the new value from inside that call, and the subscribers after it are then also called with the
         *       (now new) stored value, so they hear it twice.
         * @tparam U A type that is convertible to T. The value is perfectly forwarded to the internal storage.
         * @param a_Value The new value to set.
         */
        template<std::convertible_to<T> U>
        void Set( U&& a_Value )
        {
            if constexpr ( std::equality_comparable<T> && CompareBeforeNotify )
            {
                T newValue = static_cast<T>( std::forward<U>( a_Value ) );
                if ( m_Value == newValue )
                    return;

                m_Value = std::move( newValue );
            }
            else
            {
                m_Value = std::forward<U>( a_Value );
            }

            Emit( m_OnChanged, m_Value );
        }

        /** @brief Implicit conversion operator to allow Observable<T> to be used as T. */
        operator const T&() const noexcept { return m_Value; }

    private:
        SignalType m_OnChanged;
        T          m_Value;
    };

} // namespace RatUI

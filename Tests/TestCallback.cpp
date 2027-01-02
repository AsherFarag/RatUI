/**
 * @file TestCallback.cpp
 * @brief Tests for Callback, Signal, Connection, the collectors and Observable.
 */

#include "TestCommon.h"

// =============================================================================
// Callback
// =============================================================================

TEST_CASE( "Callback: Invoke on a void callback calls it, or does nothing without a target", "[callback]" )
{
    int calls = 0;
    Callback<void( int )> callback;
    REQUIRE_FALSE( IsBound( callback ) );
    Invoke( callback, 1 );
    REQUIRE( calls == 0 );

    callback = [&]( int a_Value ) { calls += a_Value; };
    REQUIRE( IsBound( callback ) );

    const int value = 5; // lvalue arguments deduce from the callback alone
    Invoke( callback, value );
    REQUIRE( calls == 5 );

    Unbind( callback );
    REQUIRE_FALSE( IsBound( callback ) );
}

TEST_CASE( "Callback: Invoke returns the result of a callback that returns a value", "[callback]" )
{
    Callback<int( int, int )> add = []( int a_A, int a_B ) { return a_A + a_B; };
    int a = 2;
    REQUIRE( Invoke( add, a, 3 ) == 5 );
}

TEST_CASE( "Callback: TryInvoke reports whether it ran", "[callback]" )
{
    SECTION( "void" )
    {
        int calls = 0;
        Callback<void()> callback;
        REQUIRE_FALSE( TryInvoke( callback ) );

        callback = [&] { ++calls; };
        REQUIRE( TryInvoke( callback ) );
        REQUIRE( calls == 1 );
    }

    SECTION( "with a result" )
    {
        Callback<int( int )> twice;
        int result = -1;
        REQUIRE_FALSE( TryInvoke( twice, result, 4 ) );
        REQUIRE( result == -1 ); // Untouched without a target.

        twice = []( int a_Value ) { return a_Value * 2; };
        REQUIRE( TryInvoke( twice, result, 4 ) );
        REQUIRE( result == 8 );
    }
}

TEST_CASE( "Callback: InvokeOr falls back without a target", "[callback]" )
{
    Callback<String( const String& )> shout;
    REQUIRE( InvokeOr( shout, "none", String( "hi" ) ) == "none" );

    shout = []( const String& a_Text ) { return a_Text + "!"; };
    REQUIRE( InvokeOr( shout, "none", String( "hi" ) ) == "hi!" );
}

TEST_CASE( "Callback: InvokeOr moves the fallback, so move-only results work", "[callback]" )
{
    Callback<Unique<int>()> make;
    Unique<int> fallback = InvokeOr( make, MakeUnique<int>( 1 ) );
    REQUIRE( *fallback == 1 );

    make = [] { return MakeUnique<int>( 2 ); };
    REQUIRE( *InvokeOr( make, Unique<int>{} ) == 2 );
}

// =============================================================================
// Signal
// =============================================================================

TEST_CASE( "Signal: Emit calls every target in connection order", "[signal]" )
{
    Signal<void( int )> signal;
    REQUIRE( Empty( signal ) );
    Emit( signal, 1 ); // No targets, no state yet.

    Array<int> order;
    Connect( signal, [&]( int a_Value ) { PushBack( order, a_Value * 1 ); } );
    Connect( signal, [&]( int a_Value ) { PushBack( order, a_Value * 2 ); } );
    Connect( signal, [&]( int a_Value ) { PushBack( order, a_Value * 3 ); } );
    REQUIRE( Size( signal ) == 3 );

    int value = 10;
    Emit( signal, value );
    REQUIRE( order == Array<int>{ 10, 20, 30 } );
}

TEST_CASE( "Signal: a Callback with no target isn't connected", "[signal]" )
{
    Signal<void()> signal;
    Connection connection = Connect( signal, Callback<void()>{} );
    REQUIRE( Empty( signal ) );
    REQUIRE_FALSE( IsConnected( signal, connection ) );
}

TEST_CASE( "Signal: Disconnect removes one target", "[signal]" )
{
    Signal<void()> signal;
    int a = 0, b = 0;
    Connection first  = Connect( signal, [&] { ++a; } );
    Connection second = Connect( signal, [&] { ++b; } );
    REQUIRE( IsConnected( signal, first ) );

    Disconnect( signal, first );
    REQUIRE_FALSE( IsConnected( signal, first ) );
    REQUIRE( Size( signal ) == 1 );

    Emit( signal );
    REQUIRE( a == 0 );
    REQUIRE( b == 1 );

    Disconnect( signal, second );
    REQUIRE( Empty( signal ) );
    Emit( signal );
    REQUIRE( b == 1 );

    Disconnect( signal, second ); // Twice is harmless.
}

TEST_CASE( "Signal: DisconnectAll removes every target", "[signal]" )
{
    Signal<void()> signal;
    int calls = 0;
    Connection connection = Connect( signal, [&] { ++calls; } );
    Connect( signal, [&] { ++calls; } );

    DisconnectAll( signal );
    REQUIRE( Empty( signal ) );
    REQUIRE_FALSE( IsConnected( signal, connection ) );
    Emit( signal );
    REQUIRE( calls == 0 );
}

TEST_CASE( "Signal: a connection from another signal is ignored", "[signal]" )
{
    STATIC_REQUIRE( std::is_trivially_copyable_v<Connection> );
    STATIC_REQUIRE( std::is_trivially_destructible_v<Connection> );

    Signal<void()> signal, other;
    int calls = 0;
    Connection mine   = Connect( signal, [&] { ++calls; } );
    Connection theirs = Connect( other, [] {} );
    REQUIRE( mine != theirs ); // Ids are unique across signals.

    REQUIRE_FALSE( IsConnected( signal, theirs ) );
    Disconnect( signal, theirs );
    REQUIRE( IsConnected( signal, mine ) );
    REQUIRE( IsConnected( other, theirs ) ); // Left as it was, so its own signal can still disconnect it.
    Disconnect( other, theirs );
    REQUIRE( Empty( other ) );
    REQUIRE( IsConnected( other, Connect( other, [] {} ) ) );

    Emit( signal );
    REQUIRE( calls == 1 );
}

TEST_CASE( "Signal: moving keeps the connections", "[signal]" )
{
    Signal<void()> signal;
    int calls = 0;
    Connection connection = Connect( signal, [&] { ++calls; } );

    Signal<void()> moved = std::move( signal );
    Emit( moved );
    REQUIRE( calls == 1 );
    REQUIRE( IsConnected( moved, connection ) );
}

// =============================================================================
// Signal: changes during an emit
// =============================================================================

TEST_CASE( "Signal: a target connected during an emit is first called by the next one", "[signal][reentrancy]" )
{
    Signal<void()> signal;
    int late = 0;
    bool connected = false;
    Connect( signal, [&]
    {
        if ( !connected )
        {
            connected = true;
            Connect( signal, [&] { ++late; } );
        }
    } );

    Emit( signal );
    REQUIRE( late == 0 );
    REQUIRE( Size( signal ) == 2 );

    Emit( signal );
    REQUIRE( late == 1 );
}

TEST_CASE( "Signal: a target disconnected during an emit isn't called", "[signal][reentrancy]" )
{
    Signal<void()> signal;
    Connection second;
    int secondCalls = 0;
    Connect( signal, [&] { Disconnect( signal, second ); } );
    second = Connect( signal, [&] { ++secondCalls; } );

    Emit( signal );
    REQUIRE( secondCalls == 0 );
    REQUIRE( Size( signal ) == 1 );
}

TEST_CASE( "Signal: a target may disconnect itself, and its captures live until it returns", "[signal][reentrancy]" )
{
    Signal<void()> signal;
    Connection self;
    Shared<int> counter = MakeShared<int>( 0 );
    self = Connect( signal, [&signal, &self, counter]
    {
        Disconnect( signal, self );
        ++*counter; // The lambda is still alive here.
    } );

    Emit( signal );
    Emit( signal );
    REQUIRE( *counter == 1 );
    REQUIRE( Empty( signal ) );
}

TEST_CASE( "Signal: a target connected then disconnected in the same emit never runs", "[signal][reentrancy]" )
{
    Signal<void()> signal;
    int late = 0;
    Connect( signal, [&]
    {
        Connection pending = Connect( signal, [&] { ++late; } );
        Disconnect( signal, pending );
    } );

    Emit( signal );
    Emit( signal );
    REQUIRE( late == 0 );
    REQUIRE( Size( signal ) == 1 );
}

TEST_CASE( "Signal: nested emits call every target", "[signal][reentrancy]" )
{
    Signal<void( int )> signal;
    Array<int> seen;
    Connect( signal, [&]( int a_Depth )
    {
        PushBack( seen, a_Depth );
        if ( a_Depth == 0 )
            Emit( signal, 1 );
    } );
    Connect( signal, [&]( int a_Depth ) { PushBack( seen, a_Depth + 10 ); } );

    Emit( signal, 0 );
    REQUIRE( seen == Array<int>{ 0, 1, 11, 10 } );
}

TEST_CASE( "Signal: a target may destroy the signal", "[signal][reentrancy]" )
{
    Unique<Signal<void()>> signal = MakeUnique<Signal<void()>>();
    int after = 0;
    Connect( *signal, [&] { signal.reset(); } );
    Connect( *signal, [&] { ++after; } );

    Emit( *signal );
    REQUIRE( signal == nullptr );
    REQUIRE( after == 0 );
}

// =============================================================================
// Signal: return values
// =============================================================================

TEST_CASE( "Signal: EmitWith hands every result to a collector", "[signal][collect]" )
{
    Signal<int( int )> signal;
    Connect( signal, []( int a_Value ) { return a_Value + 1; } );
    Connect( signal, []( int a_Value ) { return a_Value + 2; } );

    SECTION( "All" )
    {
        Collect::All<int> all;
        EmitWith( signal, all, 10 );
        REQUIRE( all.Results == Array<int>{ 11, 12 } );
    }

    SECTION( "Last" )
    {
        Collect::Last<int> last;
        EmitWith( signal, last, 10 );
        REQUIRE( last.Result == 12 );

        Signal<int( int )> empty;
        Collect::Last<int> none;
        EmitWith( empty, none, 10 );
        REQUIRE_FALSE( none.Result.has_value() );
    }

    SECTION( "A lambda collector" )
    {
        int sum = 0;
        EmitWith( signal, [&]( int a_Result ) { sum += a_Result; }, 0 );
        REQUIRE( sum == 3 );
    }

    SECTION( "Emit ignores the results" )
    {
        Emit( signal, 0 );
    }
}

TEST_CASE( "Signal: Collect::UntilTrue stops at the first target that handles it", "[signal][collect]" )
{
    Signal<bool( int )> signal;
    Array<int> asked;
    Connect( signal, [&]( int ) { PushBack( asked, 1 ); return false; } );
    Connect( signal, [&]( int ) { PushBack( asked, 2 ); return true; } );
    Connect( signal, [&]( int ) { PushBack( asked, 3 ); return true; } );

    Collect::UntilTrue handled;
    EmitWith( signal, handled, 0 );
    REQUIRE( handled.Handled );
    REQUIRE( asked == Array<int>{ 1, 2 } );
}

// =============================================================================
// Observable
// =============================================================================

TEST_CASE( "Observable: every subscriber is notified, and Unsubscribe removes one", "[callback][observable]" )
{
    Observable<int> value{ 1 };
    Array<int> first, second;

    Connection a = value.Subscribe( [&]( const int& a_Value ) { PushBack( first, a_Value ); } );
    value.Subscribe( [&]( const int& a_Value ) { PushBack( second, a_Value ); }, false );

    value.Set( 2 );
    value.Set( 2 ); // Unchanged, so no notification.
    value = 3;

    REQUIRE( first  == Array<int>{ 1, 2, 3 } );
    REQUIRE( second == Array<int>{ 2, 3 } );

    value.Unsubscribe( a );
    value.Set( 4 );
    REQUIRE( first  == Array<int>{ 1, 2, 3 } );
    REQUIRE( second == Array<int>{ 2, 3, 4 } );
}

TEST_CASE( "Signal: a target's destructor may disconnect another target", "[signal][reentrancy]" )
{
    struct Owner
    {
        Signal<void()>* Source{ nullptr };
        Connection      Other;
        ~Owner() { Disconnect( *Source, Other ); }
    };

    Signal<void()> signal;
    int calls = 0;
    Connect( signal, [&] { ++calls; } );
    Connection target;
    {
        Shared<Owner> owner = MakeShared<Owner>();
        owner->Source = &signal;
        owner->Other  = Connect( signal, [&] { ++calls; } );
        target = Connect( signal, [owner] {} ); // The closure owns the Owner, and so the other connection.
        Connect( signal, [&] { ++calls; } );
    }
    REQUIRE( Size( signal ) == 4 );

    Disconnect( signal, target ); // Destroying the closure disconnects Other from inside Disconnect.
    REQUIRE( Size( signal ) == 2 );

    Emit( signal );
    REQUIRE( calls == 2 );
}

TEST_CASE( "Signal: Disconnect accepts a stale connection, and Unsubscribe removes a subscriber", "[signal]" )
{
    Signal<void()> signal;
    Connection kept = Connect( signal, [] {} );
    Connection old  = kept;
    Disconnect( signal, kept );
    Disconnect( signal, old ); // old still names the disconnected target: a stale handle.
    REQUIRE_FALSE( IsConnected( signal, old ) );

    REQUIRE( Empty( signal ) );

    Observable<int> value{ 0 };
    int calls = 0;
    Connection subscriber = value.Subscribe( [&]( const int& ) { ++calls; }, false );
    value.Unsubscribe( subscriber );
    value.Set( 1 );
    REQUIRE( calls == 0 );
}

TEST_CASE( "Signal: a disconnected target's closure may destroy the signal as the emit ends", "[signal][reentrancy]" )
{
    struct Owner
    {
        Signal<void()> OnDone;
    };

    // A one-shot target holding the last reference to the signal's owner: freeing its closure after the emit frees
    // the signal too.
    Shared<Owner>      owner = MakeShared<Owner>();
    Signal<void()>*    signal = &owner->OnDone;
    Shared<Connection> self = MakeShared<Connection>();
    int calls = 0;
    *self = Connect( owner->OnDone, [owner, signal, self, &calls] { ++calls; Disconnect( *signal, *self ); } );
    owner.reset();

    Emit( *signal );
    REQUIRE( calls == 1 );
}

TEST_CASE( "Signal: a target connected by a dead closure's destructor keeps its place in line", "[signal][reentrancy]" )
{
    struct ConnectOnDestroy
    {
        Signal<void()>* Source{ nullptr };
        Array<int>*     Order{ nullptr };
        ~ConnectOnDestroy() { Connect( *Source, [order = Order] { PushBack( *order, 3 ); } ); }
    };

    Signal<void()> signal;
    Array<int>     order;
    Shared<Connection> self = MakeShared<Connection>();
    {
        Shared<ConnectOnDestroy> guard = MakeShared<ConnectOnDestroy>( &signal, &order );
        *self = Connect( signal, [&signal, &order, self, guard]
        {
            Disconnect( signal, *self );
            Connect( signal, [&order] { PushBack( order, 2 ); } ); // Connected before the destructor's target.
        } );
    }

    Emit( signal ); // Connects 2, then freeing the closure connects 3.
    REQUIRE( Empty( order ) );

    Emit( signal );
    REQUIRE( order == Array<int>{ 2, 3 } );
}

TEST_CASE( "Signal: Disconnect empties a handle that the disconnected closure owns before freeing it", "[signal][connection]" )
{
    // The closure owns the handle, so Disconnect must empty it before freeing the closure.
    struct OwnedHandle
    {
        Connection Handle;
        bool*      SawEmpty{ nullptr };
        ~OwnedHandle() { *SawEmpty = Handle == Connection{}; }
    };

    Signal<void()> signal;
    bool           sawEmpty = false;
    Shared<OwnedHandle> owned = MakeShared<OwnedHandle>( Connection{}, &sawEmpty );
    OwnedHandle*        raw   = owned.get();
    raw->Handle = Connect( signal, [owned] {} );
    owned.reset(); // Now only the closure owns it.

    Disconnect( signal, raw->Handle );
    REQUIRE( sawEmpty );
    REQUIRE( Empty( signal ) );
}

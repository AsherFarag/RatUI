/**
 * @file TestOverride.cpp
 * @brief Builds Callback, Signal and Observable with a user Callback (RatUICallbackImpl.h) and a user Shared
 *        (RatUIMemoryImpl.h), found on this target's include path. A plain program: it returns non-zero on failure.
 */

#include <RatUI/Core.h>
#include <cstdio>

using namespace RatUI;

static int g_Failures = 0;

#define CHECK_THAT( expr ) do { if ( !( expr ) ) { std::printf( "FAILED: %s (line %d)\n", #expr, __LINE__ ); ++g_Failures; } } while ( 0 )

int main()
{
    static_assert( std::is_same_v<Callback<int( int )>, RatUITest::TestFunction<int( int )>> );
    static_assert( std::is_same_v<Shared<int>, RatUITest::TestShared<int>> );

    // Callback
    Callback<int( int )> twice = []( int a_Value ) { return a_Value * 2; };
    CHECK_THAT( IsBound( twice ) );
    CHECK_THAT( Invoke( twice, 4 ) == 8 );
    int result = 0;
    CHECK_THAT( TryInvoke( twice, result, 5 ) && result == 10 );
    Unbind( twice );
    CHECK_THAT( InvokeOr( twice, -1, 5 ) == -1 );

    // Signal and Observable, built on the user Callback.
    RatUITest::g_Invocations = 0;
    Signal<void( int )> signal;
    int sum = 0;
    Connect( signal, [&]( int a_Value ) { sum += a_Value; } );
    Connection       b = Connect( signal, [&]( int a_Value ) { sum += a_Value * 10; } );
    Emit( signal, 1 );
    CHECK_THAT( sum == 11 );
    CHECK_THAT( RatUITest::g_Invocations == 2 );

    Disconnect( signal, b );
    Emit( signal, 1 );
    CHECK_THAT( sum == 12 );

    Signal<bool()> handled;
    Connect( handled, [] { return true; } );
    Collect::UntilTrue until;
    EmitWith( handled, until );
    CHECK_THAT( until.Handled );

    Observable<int> value{ 1 };
    int seen = 0;
    value.Subscribe( [&]( const int& a_Value ) { seen = a_Value; } );
    value.Set( 3 );
    CHECK_THAT( seen == 3 );

    // The user Shared is usable alongside.
    Shared<int> shared = MakeShared<int>( 7 );
    CHECK_THAT( *shared == 7 );

    if ( g_Failures == 0 )
        std::printf( "All override checks passed\n" );
    return g_Failures == 0 ? 0 : 1;
}

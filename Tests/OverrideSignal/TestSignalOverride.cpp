/**
 * @file TestSignalOverride.cpp
 * @brief Runs RatUI's own users of Signal (Observable, AnimationClip) against the minimal user signal in
 *        RatUISignalImpl.h. A plain program: it returns non-zero on failure.
 */

#include <RatUI/Core.h>
#include <RatUI/Animation/Animation.h>
#include <cstdio>

using namespace RatUI;

static int g_Failures = 0;

#define CHECK_THAT( expr ) do { if ( !( expr ) ) { std::printf( "FAILED: %s (line %d)\n", #expr, __LINE__ ); ++g_Failures; } } while ( 0 )

int main()
{
    Signal<void( int )> signal;
    int sum = 0;
    Connect( signal, [&]( int a_Value ) { sum += a_Value; } );
    Connect( signal, [&]( int a_Value ) { sum += a_Value * 10; } );
    Emit( signal, 1 );
    CHECK_THAT( sum == 11 );

    Observable<int> value{ 1 };
    int seen = 0, calls = 0;
    value.Subscribe( [&]( const int& a_Value ) { seen = a_Value; ++calls; } );
    value.Subscribe( {} ); // RatUI must not hand an empty callback to the user's Connect.
    value.Set( 3 );
    CHECK_THAT( seen == 3 && calls == 2 );

    int completed = 0;
    f32 animated  = 0.f;
    AnimationClip clip;
    clip.WithDuration( 1.f ).WithOnComplete( [&] { ++completed; } ).WithOnStart( {} );
    clip.AddTrack<f32>( 0.f, 1.f, [&]( const f32& a_Value ) { animated = a_Value; } );
    AnimationPlayer player;
    player.AddClip( StringID{ "Clip" }, std::move( clip ) );
    player.Play( StringID{ "Clip" } );
    player.Tick( 2.f );
    CHECK_THAT( completed == 1 );
    CHECK_THAT( animated == 1.f );

    if ( g_Failures == 0 )
        std::printf( "All signal override checks passed\n" );
    return g_Failures == 0 ? 0 : 1;
}

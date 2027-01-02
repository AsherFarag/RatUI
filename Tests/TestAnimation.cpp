#include "TestCommon.h"
#include <RatUI/Animation/Animation.h>

using namespace RatUI::Literals;

TEST_CASE( "Animation: a clip built in one expression can be handed to a player", "[animation]" )
{
    f32 value     = -1.f;
    int completed = 0;

    AnimationPlayer player;
    player.AddClip( "Fade"_id, AnimationClip{}
        .WithDuration( 1.f )
        .WithEasing( EaseLinear{} )
        .WithOnComplete( [&] { ++completed; } )
        .AddTrack( 0.f, 1.f, [&]( const f32& a_Value ) { value = a_Value; } ) );

    player.Play( "Fade"_id );
    player.Tick( 0.5f );
    REQUIRE( value == Catch::Approx( 0.5f ) );

    player.Tick( 0.6f );
    REQUIRE( value == Catch::Approx( 1.f ) );
    REQUIRE( completed == 1 );
}

TEST_CASE( "Animation: EaseOutElastic starts at 0, overshoots and ends at 1", "[animation]" )
{
    const EaseOutElastic ease{};
    REQUIRE( ease( 0.f ) == 0.f );
    REQUIRE( ease( 1.f ) == 1.f );
    REQUIRE( std::abs( ease( 0.001f ) ) < 0.05f );
    REQUIRE( ease( 0.15f ) == Catch::Approx( 1.3536f ).margin( 0.001 ) );
}

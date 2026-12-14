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

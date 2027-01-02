#include "TestSceneCommon.h"
#include <RatUI/Widget/WidgetBuilder.h>
#include <catch2/generators/catch_generators.hpp>
#include <utility>

using namespace RatUI::Literals;

namespace
{
    /** @brief Lets the tests see which widgets the scene is updating. */
    struct UpdateScene : RatUI::Scene
    {
        using RatUI::Scene::Scene;
        size UpdatingCount() const { return Size( m_Updating ); }
    };

    struct UpdateLog
    {
        int         Updates{ 0 };
        int         Destroyed{ 0 };
        UpdateEvent Last{};
    };

    struct UpdateProbe : IWidget
    {
        UpdateLog&                    Log;
        Callback<void( UpdateProbe& )> OnUpdated;

        UpdateProbe( UpdateLog& a_Log, EUpdateMode a_Mode = EUpdateMode::Never ) : IWidget( WidgetTraits{ .Update = a_Mode } ), Log( a_Log ) {}

        void OnUpdate( const UpdateEvent& a_Event ) override
        {
            ++Log.Updates;
            Log.Last = a_Event;
            Invoke( OnUpdated, *this );
        }

        void OnDestroy() override { ++Log.Destroyed; }
    };

    struct LongPressProbe : UpdateProbe
    {
        Callback<void()> OnLongPressed;

        explicit LongPressProbe( UpdateLog& a_Log ) : UpdateProbe( a_Log ) { SetInteractable( true ); }

        Reply OnLongPress( const LongPressEvent& ) override
        {
            Invoke( OnLongPressed );
            return Reply::Handled();
        }
    };

    struct UpdateFixture
    {
        UIContext    UI;
        UpdateScene  Scene{ UI };
        PanelWidget* Root{ nullptr };

        UpdateFixture()
        {
            Root = Scene.CreateRootWidget<PanelWidget>();
            Root->GetLayout().LayoutType( ELayoutType::Vertical );
        }

        UpdateProbe* Add( UpdateLog& a_Log, EUpdateMode a_Mode = EUpdateMode::Never, NodeID a_Parent = c_InvalidNodeID )
        {
            return Scene.CreateWidget<UpdateProbe>( a_Parent == c_InvalidNodeID ? Root->GetLayoutID() : a_Parent, a_Log, a_Mode );
        }

        /** @brief Resets the scene and builds a new root with an Always probe in it. */
        void Rebuild( UpdateLog& a_Fresh )
        {
            Scene.Reset();
            Root = Scene.CreateRootWidget<PanelWidget>();
            Add( a_Fresh, EUpdateMode::Always );
        }

        void Layout() { Scene.UpdateLayout( { 400_u, 300_u } ); }
    };
}

TEST_CASE( "A widget is updated only when its update mode asks for it", "[update]" )
{
    UpdateFixture f;
    UpdateLog     never, visible;
    f.Add( never );
    f.Add( visible, EUpdateMode::WhenVisible );

    REQUIRE( f.Scene.UpdatingCount() == 1 );

    f.Scene.Tick( 0.25 );
    f.Scene.Tick( 0.25 );

    REQUIRE( never.Updates == 0 );
    REQUIRE( visible.Updates == 2 );
    REQUIRE( visible.Last.DeltaSeconds == Catch::Approx( 0.25f ) );
    REQUIRE( visible.Last.Time == Catch::Approx( 0.5 ) );
}

TEST_CASE( "WhenVisible stops while the widget or something it is inside is hidden; Always keeps going", "[update]" )
{
    UpdateFixture f;
    UpdateLog     visible, always;
    PanelWidget*  panel = f.Scene.CreateWidget<PanelWidget>( f.Root->GetLayoutID() );
    UpdateProbe*  probe = f.Add( visible, EUpdateMode::WhenVisible, panel->GetLayoutID() );
    f.Add( always, EUpdateMode::Always, panel->GetLayoutID() );

    probe->GetLayout().Visibility( EVisibility::Hidden );
    f.Scene.Tick( 0.1 );
    REQUIRE( visible.Updates == 0 );
    REQUIRE( always.Updates == 1 );

    probe->GetLayout().Visibility( EVisibility::Visible );
    panel->GetLayout().Visibility( EVisibility::Collapsed );
    f.Scene.Tick( 0.1 );
    REQUIRE( visible.Updates == 0 );
    REQUIRE( always.Updates == 2 );

    panel->GetLayout().Visibility( EVisibility::Visible );
    f.Scene.Tick( 0.1 );
    REQUIRE( visible.Updates == 1 );
    REQUIRE( always.Updates == 3 );
}

TEST_CASE( "SetUpdateMode starts and stops updates without listing the widget twice", "[update]" )
{
    UpdateFixture f;
    UpdateLog     log;
    UpdateProbe*  probe = f.Add( log );

    f.Scene.Tick( 0.1 );
    REQUIRE( log.Updates == 0 );
    REQUIRE( f.Scene.UpdatingCount() == 0 );

    probe->SetUpdateMode( EUpdateMode::Always );
    probe->SetUpdateMode( EUpdateMode::Never );
    probe->SetUpdateMode( EUpdateMode::Always );
    f.Scene.Tick( 0.1 );
    REQUIRE( log.Updates == 1 );
    REQUIRE( f.Scene.UpdatingCount() == 1 );

    probe->SetUpdateMode( EUpdateMode::Never );
    f.Scene.Tick( 0.1 );
    REQUIRE( log.Updates == 1 );
    REQUIRE( f.Scene.UpdatingCount() == 0 );

    // Stopped and started again between two ticks: still listed once.
    probe->SetUpdateMode( EUpdateMode::Always );
    f.Scene.Tick( 0.1 );
    probe->SetUpdateMode( EUpdateMode::Never );
    probe->SetUpdateMode( EUpdateMode::Always );
    f.Scene.Tick( 0.1 );
    REQUIRE( log.Updates == 3 );
    REQUIRE( f.Scene.UpdatingCount() == 1 );
}

TEST_CASE( "Widgets are updated in the order they began updating", "[update]" )
{
    UpdateFixture f;
    UpdateLog     a, b;
    Array<int>    order;
    UpdateProbe*  first  = f.Add( a );
    UpdateProbe*  second = f.Add( b, EUpdateMode::Always );
    first->OnUpdated  = [&]( UpdateProbe& ) { order.push_back( 1 ); };
    second->OnUpdated = [&]( UpdateProbe& ) { order.push_back( 2 ); };
    first->SetUpdateMode( EUpdateMode::Always );

    f.Scene.Tick( 0.1 );
    REQUIRE( order == Array<int>{ 2, 1 } );
}

TEST_CASE( "A destroyed widget is not updated, and the widget that takes its slot is updated once per Tick", "[update]" )
{
    UpdateFixture f;
    UpdateLog     gone, reused;
    const NodeID  goneID = f.Add( gone, EUpdateMode::Always )->GetLayoutID();

    f.Scene.DestroyWidget( goneID );
    f.Layout(); // Destroys it.
    const NodeID reusedID = f.Add( reused, EUpdateMode::Always )->GetLayoutID();
    REQUIRE( NodeIDTraits<NodeID>::Index( reusedID ) == NodeIDTraits<NodeID>::Index( goneID ) );
    REQUIRE_FALSE( reusedID == goneID );

    f.Scene.Tick( 0.1 );
    REQUIRE( gone.Destroyed == 1 );
    REQUIRE( gone.Updates == 0 );
    REQUIRE( reused.Updates == 1 );
    REQUIRE( f.Scene.UpdatingCount() == 1 );
}

TEST_CASE( "A widget queued for destruction is destroyed by Tick before the updates", "[update]" )
{
    UpdateFixture f;
    UpdateLog     log;
    UpdateProbe*  probe = f.Add( log, EUpdateMode::Always );

    f.Scene.DestroyWidget( probe->GetLayoutID() );
    f.Scene.Tick( 0.1 );
    REQUIRE( log.Destroyed == 1 );
    REQUIRE( log.Updates == 0 );
}

TEST_CASE( "OnUpdate can create and destroy widgets", "[update]" )
{
    UpdateFixture f;
    UpdateLog     parent, child;
    UpdateProbe*  probe = f.Add( parent, EUpdateMode::Always );
    probe->OnUpdated = [&]( UpdateProbe& a_Probe )
    {
        if ( parent.Updates == 1 )
            f.Add( child, EUpdateMode::Always );
        else
            f.Scene.DestroyWidget( a_Probe.GetLayoutID() );
    };

    f.Scene.Tick( 0.1 );
    REQUIRE( child.Updates == 0 ); // Created during the pass: first updated on the next Tick.

    f.Scene.Tick( 0.1 );
    REQUIRE( parent.Updates == 2 );
    REQUIRE( child.Updates == 1 );

    f.Scene.Tick( 0.1 );
    REQUIRE( parent.Destroyed == 1 );
    REQUIRE( parent.Updates == 2 );
    REQUIRE( child.Updates == 2 );
    REQUIRE( f.Scene.UpdatingCount() == 1 );
}

TEST_CASE( "A playing animation advances on Tick, hidden or not, and the widget stops updating when it ends", "[update][animation]" )
{
    UpdateFixture f;
    UpdateLog     log;
    UpdateProbe*  probe     = f.Add( log );
    f32           value     = -1.f;
    int           completed = 0;

    probe->AddAnimation( "Fade"_id, AnimationClip{} )
        .WithDuration( 1.f )
        .WithEasing( EaseLinear{} )
        .WithOnComplete( [&] { ++completed; } )
        .AddTrack( 0.f, 1.f, [&]( const f32& a_Value ) { value = a_Value; } );

    f.Scene.Tick( 0.5 );
    REQUIRE( value == -1.f ); // Not playing yet.
    REQUIRE( f.Scene.UpdatingCount() == 0 );

    probe->GetLayout().Visibility( EVisibility::Hidden );
    probe->PlayAnimation( "Fade"_id );
    REQUIRE( value == 0.f );
    REQUIRE( f.Scene.UpdatingCount() == 1 );

    f.Scene.Tick( 0.5 );
    REQUIRE( value == Catch::Approx( 0.5f ) );
    REQUIRE( completed == 0 );

    f.Scene.Tick( 0.6 );
    REQUIRE( value == Catch::Approx( 1.f ) );
    REQUIRE( completed == 1 );
    REQUIRE( f.Scene.UpdatingCount() == 0 );
    REQUIRE( log.Updates == 0 ); // Animating doesn't call OnUpdate.
}

TEST_CASE( "A paused animation stops the widget updating until it is resumed", "[update][animation]" )
{
    UpdateFixture f;
    UpdateLog     log;
    UpdateProbe*  probe = f.Add( log );
    f32           value = 0.f;

    probe->AddAnimation( "Fade"_id, AnimationClip{} )
        .WithDuration( 1.f )
        .WithEasing( EaseLinear{} )
        .AddTrack( 0.f, 1.f, [&]( const f32& a_Value ) { value = a_Value; } );

    probe->PlayAnimation( "Fade"_id );
    f.Scene.Tick( 0.25 );
    probe->PauseAnimation( "Fade"_id );
    f.Scene.Tick( 0.25 );
    REQUIRE( value == Catch::Approx( 0.25f ) );
    REQUIRE( f.Scene.UpdatingCount() == 0 );

    probe->ResumeAnimation( "Fade"_id );
    f.Scene.Tick( 0.25 );
    REQUIRE( value == Catch::Approx( 0.5f ) );
    REQUIRE( f.Scene.UpdatingCount() == 1 );
}

TEST_CASE( "What an animation changes in Tick is laid out by the UpdateLayout of the same frame", "[update][animation]" )
{
    UpdateFixture f;
    UpdateLog     log;
    UpdateProbe*  probe = f.Add( log );
    probe->GetLayout().FixedWidth( 10_u ).FixedHeight( 10_u );
    f.Layout();

    probe->AddAnimation( "Grow"_id, AnimationClip{} )
        .WithDuration( 1.f )
        .WithEasing( EaseLinear{} )
        .AddTrack( 10_u, 110_u, [probe]( const Unit& a_Width ) { probe->GetLayout().FixedWidth( a_Width ); } );

    probe->PlayAnimation( "Grow"_id );
    f.Scene.Tick( 0.5 );
    f.Layout();
    REQUIRE_UNIT( probe->GetLayout().Layout.ParentRect.Size[0], 60.f );
}

TEST_CASE( "A WhenVisible widget created inside a collapsed or hidden parent is not updated", "[update]" )
{
    UpdateFixture f;
    UpdateLog     collapsed, hidden;
    PanelWidget*  collapsedPanel = f.Scene.CreateWidget<PanelWidget>( f.Root->GetLayoutID() );
    PanelWidget*  hiddenPanel    = f.Scene.CreateWidget<PanelWidget>( f.Root->GetLayoutID() );
    collapsedPanel->GetLayout().Visibility( EVisibility::Collapsed );
    hiddenPanel->GetLayout().Visibility( EVisibility::Hidden );

    f.Add( collapsed, EUpdateMode::WhenVisible, collapsedPanel->GetLayoutID() );
    f.Add( hidden, EUpdateMode::WhenVisible, hiddenPanel->GetLayoutID() );

    f.Scene.Tick( 0.1 );
    f.Layout();
    f.Scene.Tick( 0.1 );
    REQUIRE( collapsed.Updates == 0 );
    REQUIRE( hidden.Updates == 0 );

    collapsedPanel->GetLayout().Visibility( EVisibility::Visible );
    f.Scene.Tick( 0.1 );
    REQUIRE( collapsed.Updates == 1 );
}

TEST_CASE( "A widget can start updating and play an animation from its constructor", "[update][animation]" )
{
    struct SelfStarting : IWidget
    {
        int& Updates;
        f32  Value{ -1.f };

        explicit SelfStarting( int& a_Updates ) : Updates( a_Updates )
        {
            SetUpdateMode( EUpdateMode::Always );
            AddAnimation( "Fade"_id, AnimationClip{} )
                .WithDuration( 1.f )
                .WithEasing( EaseLinear{} )
                .AddTrack( 0.f, 1.f, [this]( const f32& a_Value ) { Value = a_Value; } );
            PlayAnimation( "Fade"_id );
        }

        void OnUpdate( const UpdateEvent& ) override { ++Updates; }
    };

    UpdateFixture f;
    int           updates = 0;
    SelfStarting* widget  = f.Scene.CreateWidget<SelfStarting>( f.Root->GetLayoutID(), updates );
    REQUIRE( f.Scene.UpdatingCount() == 1 );

    f.Scene.Tick( 0.5 );
    REQUIRE( updates == 1 );
    REQUIRE( widget->Value == Catch::Approx( 0.5f ) );
}

TEST_CASE( "Widgets destroyed without a Tick are dropped from the updating list by the next Tick", "[update]" )
{
    UpdateFixture f;
    UpdateLog     log;

    for ( int i = 0; i < 8; ++i )
    {
        UpdateProbe* probe = f.Add( log, EUpdateMode::Always );
        f.Scene.DestroyWidget( probe->GetLayoutID() );
        f.Layout(); // Destroys it.
    }

    f.Scene.Tick( 0.1 );
    REQUIRE( log.Destroyed == 8 );
    REQUIRE( log.Updates == 0 );
    REQUIRE( f.Scene.UpdatingCount() == 0 );
}

TEST_CASE( "AddAnimation replaces a clip that has the same ID", "[update][animation]" )
{
    UpdateFixture f;
    UpdateLog     log;
    UpdateProbe*  probe     = f.Add( log );
    int           completed = 0;
    int           applied   = 0;

    for ( int i = 0; i < 3; ++i )
    {
        probe->AddAnimation( "Fade"_id, AnimationClip{} )
            .WithDuration( 1.f )
            .WithOnComplete( [&] { ++completed; } )
            .AddTrack( 0.f, 1.f, [&]( const f32& ) { ++applied; } );
    }

    probe->PlayAnimation( "Fade"_id );
    applied = 0;
    f.Scene.Tick( 2.0 );
    REQUIRE( applied == 1 );
    REQUIRE( completed == 1 );
}

TEST_CASE( "Clips tick in the order they were added", "[update][animation]" )
{
    UpdateFixture f;
    UpdateLog     log;
    UpdateProbe*  probe = f.Add( log );
    String        order;

    probe->AddAnimation( "A"_id, AnimationClip{} ).AddTrack( 0.f, 1.f, [&]( const f32& ) { order += 'A'; } );
    probe->AddAnimation( "B"_id, AnimationClip{} ).AddTrack( 0.f, 1.f, [&]( const f32& ) { order += 'B'; } );
    probe->AddAnimation( "C"_id, AnimationClip{} ).AddTrack( 0.f, 1.f, [&]( const f32& ) { order += 'C'; } );

    probe->PlayAnimation( "C"_id );
    probe->PlayAnimation( "B"_id );
    probe->PlayAnimation( "A"_id );
    order.clear(); // Play applies the start values.
    f.Scene.Tick( 0.1 );
    REQUIRE( order == "ABC" );
}

TEST_CASE( "Replacing a clip keeps its place in the order", "[update][animation]" )
{
    UpdateFixture f;
    UpdateLog     log;
    UpdateProbe*  probe = f.Add( log );
    String        order;

    probe->AddAnimation( "A"_id, AnimationClip{} ).AddTrack( 0.f, 1.f, [&]( const f32& ) { order += 'A'; } );
    probe->AddAnimation( "B"_id, AnimationClip{} ).AddTrack( 0.f, 1.f, [&]( const f32& ) { order += 'B'; } );
    probe->AddAnimation( "C"_id, AnimationClip{} ).AddTrack( 0.f, 1.f, [&]( const f32& ) { order += 'C'; } );
    probe->AddAnimation( "A"_id, AnimationClip{} ).AddTrack( 0.f, 1.f, [&]( const f32& ) { order += 'a'; } );

    probe->PlayAnimation( "A"_id );
    probe->PlayAnimation( "B"_id );
    probe->PlayAnimation( "C"_id );
    order.clear();
    f.Scene.Tick( 0.1 );
    REQUIRE( order == "aBC" );
}

TEST_CASE( "Removing a clip leaves the others playing", "[update][animation]" )
{
    UpdateFixture f;
    UpdateLog     log;
    UpdateProbe*  probe = f.Add( log );
    String        order;

    probe->AddAnimation( "A"_id, AnimationClip{} ).AddTrack( 0.f, 1.f, [&]( const f32& ) { order += 'A'; } );
    probe->AddAnimation( "B"_id, AnimationClip{} ).AddTrack( 0.f, 1.f, [&]( const f32& ) { order += 'B'; } );
    probe->AddAnimation( "C"_id, AnimationClip{} ).AddTrack( 0.f, 1.f, [&]( const f32& ) { order += 'C'; } );

    probe->PlayAnimation( "A"_id );
    probe->PlayAnimation( "B"_id );
    probe->PlayAnimation( "C"_id );
    probe->RemoveAnimation( "B"_id );
    order.clear();
    f.Scene.Tick( 0.1 );
    REQUIRE( order == "AC" );
    REQUIRE( probe->FindAnimation( "A"_id ) != nullptr );
    REQUIRE( probe->FindAnimation( "B"_id ) == nullptr );
    REQUIRE( probe->FindAnimation( "C"_id ) != nullptr );
}

TEST_CASE( "A widget with many clips finds each by ID", "[update][animation]" )
{
    constexpr u64 c_Count = 20;

    UpdateFixture f;
    UpdateLog     log;
    UpdateProbe*  probe = f.Add( log );
    f32           value = -1.f;

    // Each clip's duration is its ID, to tell them apart.
    probe->AddAnimation( StringID{ u64{ 1 } }, AnimationClip{} )
        .WithDuration( 1.f )
        .WithEasing( EaseLinear{} )
        .AddTrack( 0.f, 1.f, [&]( const f32& a_Value ) { value = a_Value; } );
    for ( u64 id = 2; id <= c_Count; ++id )
        probe->AddAnimation( StringID{ id }, AnimationClip{} ).WithDuration( static_cast<f32>( id ) );

    for ( u64 id = 1; id <= c_Count; ++id )
    {
        const AnimationClip* clip = probe->FindAnimation( StringID{ id } );
        REQUIRE( clip != nullptr );
        REQUIRE( clip->Duration == static_cast<f32>( id ) );
    }

    probe->PlayAnimation( StringID{ u64{ 1 } } );
    f.Scene.Tick( 0.5 );
    REQUIRE( value == Catch::Approx( 0.5f ) );
}

TEST_CASE( "A clip's OnComplete can add clips, which first advance on the next Tick", "[update][animation]" )
{
    constexpr u64 c_Added = 10;

    UpdateFixture f;
    UpdateLog     log;
    UpdateProbe*  probe     = f.Add( log );
    f32           b         = -1.f;
    f32           c         = -1.f;
    int           completed = 0;

    probe->AddAnimation( "A"_id, AnimationClip{} )
        .WithDuration( 0.1f )
        .WithOnComplete( [&]
        {
            ++completed;
            probe->AddAnimation( "B"_id, AnimationClip{} )
                .WithDuration( 1.f )
                .WithEasing( EaseLinear{} )
                .AddTrack( 0.f, 1.f, [&]( const f32& a_Value ) { b = a_Value; } );
            for ( u64 id = 1; id < c_Added; ++id )
                probe->AddAnimation( StringID{ id }, AnimationClip{} ); // Enough to move the array.
            probe->PlayAnimation( "B"_id );
        } );
    probe->AddAnimation( "C"_id, AnimationClip{} )
        .WithDuration( 1.f )
        .WithEasing( EaseLinear{} )
        .AddTrack( 0.f, 1.f, [&]( const f32& a_Value ) { c = a_Value; } );

    probe->PlayAnimation( "A"_id );
    probe->PlayAnimation( "C"_id );
    f.Scene.Tick( 0.5 );
    REQUIRE( completed == 1 );
    REQUIRE( c == Catch::Approx( 0.5f ) );
    REQUIRE( b == 0.f );

    f.Scene.Tick( 0.25 );
    REQUIRE( completed == 1 );
    REQUIRE( b == Catch::Approx( 0.25f ) );
    REQUIRE( c == Catch::Approx( 0.75f ) );

    REQUIRE( probe->FindAnimation( "B"_id ) != nullptr );
    for ( u64 id = 1; id < c_Added; ++id )
        REQUIRE( probe->FindAnimation( StringID{ id } ) != nullptr );
}

TEST_CASE( "A clip's OnComplete can replace its own clip", "[update][animation]" )
{
    UpdateFixture f;
    UpdateLog     log;
    UpdateProbe*  probe     = f.Add( log );
    f32           value     = -1.f;
    int           completed = 0;

    probe->AddAnimation( "Fade"_id, AnimationClip{} )
        .WithDuration( 0.1f )
        .WithOnComplete( [&]
        {
            ++completed;
            probe->AddAnimation( "Fade"_id, AnimationClip{} )
                .WithDuration( 1.f )
                .WithEasing( EaseLinear{} )
                .AddTrack( 0.f, 1.f, [&]( const f32& a_Value ) { value = a_Value; } );
            probe->PlayAnimation( "Fade"_id );
        } );

    probe->PlayAnimation( "Fade"_id );
    f.Scene.Tick( 0.2 );
    REQUIRE( completed == 1 );
    REQUIRE( probe->FindAnimation( "Fade"_id )->Duration == 1.f );
    REQUIRE( probe->FindAnimation( "Fade"_id )->IsPlaying() );
    REQUIRE( value == 0.f );

    f.Scene.Tick( 0.5 );
    REQUIRE( value == Catch::Approx( 0.5f ) );
    REQUIRE( completed == 1 );
}

TEST_CASE( "A clip stopped by its own setter can add clips from its OnComplete", "[update][animation]" )
{
    constexpr u64 c_Added = 10;

    UpdateFixture f;
    UpdateLog     log;
    UpdateProbe*  probe     = f.Add( log );
    int           completed = 0;

    probe->AddAnimation( "Fade"_id, AnimationClip{} )
        .WithDuration( 1.f )
        .WithEasing( EaseLinear{} )
        .WithOnComplete( [&]
        {
            ++completed;
            for ( u64 id = 1; id <= c_Added; ++id )
                probe->AddAnimation( StringID{ id }, AnimationClip{} );
        } )
        .AddTrack( 0.f, 1.f, [&]( const f32& a_Value )
        {
            if ( a_Value >= 0.5f )
                probe->StopAnimation( "Fade"_id );
        } );

    probe->PlayAnimation( "Fade"_id );
    f.Scene.Tick( 0.6 );
    REQUIRE( completed == 1 );
    for ( u64 id = 1; id <= c_Added; ++id )
        REQUIRE( probe->FindAnimation( StringID{ id } ) != nullptr );

    f.Scene.Tick( 0.1 );
    REQUIRE( completed == 1 );
}

TEST_CASE( "A clip keeps its address when more clips are added", "[update][animation]" )
{
    UpdateFixture  f;
    UpdateLog      log;
    UpdateProbe*   probe = f.Add( log );
    AnimationClip& first = probe->AddAnimation( "First"_id, AnimationClip{} );

    for ( u64 id = 1; id <= 20; ++id )
        probe->AddAnimation( StringID{ id }, AnimationClip{} );
    REQUIRE( &first == probe->FindAnimation( "First"_id ) );

    probe->AddAnimation( "First"_id, AnimationClip{}.WithDuration( 2.f ) );
    REQUIRE( &first == probe->FindAnimation( "First"_id ) );
    REQUIRE( first.Duration == 2.f );
}

TEST_CASE( "A clip holds its start values for its delay", "[update][animation]" )
{
    UpdateFixture f;
    UpdateLog     log;
    UpdateProbe*  probe     = f.Add( log );
    f32           value     = -1.f;
    int           completed = 0;

    probe->AddAnimation( "Fade"_id, AnimationClip{} )
        .WithDelay( 1.f )
        .WithDuration( 1.f )
        .WithEasing( EaseLinear{} )
        .WithOnComplete( [&] { ++completed; } )
        .AddTrack( 0.f, 1.f, [&]( const f32& a_Value ) { value = a_Value; } );

    probe->PlayAnimation( "Fade"_id );
    f.Scene.Tick( 0.75 );
    REQUIRE( value == 0.f );

    f.Scene.Tick( 0.75 ); // 0.25 of the delay left, then 0.5 of the clip.
    REQUIRE( value == Catch::Approx( 0.5f ) );
    REQUIRE( completed == 0 );

    f.Scene.Tick( 0.6 );
    REQUIRE( completed == 1 );
}

TEST_CASE( "Playing a clip that is already playing leaves its repeat count alone", "[update][animation]" )
{
    UpdateFixture f;
    UpdateLog     log;
    UpdateProbe*  probe = f.Add( log );

    probe->AddAnimation( "Pulse"_id, AnimationClip{} )
        .WithDuration( 1.f )
        .WithPlaybackMode( EPlaybackMode::Repeat )
        .AddTrack( 0.f, 1.f, []( const f32& ) {} );

    probe->PlayAnimation( "Pulse"_id, 5 );
    f.Scene.Tick( 0.5 );
    probe->PlayAnimation( "Pulse"_id );
    REQUIRE( probe->FindAnimation( "Pulse"_id )->GetRemainingRepeats() == 5 );
}

TEST_CASE( "OnUpdate can reset the scene and build a new one", "[update]" )
{
    UpdateFixture f;
    UpdateLog     old, fresh;
    f.Add( old, EUpdateMode::Always )->OnUpdated = [&]( UpdateProbe& ) { f.Rebuild( fresh ); };
    f.Add( old, EUpdateMode::Always );
    f.Add( old, EUpdateMode::Always );

    f.Scene.Tick( 0.1 );
    REQUIRE( old.Updates == 3 ); // Those after it still get this update.
    REQUIRE( old.Destroyed == 0 );
    REQUIRE( fresh.Updates == 0 );

    f.Layout();
    REQUIRE( old.Destroyed == 3 );

    f.Scene.Tick( 0.1 );
    REQUIRE( old.Updates == 3 );
    REQUIRE( fresh.Updates == 1 );
    REQUIRE( fresh.Destroyed == 0 );
    REQUIRE( f.Scene.UpdatingCount() == 1 );
}

TEST_CASE( "A clip's OnComplete can reset the scene and build a new one", "[update][animation]" )
{
    UpdateFixture f;
    UpdateLog     old, fresh;
    UpdateProbe*  probe = f.Add( old );
    probe->AddAnimation( "Fade"_id, AnimationClip{} )
        .WithDuration( 1.f )
        .WithOnComplete( [&] { f.Rebuild( fresh ); } );
    probe->PlayAnimation( "Fade"_id );

    f.Scene.Tick( 1.5 );
    REQUIRE( old.Destroyed == 0 );
    REQUIRE( fresh.Updates == 0 );

    f.Layout();
    REQUIRE( old.Destroyed == 1 );

    f.Scene.Tick( 0.1 );
    REQUIRE( fresh.Updates == 1 );
    REQUIRE( fresh.Destroyed == 0 );
}

TEST_CASE( "A clip's OnStart can reset the scene and build a new one while ticking", "[update][animation]" )
{
    UpdateFixture f;
    UpdateLog     old, fresh;
    UpdateProbe*  probe = f.Add( old, EUpdateMode::Always );
    probe->AddAnimation( "Fade"_id, AnimationClip{} ).WithOnStart( [&] { f.Rebuild( fresh ); } );
    probe->OnUpdated = []( UpdateProbe& a_Probe ) { a_Probe.PlayAnimation( "Fade"_id ); };

    f.Scene.Tick( 0.1 );
    REQUIRE( old.Updates == 1 );
    REQUIRE( old.Destroyed == 0 );
    REQUIRE( fresh.Updates == 0 );

    f.Layout();
    REQUIRE( old.Destroyed == 1 );

    f.Scene.Tick( 0.1 );
    REQUIRE( old.Updates == 1 );
    REQUIRE( fresh.Updates == 1 );
    REQUIRE( fresh.Destroyed == 0 );
}

TEST_CASE( "A clip's OnStart can reset the scene and build a new one outside a Tick", "[update][animation]" )
{
    UpdateFixture f;
    UpdateLog     old, fresh;
    UpdateProbe*  probe = f.Add( old );
    probe->AddAnimation( "Fade"_id, AnimationClip{} ).WithOnStart( [&] { f.Rebuild( fresh ); } );

    probe->PlayAnimation( "Fade"_id );
    REQUIRE( old.Destroyed == 0 );

    f.Scene.Tick( 0.1 );
    REQUIRE( old.Destroyed == 1 );
    REQUIRE( fresh.Updates == 1 );
    REQUIRE( f.Scene.UpdatingCount() == 1 );
}

TEST_CASE( "OnLongPress can reset the scene and build a new one", "[update]" )
{
    UpdateFixture   f;
    UpdateLog       old, fresh;
    LongPressProbe* probe = f.Scene.CreateWidget<LongPressProbe>( f.Root->GetLayoutID(), old );
    probe->GetLayout().FixedWidth( 100_u ).FixedHeight( 40_u );
    probe->OnLongPressed = [&] { f.Rebuild( fresh ); };
    f.Layout();

    f.Scene.DispatchInputEvent( { .Device  = EDeviceID::Mouse,
                                  .Payload = ButtonEvent{ .Button = EButtonID::MouseLeft, .Pressed = true, .Released = false,
                                                          .Pointer = c_MousePointerID, .PointerPosition = Vec2<Unit>{ 10_u, 10_u } } } );

    f.Scene.Tick( 1.0 );
    REQUIRE( old.Destroyed == 0 );
    REQUIRE( fresh.Updates == 1 ); // Tick runs gestures before the updates, so a widget made in OnLongPress is in time for this Tick's.

    f.Layout();
    REQUIRE( old.Destroyed == 1 );

    f.Scene.Tick( 0.1 );
    REQUIRE( fresh.Updates == 2 );
    REQUIRE( fresh.Destroyed == 0 );
}

TEST_CASE( "A WhenVisible widget added to a panel built collapsed is not updated until the panel is visible", "[update]" )
{
    UpdateFixture        f;
    UpdateLog            log;
    Builder<PanelWidget> panel( f.Scene, f.Root->GetLayoutID() );
    panel.WithLayout( { .Visibility = EVisibility::Collapsed } );
    f.Add( log, EUpdateMode::WhenVisible, panel.Widget.GetLayoutID() );
    f.Layout();

    f.Scene.Tick( 0.1 );
    REQUIRE( log.Updates == 0 );

    panel.WithLayout( { .Visibility = EVisibility::Visible } );
    f.Layout();
    f.Scene.Tick( 0.1 );
    REQUIRE( log.Updates == 1 );
}

TEST_CASE( "A WhenVisible widget is not updated while its panel is collapsed through its style", "[update]" )
{
    UpdateFixture f;
    UpdateLog     log;
    PanelWidget*  panel = f.Scene.CreateWidget<PanelWidget>( f.Root->GetLayoutID() );
    f.Add( log, EUpdateMode::WhenVisible, panel->GetLayoutID() );
    f.Layout();
    f.Scene.Tick( 0.1 );
    REQUIRE( log.Updates == 1 );

    panel->GetLayout().Style.Visibility = EVisibility::Collapsed;
    panel->GetLayout().MarkDirty();
    f.Layout();
    f.Scene.Tick( 0.1 );
    REQUIRE( log.Updates == 1 );

    panel->GetLayout().Style.Visibility = EVisibility::Visible;
    panel->GetLayout().MarkDirty();
    f.Layout();
    f.Scene.Tick( 0.1 );
    REQUIRE( log.Updates == 2 );
}

TEST_CASE( "A clip with a delay and no duration ends on its end value and completes once", "[update][animation]" )
{
    UpdateFixture f;
    UpdateLog     log;
    UpdateProbe*  probe     = f.Add( log );
    f32           value     = -1.f;
    int           completed = 0;

    probe->AddAnimation( "Show"_id, AnimationClip{} )
        .WithDelay( 0.5f )
        .WithDuration( 0.f )
        .WithEasing( EaseLinear{} )
        .WithOnComplete( [&] { ++completed; } )
        .AddTrack( 0.f, 1.f, [&]( const f32& a_Value ) { value = a_Value; } );

    probe->PlayAnimation( "Show"_id );
    f.Scene.Tick( 0.25 );
    REQUIRE( value == 0.f );
    REQUIRE( completed == 0 );

    f.Scene.Tick( 0.25 ); // The delay ends with nothing left of the tick.
    REQUIRE( value == 1.f );
    REQUIRE( completed == 1 );

    f.Scene.Tick( 0.25 );
    REQUIRE( completed == 1 );
}

TEST_CASE( "A clip with no duration ends on its end value in a Tick with no delta", "[update][animation]" )
{
    UpdateFixture f;
    UpdateLog     log;
    UpdateProbe*  probe     = f.Add( log );
    f32           value     = -1.f;
    int           completed = 0;

    probe->AddAnimation( "Show"_id, AnimationClip{} )
        .WithDuration( 0.f )
        .WithEasing( EaseLinear{} )
        .WithOnComplete( [&] { ++completed; } )
        .AddTrack( 0.f, 1.f, [&]( const f32& a_Value ) { value = a_Value; } );

    probe->PlayAnimation( "Show"_id );
    f.Scene.Tick( 0.0 );
    f.Scene.Tick( 0.0 );
    REQUIRE( value == 1.f );
    REQUIRE( completed == 1 );
}

TEST_CASE( "A clip stopped by its own setter completes once", "[update][animation]" )
{
    UpdateFixture f;
    UpdateLog     log;
    UpdateProbe*  probe     = f.Add( log );
    f32           value     = -1.f;
    int           completed = 0;

    probe->AddAnimation( "Fade"_id, AnimationClip{} )
        .WithDuration( 1.f )
        .WithEasing( EaseLinear{} )
        .WithOnComplete( [&] { ++completed; } )
        .AddTrack( 0.f, 1.f, [&]( const f32& a_Value )
        {
            value = a_Value;
            if ( a_Value >= 0.5f )
                probe->StopAnimation( "Fade"_id );
        } );

    probe->PlayAnimation( "Fade"_id );
    f.Scene.Tick( 0.5 );
    REQUIRE( value == 1.f );
    REQUIRE( completed == 1 );
    REQUIRE( probe->FindAnimation( "Fade"_id )->GetProgress() == 1.f );
    REQUIRE( f.Scene.UpdatingCount() == 0 );
}

TEST_CASE( "A clip stopped by a setter while it starts completes without starting", "[update][animation]" )
{
    UpdateFixture f;
    UpdateLog     log;
    UpdateProbe*  probe     = f.Add( log );
    f32           a         = -1.f;
    f32           b         = -1.f;
    int           started   = 0;
    int           completed = 0;

    probe->AddAnimation( "Fade"_id, AnimationClip{} )
        .WithDuration( 1.f )
        .WithOnStart( [&] { ++started; } )
        .WithOnComplete( [&] { ++completed; } )
        .AddTrack( 0.f, 1.f, [&]( const f32& a_Value )
        {
            a = a_Value;
            if ( a_Value == 0.f )
                probe->StopAnimation( "Fade"_id );
        } )
        .AddTrack( 0.f, 1.f, [&]( const f32& a_Value ) { b = a_Value; } );

    probe->PlayAnimation( "Fade"_id );
    REQUIRE( completed == 1 );
    REQUIRE( started == 0 );
    REQUIRE( a == 1.f );
    REQUIRE( b == 1.f );
    REQUIRE_FALSE( probe->FindAnimation( "Fade"_id )->IsPlaying() );
}

TEST_CASE( "A clip that a setter stops and OnComplete replays while it starts, starts once more", "[update][animation]" )
{
    UpdateFixture f;
    UpdateLog     log;
    UpdateProbe*  probe     = f.Add( log );
    f32           b         = -1.f;
    int           started   = 0;
    int           completed = 0;

    probe->AddAnimation( "Fade"_id, AnimationClip{} )
        .WithOnStart( [&] { ++started; } )
        .WithOnComplete( [&] { ++completed; probe->PlayAnimation( "Fade"_id ); } )
        .AddTrack( 0.f, 1.f, [&]( const f32& a_Value )
        {
            if ( a_Value == 0.f && completed == 0 )
                probe->StopAnimation( "Fade"_id );
        } )
        .AddTrack( 0.f, 1.f, [&]( const f32& a_Value ) { b = a_Value; } );

    probe->PlayAnimation( "Fade"_id );
    REQUIRE( started == 1 );
    REQUIRE( completed == 1 );
    REQUIRE( probe->FindAnimation( "Fade"_id )->IsPlaying() );
    REQUIRE( b == 0.f );
}

TEST_CASE( "A clip that a setter replays and stops while it stops completes once", "[update][animation]" )
{
    UpdateFixture f;
    UpdateLog     log;
    UpdateProbe*  probe     = f.Add( log );
    bool          replayed  = false;
    int           completed = 0;

    probe->AddAnimation( "Fade"_id, AnimationClip{} )
        .WithOnComplete( [&] { ++completed; } )
        .AddTrack( 0.f, 1.f, [&]( const f32& a_Value )
        {
            if ( a_Value != 1.f || std::exchange( replayed, true ) )
                return;
            probe->PlayAnimation( "Fade"_id );
            probe->StopAnimation( "Fade"_id );
        } );

    probe->PlayAnimation( "Fade"_id );
    probe->StopAnimation( "Fade"_id );
    REQUIRE( replayed );
    REQUIRE( completed == 1 );
}

TEST_CASE( "A clip restarted by its own setter puts every track on its start value", "[update][animation]" )
{
    UpdateFixture f;
    UpdateLog     log;
    UpdateProbe*  probe = f.Add( log );
    f32           a     = -1.f;
    f32           b     = -1.f;

    probe->AddAnimation( "Fade"_id, AnimationClip{} )
        .WithDuration( 1.f )
        .WithEasing( EaseLinear{} )
        .AddTrack( 0.f, 1.f, [&]( const f32& a_Value )
        {
            a = a_Value;
            if ( a_Value >= 0.5f )
                probe->RestartAnimation( "Fade"_id );
        } )
        .AddTrack( 0.f, 1.f, [&]( const f32& a_Value ) { b = a_Value; } );

    probe->PlayAnimation( "Fade"_id );
    f.Scene.Tick( 0.6 );
    REQUIRE( a == 0.f );
    REQUIRE( b == 0.f );
}

TEST_CASE( "A clip started by another clip's OnComplete waits for the next Tick, whichever was added first", "[update][animation]" )
{
    const bool    outFirst = GENERATE( true, false );
    UpdateFixture f;
    UpdateLog     log;
    UpdateProbe*  probe = f.Add( log );
    f32           in    = -1.f;

    const auto addIn = [&]
    {
        probe->AddAnimation( "In"_id, AnimationClip{} )
            .WithDuration( 1.f )
            .WithEasing( EaseLinear{} )
            .AddTrack( 0.f, 1.f, [&]( const f32& a_Value ) { in = a_Value; } );
    };
    if ( !outFirst ) addIn();
    probe->AddAnimation( "Out"_id, AnimationClip{} )
        .WithDuration( 0.2f )
        .WithOnComplete( [&] { probe->PlayAnimation( "In"_id ); } );
    if ( outFirst ) addIn();

    probe->PlayAnimation( "Out"_id );
    f.Scene.Tick( 0.5 );
    REQUIRE( in == 0.f );

    f.Scene.Tick( 0.25 );
    REQUIRE( in == Catch::Approx( 0.25f ) );
}

TEST_CASE( "A clip replaced and played by an earlier clip's callback waits for the next Tick", "[update][animation]" )
{
    UpdateFixture f;
    UpdateLog     log;
    UpdateProbe*  probe = f.Add( log );
    f32           value = -1.f;

    probe->AddAnimation( "First"_id, AnimationClip{} ).WithDuration( 0.1f ).WithOnComplete( [&]
    {
        probe->AddAnimation( "Later"_id, AnimationClip{} )
            .WithDuration( 1.f )
            .AddTrack( 0.f, 1.f, [&]( const f32& a_Value ) { value = a_Value; } );
        probe->PlayAnimation( "Later"_id );
    } );
    probe->AddAnimation( "Later"_id, AnimationClip{} );

    probe->PlayAnimation( "First"_id );
    probe->PlayAnimation( "Later"_id );
    f.Scene.Tick( 0.1 );
    REQUIRE( value == 0.f );
}

#ifdef NDEBUG // With asserts on, these calls assert.

TEST_CASE( "Tick, UpdateLayout and Render do nothing in a widget's callback", "[update]" )
{
    Null::NullRenderer    renderer;
    Null::NullTextMetrics textMetrics;
    GlyphAtlas            atlas{ renderer, textMetrics };
    DrawList              drawList{ atlas };
    UpdateFixture         f;
    UpdateLog             log;
    int                   destroyedInside = -1;
    const u64             layouts         = f.Scene.GetLayoutCount();

    f.Add( log, EUpdateMode::Always )->OnUpdated = [&]( UpdateProbe& a_Probe )
    {
        f.Scene.DestroyWidget( a_Probe.GetLayoutID() );
        f.Scene.Tick( 0.1 );
        f.Layout();
        f.Scene.Render( drawList );
        destroyedInside = log.Destroyed;
    };

    f.Scene.Tick( 0.1 );
    REQUIRE( destroyedInside == 0 );
    REQUIRE( log.Updates == 1 );
    REQUIRE( f.Scene.GetLayoutCount() == layouts );

    f.Layout();
    REQUIRE( log.Destroyed == 1 );
}

#endif

TEST_CASE( "The scene still ticks after an OnUpdate has thrown", "[update]" )
{
    UpdateFixture f;
    UpdateLog     log;
    UpdateProbe*  probe = f.Add( log, EUpdateMode::Always );
    probe->OnUpdated = []( UpdateProbe& ) { throw 1; };

    REQUIRE_THROWS( f.Scene.Tick( 0.1 ) );
    probe->OnUpdated = {};
    f.Scene.Tick( 0.1 );
    REQUIRE( log.Updates == 2 );
}

TEST_CASE( "A clip played again by a setter while it stops keeps playing", "[update][animation]" )
{
    UpdateFixture f;
    UpdateLog     log;
    UpdateProbe*  probe     = f.Add( log );
    f32           a         = -1.f;
    f32           b         = -1.f;
    int           started   = 0;
    int           completed = 0;

    probe->AddAnimation( "Fade"_id, AnimationClip{} )
        .WithDuration( 1.f )
        .WithOnStart( [&] { ++started; } )
        .WithOnComplete( [&] { ++completed; } )
        .AddTrack( 0.f, 1.f, [&]( const f32& a_Value )
        {
            a = a_Value;
            if ( a_Value == 1.f )
                probe->PlayAnimation( "Fade"_id );
        } )
        .AddTrack( 0.f, 1.f, [&]( const f32& a_Value ) { b = a_Value; } );

    probe->PlayAnimation( "Fade"_id );
    probe->StopAnimation( "Fade"_id );
    REQUIRE( started == 2 );
    REQUIRE( completed == 0 );
    REQUIRE( probe->FindAnimation( "Fade"_id )->IsPlaying() );
    REQUIRE( a == 0.f );
    REQUIRE( b == 0.f );
}

TEST_CASE( "A looping clip doesn't drift when its duration isn't a whole number of ticks", "[update][animation]" )
{
    UpdateFixture f;
    UpdateLog     log;
    UpdateProbe*  probe = f.Add( log );
    int           loops = 0;

    probe->AddAnimation( "Spin"_id, AnimationClip{} )
        .WithDuration( 0.25f )
        .WithPlaybackMode( EPlaybackMode::Loop )
        .WithOnLoop( [&] { ++loops; } )
        .AddTrack( 0.f, 1.f, []( const f32& ) {} );

    // 7.5 ticks a loop: the 12th ends at tick 90 and the 13th at 97.5. One tick past 90, so rounding can't decide it.
    probe->PlayAnimation( "Spin"_id );
    for ( int i = 0; i < 91; ++i )
        f.Scene.Tick( 1.0 / 30.0 );
    REQUIRE( loops == 12 );
}

TEST_CASE( "A Repeat clip played with a count of 0 plays once", "[update][animation]" )
{
    UpdateFixture f;
    UpdateLog     log;
    UpdateProbe*  probe     = f.Add( log );
    int           loops     = 0;
    int           completed = 0;

    probe->AddAnimation( "Pulse"_id, AnimationClip{} )
        .WithDuration( 1.f )
        .WithPlaybackMode( EPlaybackMode::Repeat )
        .WithOnLoop( [&] { ++loops; } )
        .WithOnComplete( [&] { ++completed; } )
        .AddTrack( 0.f, 1.f, []( const f32& ) {} );

    probe->PlayAnimation( "Pulse"_id, 0 );
    f.Scene.Tick( 1.0 );
    REQUIRE( loops == 0 );
    REQUIRE( completed == 1 );
    REQUIRE( f.Scene.UpdatingCount() == 0 );
}

TEST_CASE( "RestartAnimation plays a playing clip from its start without completing it", "[update][animation]" )
{
    UpdateFixture f;
    UpdateLog     log;
    UpdateProbe*  probe     = f.Add( log );
    f32           value     = -1.f;
    int           started   = 0;
    int           completed = 0;

    probe->AddAnimation( "Flash"_id, AnimationClip{} )
        .WithDuration( 1.f )
        .WithEasing( EaseLinear{} )
        .WithOnStart( [&] { ++started; } )
        .WithOnComplete( [&] { ++completed; } )
        .AddTrack( 0.f, 1.f, [&]( const f32& a_Value ) { value = a_Value; } );

    probe->PlayAnimation( "Flash"_id );
    f.Scene.Tick( 0.5 );
    REQUIRE( value == Catch::Approx( 0.5f ) );

    probe->RestartAnimation( "Flash"_id );
    REQUIRE( value == 0.f );
    REQUIRE( started == 2 );
    REQUIRE( completed == 0 );

    f.Scene.Tick( 0.75 );
    REQUIRE( value == Catch::Approx( 0.75f ) );
    REQUIRE( completed == 0 );
}

TEST_CASE( "A PingPong clip goes up and back down, calling OnLoop at each reversal", "[update][animation]" )
{
    UpdateFixture f;
    UpdateLog     log;
    UpdateProbe*  probe = f.Add( log );
    f32           value = -1.f;
    int           loops = 0;

    probe->AddAnimation( "Bob"_id, AnimationClip{} )
        .WithDuration( 1.f )
        .WithEasing( EaseLinear{} )
        .WithPlaybackMode( EPlaybackMode::PingPong )
        .WithOnLoop( [&] { ++loops; } )
        .AddTrack( 0.f, 1.f, [&]( const f32& a_Value ) { value = a_Value; } );

    probe->PlayAnimation( "Bob"_id );
    f.Scene.Tick( 0.75 );
    REQUIRE( value == Catch::Approx( 0.75f ) );
    REQUIRE( loops == 0 );

    f.Scene.Tick( 0.25 );
    REQUIRE( value == Catch::Approx( 1.f ) );
    REQUIRE( loops == 1 );

    f.Scene.Tick( 0.75 );
    REQUIRE( value == Catch::Approx( 0.25f ) );
    REQUIRE( loops == 1 );

    f.Scene.Tick( 0.25 );
    REQUIRE( value == Catch::Approx( 0.f ).margin( 0.0001 ) );
    REQUIRE( loops == 2 );

    f.Scene.Tick( 0.25 );
    REQUIRE( value == Catch::Approx( 0.25f ) );
}

TEST_CASE( "StopAnimation jumps to the end values, completes once and ends the updates", "[update][animation]" )
{
    UpdateFixture f;
    UpdateLog     log;
    UpdateProbe*  probe     = f.Add( log );
    f32           value     = -1.f;
    int           completed = 0;

    probe->AddAnimation( "Fade"_id, AnimationClip{} )
        .WithDuration( 1.f )
        .WithOnComplete( [&] { ++completed; } )
        .AddTrack( 0.f, 1.f, [&]( const f32& a_Value ) { value = a_Value; } );

    probe->PlayAnimation( "Fade"_id );
    f.Scene.Tick( 0.25 );
    probe->StopAnimation( "Fade"_id );
    REQUIRE( value == 1.f );
    REQUIRE( completed == 1 );

    f.Scene.Tick( 0.25 );
    REQUIRE( completed == 1 );
    REQUIRE( f.Scene.UpdatingCount() == 0 );
}

TEST_CASE( "RemoveAnimation removes the clip", "[update][animation]" )
{
    UpdateFixture f;
    UpdateLog     log;
    UpdateProbe*  probe = f.Add( log );

    probe->AddAnimation( "Fade"_id, AnimationClip{} );
    REQUIRE( probe->FindAnimation( "Fade"_id ) != nullptr );

    probe->RemoveAnimation( "Fade"_id );
    REQUIRE( probe->FindAnimation( "Fade"_id ) == nullptr );
}

TEST_CASE( "A PauseWhileHidden clip holds its value while its widget is hidden and continues when shown", "[update][animation]" )
{
    UpdateFixture f;
    UpdateLog     log;
    UpdateProbe*  probe = f.Add( log );
    f32           value = -1.f;

    probe->AddAnimation( "Spin"_id, AnimationClip{} )
        .WithDuration( 1.f )
        .WithEasing( EaseLinear{} )
        .WithPlaybackMode( EPlaybackMode::Loop )
        .WithPauseWhileHidden()
        .AddTrack( 0.f, 1.f, [&]( const f32& a_Value ) { value = a_Value; } );

    probe->PlayAnimation( "Spin"_id );
    f.Scene.Tick( 0.25 );
    REQUIRE( value == Catch::Approx( 0.25f ) );

    probe->GetLayout().Visibility( EVisibility::Hidden );
    f.Scene.Tick( 0.5 );
    REQUIRE( value == Catch::Approx( 0.25f ) );

    probe->GetLayout().Visibility( EVisibility::Visible );
    f.Scene.Tick( 0.25 );
    REQUIRE( value == Catch::Approx( 0.5f ) );
}

TEST_CASE( "A PauseWhileHidden clip holds its value while its widget's parent is collapsed", "[update][animation]" )
{
    UpdateFixture f;
    UpdateLog     log;
    PanelWidget*  panel = f.Scene.CreateWidget<PanelWidget>( f.Root->GetLayoutID() );
    UpdateProbe*  probe = f.Add( log, EUpdateMode::Never, panel->GetLayoutID() );
    f32           value = -1.f;

    probe->AddAnimation( "Spin"_id, AnimationClip{} )
        .WithDuration( 1.f )
        .WithEasing( EaseLinear{} )
        .WithPlaybackMode( EPlaybackMode::Loop )
        .WithPauseWhileHidden()
        .AddTrack( 0.f, 1.f, [&]( const f32& a_Value ) { value = a_Value; } );

    probe->PlayAnimation( "Spin"_id );
    f.Scene.Tick( 0.25 );
    panel->GetLayout().Visibility( EVisibility::Collapsed );
    f.Scene.Tick( 0.5 );
    REQUIRE( value == Catch::Approx( 0.25f ) );

    panel->GetLayout().Visibility( EVisibility::Visible );
    f.Scene.Tick( 0.25 );
    REQUIRE( value == Catch::Approx( 0.5f ) );
}

TEST_CASE( "A PauseWhileHidden clip completes only once it has been shown for its whole duration", "[update][animation]" )
{
    UpdateFixture f;
    UpdateLog     log;
    UpdateProbe*  probe     = f.Add( log );
    int           completed = 0;

    probe->AddAnimation( "Fade"_id, AnimationClip{} )
        .WithDuration( 1.f )
        .WithPauseWhileHidden()
        .WithOnComplete( [&] { ++completed; } );

    probe->PlayAnimation( "Fade"_id );
    f.Scene.Tick( 0.25 );
    probe->GetLayout().Visibility( EVisibility::Hidden );
    f.Scene.Tick( 2.0 );
    REQUIRE( completed == 0 );

    probe->GetLayout().Visibility( EVisibility::Visible );
    f.Scene.Tick( 0.5 );
    REQUIRE( completed == 0 );
    f.Scene.Tick( 0.25 );
    REQUIRE( completed == 1 );
}

TEST_CASE( "PauseWhileHidden holds only the clips that ask for it", "[update][animation]" )
{
    UpdateFixture f;
    UpdateLog     log;
    UpdateProbe*  probe   = f.Add( log );
    f32           held    = -1.f;
    f32           running = -1.f;

    probe->AddAnimation( "Held"_id, AnimationClip{} )
        .WithDuration( 1.f )
        .WithEasing( EaseLinear{} )
        .WithPauseWhileHidden()
        .AddTrack( 0.f, 1.f, [&]( const f32& a_Value ) { held = a_Value; } );
    probe->AddAnimation( "Running"_id, AnimationClip{} )
        .WithDuration( 1.f )
        .WithEasing( EaseLinear{} )
        .AddTrack( 0.f, 1.f, [&]( const f32& a_Value ) { running = a_Value; } );

    probe->GetLayout().Visibility( EVisibility::Hidden );
    probe->PlayAnimation( "Held"_id );
    probe->PlayAnimation( "Running"_id );
    f.Scene.Tick( 0.5 );
    REQUIRE( held == 0.f );
    REQUIRE( running == Catch::Approx( 0.5f ) );
}

TEST_CASE( "A widget whose only clip is held by PauseWhileHidden stays in the updating list", "[update][animation]" )
{
    UpdateFixture f;
    UpdateLog     log;
    UpdateProbe*  probe = f.Add( log );
    probe->AddAnimation( "Fade"_id, AnimationClip{} ).WithDuration( 1.f ).WithPauseWhileHidden();

    probe->GetLayout().Visibility( EVisibility::Hidden );
    probe->PlayAnimation( "Fade"_id );
    f.Scene.Tick( 2.0 );
    f.Scene.Tick( 2.0 );
    REQUIRE( probe->FindAnimation( "Fade"_id )->IsPlaying() );
    REQUIRE( f.Scene.UpdatingCount() == 1 );
}

TEST_CASE( "A clip stopped by one track's setter leaves every track on its end value", "[update][animation]" )
{
    UpdateFixture f;
    UpdateLog     log;
    UpdateProbe*  probe     = f.Add( log );
    f32           first     = -1.f;
    f32           second    = -1.f;
    int           completed = 0;

    probe->AddAnimation( "Fade"_id, AnimationClip{} )
        .WithDuration( 1.f )
        .WithEasing( EaseLinear{} )
        .WithOnComplete( [&] { ++completed; } )
        .AddTrack( 0.f, 1.f, [&]( const f32& a_Value )
        {
            first = a_Value;
            if ( a_Value >= 0.5f )
                probe->StopAnimation( "Fade"_id );
        } )
        .AddTrack( 0.f, 10.f, [&]( const f32& a_Value ) { second = a_Value; } );

    probe->PlayAnimation( "Fade"_id );
    f.Scene.Tick( 0.5 );
    REQUIRE( first == 1.f );
    REQUIRE( second == 10.f );
    REQUIRE( completed == 1 );
}

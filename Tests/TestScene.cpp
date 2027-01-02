#include "TestSceneCommon.h"
#include <RatUI/Widget/ButtonWidget.h>
#include <RatUI/Widget/PanelWidget.h>
#include <RatUI/Widget/SliderWidget.h>
#include <RatUI/Widget/WidgetBuilder.h>
#include <catch2/generators/catch_generators.hpp>
#include <string_view>
#include <type_traits>
#include <utility>

/**
 * @brief A vertical root panel with two fixed-size buttons that count their clicks.
 */
struct ButtonSceneFixture
{
    RatUI::UIContext  UI;
    RatUI::Scene  Scene{ UI };
    ButtonWidget* First{ nullptr };
    ButtonWidget* Second{ nullptr };
    int           FirstClicks{ 0 };
    int           SecondClicks{ 0 };

    ButtonSceneFixture()
    {
        PanelWidget* root = Scene.CreateRootWidget<PanelWidget>();
        root->GetLayout().LayoutType( ELayoutType::Vertical ).Padding( Edges::All( 10_u ) ).Spacing( 10_u );

        First  = Scene.CreateWidget<ButtonWidget>( root->GetLayoutID(), [this]( ButtonBaseWidget& ) { ++FirstClicks; } );
        Second = Scene.CreateWidget<ButtonWidget>( root->GetLayoutID(), [this]( ButtonBaseWidget& ) { ++SecondClicks; } );
        First->GetLayout().FixedWidth( 100_u ).FixedHeight( 40_u );
        Second->GetLayout().FixedWidth( 100_u ).FixedHeight( 40_u );

        Scene.UpdateLayout( { 400_u, 300_u } );
    }

    /** @brief Presses or releases the touch @p a_Pointer at @p a_Position. */
    void Touch( PointerID a_Pointer, Vec2<Unit> a_Position, bool a_Pressed )
    {
        Scene.DispatchInputEvent( { .Device  = EDeviceID::Touch,
                                    .Payload = ButtonEvent{ .Button          = EButtonID::MouseLeft,
                                                            .Pressed         = a_Pressed,
                                                            .Released        = !a_Pressed,
                                                            .Pointer         = a_Pointer,
                                                            .PointerPosition = a_Position } } );
    }

    /** @brief Moves the touch @p a_Pointer to @p a_Position. */
    void TouchMove( PointerID a_Pointer, Vec2<Unit> a_Position )
    {
        Scene.DispatchInputEvent( { .Device = EDeviceID::Touch, .Payload = PointerEvent{ .Position = a_Position, .Type = EPointerType::Touch, .ID = a_Pointer } } );
    }

    void MouseMove( Vec2<Unit> a_Position )
    {
        Scene.DispatchInputEvent( { .Device = EDeviceID::Mouse, .Payload = PointerEvent{ .Position = a_Position, .Type = EPointerType::Mouse } } );
    }

    void Click( Vec2<Unit> a_Position )
    {
        Scene.DispatchInputEvent( { .Device = EDeviceID::Mouse, .Payload = PointerEvent{ .Position = a_Position, .Type = EPointerType::Mouse } } );
        for ( const bool pressed : { true, false } )
        {
            Scene.DispatchInputEvent( { .Device  = EDeviceID::Mouse,
                                        .Payload = ButtonEvent{ .Button          = EButtonID::MouseLeft,
                                                                .Pressed         = pressed,
                                                                .Released        = !pressed,
                                                                .Pointer         = PointerID{ 0 },
                                                                .PointerPosition = a_Position } } );
        }
    }
};

TEST_CASE( "Scene: widgets are laid out by their layout nodes", "[Scene]" )
{
    ButtonSceneFixture fixture;

    REQUIRE_RECT( fixture.First->GetLayout().Layout.SceneRect,  10.f, 10.f, 100.f, 40.f );
    REQUIRE_RECT( fixture.Second->GetLayout().Layout.SceneRect, 10.f, 60.f, 100.f, 40.f );
}

TEST_CASE( "Scene: clicking a button invokes its callback", "[Scene]" )
{
    ButtonSceneFixture fixture;

    fixture.Click( { 50_u, 75_u } );
    REQUIRE( fixture.FirstClicks == 0 );
    REQUIRE( fixture.SecondClicks == 1 );

    fixture.Click( { 50_u, 25_u } );
    REQUIRE( fixture.FirstClicks == 1 );
    REQUIRE( fixture.SecondClicks == 1 );
}

TEST_CASE( "Scene: clicking empty space invokes nothing", "[Scene]" )
{
    ButtonSceneFixture fixture;

    fixture.Click( { 300_u, 250_u } );
    REQUIRE( fixture.FirstClicks == 0 );
    REQUIRE( fixture.SecondClicks == 0 );
}

TEST_CASE( "Scene: keyboard navigation focuses and activates buttons", "[Scene]" )
{
    ButtonSceneFixture fixture;
    REQUIRE( fixture.Scene.GetFocusedNode() == c_InvalidNodeID );

    fixture.Scene.EnsureInitialFocus();
    REQUIRE( fixture.Scene.GetFocusedNode() == fixture.First->GetLayoutID() );

    fixture.Scene.Navigate( ENavAction::MoveDown );
    REQUIRE( fixture.Scene.GetFocusedNode() == fixture.Second->GetLayoutID() );

    fixture.Scene.Navigate( ENavAction::ActivatePressed );
    fixture.Scene.Navigate( ENavAction::ActivateReleased );
    REQUIRE( fixture.FirstClicks == 0 );
    REQUIRE( fixture.SecondClicks == 1 );
}

TEST_CASE( "Scene: destroyed widgets are removed from the scene", "[Scene]" )
{
    ButtonSceneFixture fixture;
    const NodeID first = fixture.First->GetLayoutID();

    fixture.Scene.DestroyWidget( first );
    fixture.Scene.UpdateLayout( { 400_u, 300_u } );

    REQUIRE( fixture.Scene.GetWidget( first ) == nullptr );
    REQUIRE_RECT( fixture.Second->GetLayout().Layout.SceneRect, 10.f, 10.f, 100.f, 40.f );
}

TEST_CASE( "Scene: each pointer keeps its own capture, so two touches press two buttons at once", "[Scene]" )
{
    ButtonSceneFixture fixture;
    const Vec2<Unit> first{ 50_u, 25_u };
    const Vec2<Unit> second{ 50_u, 75_u };

    // One finger holds the first button while another taps the second.
    fixture.Touch( 1, first, true );
    REQUIRE( fixture.Scene.GetCapturedWidget( 1 ) == fixture.First->GetLayoutID() );

    fixture.Touch( 2, second, true );
    fixture.Touch( 2, second, false );
    REQUIRE( fixture.SecondClicks == 1 );
    REQUIRE( fixture.FirstClicks == 0 );
    REQUIRE( fixture.Scene.GetCapturedWidget( 1 ) == fixture.First->GetLayoutID() );
    REQUIRE( fixture.Scene.GetCapturedWidget( 2 ) == c_InvalidNodeID );

    fixture.Touch( 1, first, false );
    REQUIRE( fixture.FirstClicks == 1 );
    REQUIRE( fixture.Scene.GetCapturedWidget( 1 ) == c_InvalidNodeID );
}

TEST_CASE( "Scene: another pointer leaving a button doesn't cancel the press a touch holds on it", "[Scene]" )
{
    ButtonSceneFixture fixture;
    const Vec2<Unit> first{ 50_u, 25_u };

    fixture.MouseMove( first );
    fixture.Touch( 1, first, true );
    fixture.MouseMove( { 300_u, 250_u } );
    fixture.Touch( 1, first, false );
    REQUIRE( fixture.FirstClicks == 1 );
}

TEST_CASE( "Scene: touches don't hover", "[Scene]" )
{
    ButtonSceneFixture fixture;

    fixture.TouchMove( 1, { 50_u, 25_u } );
    REQUIRE_FALSE( fixture.First->IsHovered() );

    fixture.MouseMove( { 50_u, 25_u } );
    REQUIRE( fixture.First->IsHovered() );
}

TEST_CASE( "Scene: a lifted touch is forgotten once it can't continue a multi-press, and the mouse is kept", "[Scene]" )
{
    ButtonSceneFixture fixture;

    fixture.Click( { 50_u, 25_u } );
    fixture.Touch( 7, { 50_u, 75_u }, true );
    fixture.Touch( 7, { 50_u, 75_u }, false );
    REQUIRE( FindValue( fixture.Scene.Input.PointerStates, PointerID{ 7 } ) != nullptr );

    fixture.Scene.Tick( fixture.Scene.GetContext().Gestures.MultiPressWindowSeconds + 0.1 );
    REQUIRE( FindValue( fixture.Scene.Input.PointerStates, PointerID{ 7 } ) == nullptr );
    REQUIRE( FindValue( fixture.Scene.Input.PointerStates, c_MousePointerID ) != nullptr );
}

TEST_CASE( "Scene: a destroyed widget's capture lasts until the pointer is released", "[Scene]" )
{
    ButtonSceneFixture fixture;
    const NodeID first = fixture.First->GetLayoutID();

    fixture.Touch( 1, { 50_u, 25_u }, true );
    REQUIRE( fixture.Scene.GetCapturedWidget( 1 ) == first );

    // Still held, so the rest of the press goes nowhere rather than to the game.
    fixture.Scene.DestroyWidget( first );
    fixture.Scene.UpdateLayout( { 400_u, 300_u } );
    REQUIRE( fixture.Scene.GetCapturedWidget( 1 ) == first );
    REQUIRE( fixture.Scene.GetWidget( first ) == nullptr );

    fixture.Touch( 1, { 50_u, 25_u }, false );
    REQUIRE( fixture.Scene.GetCapturedWidget( 1 ) == c_InvalidNodeID );
    REQUIRE( fixture.SecondClicks == 0 );
}

TEST_CASE( "SliderWidget: a drag starts where the pointer presses and follows only that pointer", "[Scene]" )
{
    RatUI::UIContext ui;
    RatUI::Scene scene{ ui };
    PanelWidget* root = scene.CreateRootWidget<PanelWidget>();
    root->GetLayout().LayoutType( ELayoutType::Vertical ).Padding( Edges::All( 10_u ) );
    SliderWidget* slider = scene.CreateWidget<SliderWidget>( root->GetLayoutID(), 0.f, 1.f, 0.f );
    slider->GetLayout().FixedWidth( 200_u ).FixedHeight( 20_u );
    scene.UpdateLayout( { 400_u, 300_u } );

    const auto touch = [&]( PointerID a_Pointer, Vec2<Unit> a_Position, bool a_Pressed ) {
        scene.DispatchInputEvent( { .Device  = EDeviceID::Touch,
                                    .Payload = ButtonEvent{ .Button = EButtonID::MouseLeft, .Pressed = a_Pressed, .Released = !a_Pressed,
                                                            .Pointer = a_Pointer, .PointerPosition = a_Position } } );
    };
    const auto move = [&]( PointerID a_Pointer, Vec2<Unit> a_Position ) {
        scene.DispatchInputEvent( { .Device = EDeviceID::Touch, .Payload = PointerEvent{ .Position = a_Position, .Type = EPointerType::Touch, .ID = a_Pointer } } );
    };

    // Pressed three quarters along, with no move before the press, as touches arrive.
    touch( 1, { 160_u, 20_u }, true );
    const f32 pressed = slider->Value.Get();
    REQUIRE( pressed > 0.6f );

    // A second finger passing over the slider or lifting doesn't move or end the drag.
    move( 2, { 12_u, 20_u } );
    touch( 2, { 12_u, 20_u }, true );
    touch( 2, { 12_u, 20_u }, false );
    REQUIRE( slider->Value.Get() == pressed );

    move( 1, { 12_u, 20_u } );
    REQUIRE( slider->Value.Get() < 0.1f );

    touch( 1, { 12_u, 20_u }, false );
    REQUIRE( scene.GetCapturedWidget( 1 ) == c_InvalidNodeID );
}

namespace
{
    /** @brief A child panel of @p a_Parent that fills it. */
    PanelWidget* AddFillPanel( RatUI::Scene& a_Scene, NodeID a_Parent )
    {
        PanelWidget* panel = a_Scene.CreateWidget<PanelWidget>( a_Parent );
        panel->GetLayout().WidthMode( ESizing::Flex ).HeightMode( ESizing::Flex );
        return panel;
    }

    void RequireEdges( const Edges& a_Edges, f32 a_T, f32 a_R, f32 a_B, f32 a_L )
    {
        REQUIRE( a_Edges.T.ToFloat() == Catch::Approx( a_T ) );
        REQUIRE( a_Edges.R.ToFloat() == Catch::Approx( a_R ) );
        REQUIRE( a_Edges.B.ToFloat() == Catch::Approx( a_B ) );
        REQUIRE( a_Edges.L.ToFloat() == Catch::Approx( a_L ) );
    }
}

TEST_CASE( "Scene: a full-screen node keeps its children inside the safe area", "[Scene][SafeArea]" )
{
    ButtonSceneFixture fixture;
    PanelWidget* root = fixture.Scene.GetWidget<PanelWidget>( fixture.Scene.GetRootWidget() );
    root->GetLayout().SafeAreaEdges( ESafeAreaEdges::All );

    // One UpdateLayout is enough, with nothing marked dirty: the cache is keyed on the safe area reaching each node.
    fixture.Scene.SetSafeArea( Edges{ .T = 50_u, .R = 0_u, .B = 30_u, .L = 20_u } );
    fixture.Scene.UpdateLayout( { 400_u, 300_u } );
    REQUIRE_RECT( fixture.First->GetLayout().Layout.SceneRect, 30.f, 60.f, 100.f, 40.f );
    RequireEdges( SafeAreaInsets( root->GetLayout() ), 50.f, 0.f, 30.f, 20.f );

    fixture.Scene.SetSafeArea( Edges{} );
    fixture.Scene.UpdateLayout( { 400_u, 300_u } );
    REQUIRE_RECT( fixture.First->GetLayout().Layout.SceneRect, 10.f, 10.f, 100.f, 40.f );
    RequireEdges( SafeAreaInsets( root->GetLayout() ), 0.f, 0.f, 0.f, 0.f );
}

TEST_CASE( "Scene: an opted-in node is inset by the full remaining safe area wherever it sits", "[Scene][SafeArea]" )
{
    RatUI::UIContext ui;
    RatUI::Scene scene{ ui };
    PanelWidget* root = scene.CreateRootWidget<PanelWidget>();
    root->GetLayout().LayoutType( ELayoutType::Vertical );

    PanelWidget* spacer = scene.CreateWidget<PanelWidget>( root->GetLayoutID() );
    spacer->GetLayout().FixedWidth( 10_u ).FixedHeight( 100_u );

    PanelWidget* panel = scene.CreateWidget<PanelWidget>( root->GetLayoutID() );
    panel->GetLayout().FixedWidth( 200_u ).FixedHeight( 100_u ).SafeAreaEdges( ESafeAreaEdges::Top );
    ButtonWidget* button = scene.CreateWidget<ButtonWidget>( panel->GetLayoutID(), []( ButtonBaseWidget& ) {} );
    button->GetLayout().FixedWidth( 50_u ).FixedHeight( 20_u );

    // The panel starts below the 50-unit notch band, but the inset doesn't depend on position.
    scene.SetSafeArea( Edges{ .T = 50_u } );
    scene.UpdateLayout( { 400_u, 300_u } );
    RequireEdges( SafeAreaInsets( panel->GetLayout() ), 50.f, 0.f, 0.f, 0.f );
    REQUIRE_RECT( button->GetLayout().Layout.SceneRect, 0.f, 150.f, 50.f, 20.f );
}

TEST_CASE( "Scene: nested safe-area nodes don't inset twice", "[Scene][SafeArea]" )
{
    RatUI::UIContext ui;
    RatUI::Scene scene{ ui };
    PanelWidget* root = scene.CreateRootWidget<PanelWidget>();
    root->GetLayout().SafeAreaEdges( ESafeAreaEdges::All );
    PanelWidget* inner = AddFillPanel( scene, root->GetLayoutID() );
    inner->GetLayout().SafeAreaEdges( ESafeAreaEdges::All );
    ButtonWidget* button = scene.CreateWidget<ButtonWidget>( inner->GetLayoutID(), []( ButtonBaseWidget& ) {} );
    button->GetLayout().FixedWidth( 50_u ).FixedHeight( 20_u );

    scene.SetSafeArea( Edges{ .T = 50_u, .L = 20_u } );
    scene.UpdateLayout( { 400_u, 300_u } );

    REQUIRE_RECT( inner->GetLayout().Layout.SceneRect, 20.f, 50.f, 380.f, 250.f );
    RequireEdges( SafeAreaInsets( inner->GetLayout() ), 0.f, 0.f, 0.f, 0.f );
    REQUIRE_RECT( button->GetLayout().Layout.SceneRect, 20.f, 50.f, 50.f, 20.f );
}

TEST_CASE( "Scene: a node only clears the safe area on the edges it asks for", "[Scene][SafeArea]" )
{
    ButtonSceneFixture fixture;
    PanelWidget* root = fixture.Scene.GetWidget<PanelWidget>( fixture.Scene.GetRootWidget() );
    root->GetLayout().SafeAreaEdges( ESafeAreaEdges::Bottom );

    fixture.Scene.SetSafeArea( Edges::All( 40_u ) );
    fixture.Scene.UpdateLayout( { 400_u, 300_u } );

    RequireEdges( SafeAreaInsets( root->GetLayout() ), 0.f, 0.f, 40.f, 0.f );
    REQUIRE_RECT( fixture.First->GetLayout().Layout.SceneRect, 10.f, 10.f, 100.f, 40.f );
}

TEST_CASE( "Scene: a full-screen background beside the inset content reaches the screen's edges", "[Scene][SafeArea]" )
{
    RatUI::UIContext ui;
    RatUI::Scene scene{ ui };
    PanelWidget* root = scene.CreateRootWidget<PanelWidget>();
    PanelWidget* background = AddFillPanel( scene, root->GetLayoutID() );
    PanelWidget* content = AddFillPanel( scene, root->GetLayoutID() );
    content->GetLayout().SafeAreaEdges( ESafeAreaEdges::All );
    ButtonWidget* button = scene.CreateWidget<ButtonWidget>( content->GetLayoutID(), []( ButtonBaseWidget& ) {} );
    button->GetLayout().FixedWidth( 50_u ).FixedHeight( 20_u );

    scene.SetSafeArea( Edges::All( 20_u ) );
    scene.UpdateLayout( { 400_u, 300_u } );

    // The node that clears the safe area keeps its full rect, so its own fill covers the unsafe area too.
    REQUIRE_RECT( background->GetLayout().Layout.SceneRect, 0.f, 0.f, 400.f, 300.f );
    REQUIRE_RECT( content->GetLayout().Layout.SceneRect, 0.f, 0.f, 400.f, 300.f );
    REQUIRE_RECT( button->GetLayout().Layout.SceneRect, 20.f, 20.f, 50.f, 20.f );
}

TEST_CASE( "Scene: the safe area leaves nodes that don't ask for it alone", "[Scene][SafeArea]" )
{
    ButtonSceneFixture fixture;

    fixture.Scene.SetSafeArea( Edges::All( 40_u ) );
    fixture.Scene.UpdateLayout( { 400_u, 300_u } );
    REQUIRE_RECT( fixture.First->GetLayout().Layout.SceneRect, 10.f, 10.f, 100.f, 40.f );
}

TEST_CASE( "Scene: a pen that Tick has forgotten doesn't hover what layout moves under it", "[Scene]" )
{
    ButtonSceneFixture fixture;
    const Vec2<Unit>   second{ 50_u, 75_u };
    const auto         pen = [&]( auto a_Payload ) { fixture.Scene.DispatchInputEvent( { .Device = EDeviceID::Pen, .Payload = a_Payload } ); };

    // A pen hovers the second button, taps it, then lifts away for good.
    pen( PointerEvent{ .Position = second, .Type = EPointerType::Pen, .ID = 7 } );
    REQUIRE( fixture.Second->IsHovered() );
    pen( ButtonEvent{ .Button = EButtonID::MouseLeft, .Pressed = true, .Pointer = PointerID{ 7 }, .PointerPosition = second } );
    pen( ButtonEvent{ .Button = EButtonID::MouseLeft, .Released = true, .Pointer = PointerID{ 7 }, .PointerPosition = second } );
    fixture.Second->GetLayout().Visibility( EVisibility::Hidden ); // So hover isn't left over from the pen.
    fixture.Scene.UpdateLayout( { 400_u, 300_u } );

    fixture.Scene.Tick( fixture.Scene.GetContext().Gestures.MultiPressWindowSeconds + 0.1 );
    REQUIRE( FindValue( fixture.Scene.Input.PointerStates, PointerID{ 7 } ) == nullptr );

    // Layout moves the first button under where the pen was: nothing hovers it.
    fixture.First->GetLayout().Padding( Edges{ .T = 50_u } ).FixedHeight( 90_u );
    fixture.Scene.UpdateLayout( { 400_u, 300_u } );
    REQUIRE( fixture.First->GetLayout().Layout.SceneRect.Contains( second ) );
    REQUIRE_FALSE( fixture.First->IsHovered() );
    REQUIRE( FindValue( fixture.Scene.Input.PointerStates, PointerID{ 7 } ) == nullptr );
}

namespace
{
    /** @brief A button that counts the pointer moves it is sent. */
    class MoveCountingButton : public ButtonWidget
    {
    public:
        int Moves{ 0 };

        Reply OnPointerMove( const PointerEvent& a_Event ) override
        {
            ++Moves;
            return ButtonWidget::OnPointerMove( a_Event );
        }
    };
}

TEST_CASE( "Scene: hover follows layout moving widgets under a still mouse, without a pointer move", "[Scene]" )
{
    RatUI::UIContext ui;
    RatUI::Scene scene{ ui };
    PanelWidget* root = scene.CreateRootWidget<PanelWidget>();
    root->GetLayout().LayoutType( ELayoutType::Vertical );

    MoveCountingButton* first  = scene.CreateWidget<MoveCountingButton>( root->GetLayoutID() );
    MoveCountingButton* second = scene.CreateWidget<MoveCountingButton>( root->GetLayoutID() );
    first->GetLayout().FixedWidth( 100_u ).FixedHeight( 40_u );
    second->GetLayout().FixedWidth( 100_u ).FixedHeight( 40_u );
    scene.UpdateLayout( { 400_u, 300_u } );

    scene.DispatchInputEvent( { .Device = EDeviceID::Mouse, .Payload = PointerEvent{ .Position = { 50_u, 60_u }, .Type = EPointerType::Mouse } } );
    REQUIRE( second->IsHovered() );
    const int movesBefore = second->Moves;

    // The first button collapses, so the second moves up from under the mouse, which now points at nothing.
    first->GetLayout().Visibility( EVisibility::Collapsed );
    scene.UpdateLayout( { 400_u, 300_u } );
    REQUIRE( !second->IsHovered() );
    REQUIRE( second->Moves == movesBefore );

    // Back again, and keyboard focus stays visible: a layout isn't the user reaching for the mouse.
    first->GetLayout().Visibility( EVisibility::Visible );
    scene.Input.InputMode = EInputMode::Navigation;
    scene.UpdateLayout( { 400_u, 300_u } );
    REQUIRE( second->IsHovered() );
    REQUIRE( second->Moves == movesBefore );
    REQUIRE( scene.GetInputMode() == EInputMode::Navigation );
}

TEST_CASE( "Scene: hover leaves a widget hidden under a still mouse, though no layout runs", "[Scene]" )
{
    RatUI::UIContext ui;
    RatUI::Scene scene{ ui };
    PanelWidget* root = scene.CreateRootWidget<PanelWidget>();
    MoveCountingButton* button = scene.CreateWidget<MoveCountingButton>( root->GetLayoutID() );
    button->GetLayout().FixedWidth( 100_u ).FixedHeight( 40_u );
    scene.UpdateLayout( { 400_u, 300_u } );

    scene.DispatchInputEvent( { .Device = EDeviceID::Mouse, .Payload = PointerEvent{ .Position = { 50_u, 20_u }, .Type = EPointerType::Mouse } } );
    REQUIRE( button->IsHovered() );

    const u64 layouts = scene.GetLayoutCount();
    button->GetLayout().Visibility( EVisibility::Hidden );
    scene.UpdateLayout( { 400_u, 300_u } );
    REQUIRE( !button->IsHovered() );
    REQUIRE( scene.GetLayoutCount() == layouts );

    button->GetLayout().Visibility( EVisibility::Visible );
    scene.UpdateLayout( { 400_u, 300_u } );
    REQUIRE( button->IsHovered() );
}

TEST_CASE( "IWidget: the focus policy decides focus, and making a focused widget unfocusable clears focus", "[Scene][Navigation]" )
{
    ButtonSceneFixture fixture;
    REQUIRE( fixture.First->IsNavStop() );

    fixture.Scene.SetFocus( fixture.First->GetLayoutID() );
    fixture.First->SetFocusPolicy( EFocusPolicy::None );
    REQUIRE( fixture.Scene.GetFocusedNode() == c_InvalidNodeID );

    // Navigation now skips it.
    fixture.Scene.GetContext().NavMap.BindDefaultDesktop();
    fixture.Scene.DispatchInputEvent( { .Device = EDeviceID::Keyboard, .Payload = ButtonEvent{ .Button = EButtonID::KeyTab, .Pressed = true } } );
    REQUIRE( fixture.Scene.GetFocusedNode() == fixture.Second->GetLayoutID() );
}

TEST_CASE( "Scene: pressing focuses, before the release", "[Scene]" )
{
    ButtonSceneFixture fixture;
    const auto press = [&]( Vec2<Unit> a_Position, bool a_Pressed )
    {
        fixture.Scene.DispatchInputEvent( { .Device  = EDeviceID::Mouse,
                                            .Payload = ButtonEvent{ .Button = EButtonID::MouseLeft, .Pressed = a_Pressed, .Released = !a_Pressed,
                                                                    .PointerPosition = a_Position } } );
    };

    press( { 20_u, 20_u }, true );
    REQUIRE( fixture.Scene.GetFocusedNode() == fixture.First->GetLayoutID() );
    REQUIRE( fixture.Scene.GetInputMode() == EInputMode::Pointer );
    press( { 20_u, 20_u }, false );

    // Empty space clears focus on press too.
    press( { 300_u, 250_u }, true );
    REQUIRE( fixture.Scene.GetFocusedNode() == c_InvalidNodeID );
    press( { 300_u, 250_u }, false );
}

#include <RatUI/Widget/TextWidget.h>

TEST_CASE( "TextClipRect: text that fits isn't clipped, so it batches with its neighbours", "[Text][Clip]" )
{
    const Rect<Unit> node{ Vec2<Unit>{ 10_u, 10_u }, Vec2<Unit>{ 100_u, 20_u } };
    REQUIRE_FALSE( TextClipRect( node, node, { 80_u, 20_u }, 20_u ).has_value() );
}

TEST_CASE( "TextClipRect: clips at the node's edge only on the axis the text overflows", "[Text][Clip]" )
{
    const Rect<Unit> node{ Vec2<Unit>{ 10_u, 10_u }, Vec2<Unit>{ 100_u, 40_u } };

    // Too tall: cut at the top and bottom edges, a line's room left and right for overhanging glyphs.
    const Optional<Rect<Unit>> tall = TextClipRect( node, node, { 80_u, 120_u }, 20_u );
    REQUIRE( tall.has_value() );
    REQUIRE_RECT( *tall, -10.f, 10.f, 140.f, 40.f );

    // Too wide: cut at the left and right edges, room above and below for ascenders and descenders.
    const Optional<Rect<Unit>> wide = TextClipRect( node, node, { 300_u, 20_u }, 20_u );
    REQUIRE( wide.has_value() );
    REQUIRE_RECT( *wide, 10.f, -10.f, 100.f, 80.f );
}

// ============================================================================
// Layout callbacks and skipping
// ============================================================================

TEST_CASE( "Scene: OnGeometryChanged is called for widgets that ask, when layout changes their size", "[Scene]" )
{
    ProbeCounts  plain, asked;
    NavFixture   f;
    f.Scene.CreateWidget<ProbeWidget>( f.Root->GetLayoutID(), plain );
    ProbeWidget* probe = f.Scene.CreateWidget<ProbeWidget>( f.Root->GetLayoutID(), asked );
    probe->GetLayout().NotifyGeometry = true;

    GeometryEvent last;
    probe->OnGeometry = [&]( const GeometryEvent& a_Event ) { last = a_Event; };
    f.Layout();

    REQUIRE( plain.GeometryChanges == 0 );
    REQUIRE( asked.GeometryChanges == 1 );
    REQUIRE_VEC2( last.PreviousSize, 0.f, 0.f );
    REQUIRE_VEC2( last.Size, 50.f, 20.f );

    // Laid out again without changing: nothing to report.
    probe->GetLayout().MarkDirty();
    f.Layout();
    REQUIRE( asked.GeometryChanges == 1 );

    probe->GetLayout().FixedWidth( 80_u );
    f.Layout();
    REQUIRE( asked.GeometryChanges == 2 );
    REQUIRE_VEC2( last.PreviousSize, 50.f, 20.f );
    REQUIRE_VEC2( last.Size, 80.f, 20.f );
}

TEST_CASE( "Scene: a layout change made in OnGeometryChanged is laid out before UpdateLayout returns", "[Scene]" )
{
    ProbeCounts   counts;
    NavFixture    f;
    ProbeWidget*  probe  = f.Scene.CreateWidget<ProbeWidget>( f.Root->GetLayoutID(), counts );
    probe->GetLayout().NotifyGeometry = true;
    ButtonWidget* button = f.AddButton( f.Root->GetLayoutID() );

    // The button is kept as tall as the probe is wide.
    probe->OnGeometry = [&]( const GeometryEvent& a_Event ) { button->GetLayout().FixedHeight( a_Event.Size[0] ); };
    f.Layout();
    REQUIRE_UNIT( button->GetLayout().Layout.SceneRect.Size[1], 50.f );

    probe->GetLayout().FixedWidth( 70_u );
    f.Layout();
    REQUIRE_UNIT( button->GetLayout().Layout.SceneRect.Size[1], 70.f );
}

TEST_CASE( "Scene: layout only runs when something changed", "[Scene]" )
{
    ProbeCounts   counts;
    NavFixture    f;
    ProbeWidget*  probe  = f.Scene.CreateWidget<ProbeWidget>( f.Root->GetLayoutID(), counts );
    ButtonWidget* first  = f.AddButton( f.Root->GetLayoutID() );
    ButtonWidget* second = f.AddButton( f.Root->GetLayoutID() );
    f.Layout();
    REQUIRE( counts.Measures == 1 );

    f.Layout();
    REQUIRE( counts.Measures == 1 );

    SECTION( "a dirty node" )
    {
        probe->GetLayout().MarkDirty();
        f.Layout();
        REQUIRE( counts.Measures == 2 );
    }

    SECTION( "a new size" )
    {
        f.Scene.UpdateLayout( { 500_u, 300_u } );
        REQUIRE( counts.Measures == 2 );
    }

    SECTION( "a new safe area" )
    {
        f.Scene.SetSafeArea( Edges::All( 5_u ) );
        f.Layout();
        REQUIRE( counts.Measures == 2 );
    }

    SECTION( "a widget added" )
    {
        ButtonWidget* added = f.AddButton( f.Root->GetLayoutID() );
        f.Layout();
        REQUIRE_VEC2( added->GetLayout().Layout.SceneRect.Size, 100.f, 40.f );
        REQUIRE( added->GetLayout().Layout.SceneRect.Top() > second->GetLayout().Layout.SceneRect.Top() );
    }

    SECTION( "a widget removed" )
    {
        const Unit top = second->GetLayout().Layout.SceneRect.Top();
        f.Scene.DestroyWidget( first->GetLayoutID() );
        f.Layout();
        REQUIRE( second->GetLayout().Layout.SceneRect.Top() < top );
    }

    SECTION( "nothing for a content offset" )
    {
        f.Scene.SetContentOffset( f.Root->GetLayoutID(), { 0_u, -5_u } );
        const Unit top = first->GetLayout().Layout.SceneRect.Top();
        f.Layout();
        REQUIRE( counts.Measures == 1 );
        REQUIRE( first->GetLayout().Layout.SceneRect.Top() == top );
    }
}

TEST_CASE( "Scene: a root made after Reset is laid out, even at the same size", "[Scene]" )
{
    RatUI::UIContext ui;
    RatUI::Scene     scene{ ui };
    scene.CreateRootWidget<PanelWidget>();
    scene.UpdateLayout( { 800_u, 600_u } );

    scene.Reset();
    PanelWidget* root = scene.CreateRootWidget<PanelWidget>();
    scene.UpdateLayout( { 800_u, 600_u } );
    REQUIRE_VEC2( root->GetLayout().Layout.SceneRect.Size, 800.f, 600.f );
}

// ============================================================================
// Widget lifetime and pointers
// ============================================================================

TEST_CASE( "Scene: destroying the focused, engaged widget tells it and leaves no focus behind", "[Scene]" )
{
    ProbeCounts  counts;
    NavFixture   f;
    ProbeWidget* probe = f.Scene.CreateWidget<ProbeWidget>( f.Root->GetLayoutID(), counts,
                                                           WidgetTraits{ .Focus = EFocusPolicy::All, .Interactable = true, .Engageable = true } );
    const NodeID id = probe->GetLayoutID();
    f.Layout();

    f.Scene.Engage( id );
    REQUIRE( f.Scene.IsEngaged( id ) );

    f.Scene.DestroyWidget( id );
    f.Layout();
    REQUIRE( counts.Disengaged == 1 );
    REQUIRE( counts.FocusLost == 1 );
    REQUIRE( f.Scene.GetFocusedNode() == c_InvalidNodeID );
    REQUIRE( f.Scene.Input.EngagedWidget == c_InvalidNodeID );
}

TEST_CASE( "Scene: destroying an entered group leaves its nav scope", "[Scene]" )
{
    NavFixture   f;
    PanelWidget* group = f.Scene.CreateWidget<PanelWidget>( f.Root->GetLayoutID() );
    group->SetNavGroup( true );
    ButtonWidget* inner = f.AddButton( group->GetLayoutID() );
    f.Layout();

    f.Scene.SetFocus( inner->GetLayoutID() );
    REQUIRE( f.Scene.GetCurrentNavScope() == group->GetLayoutID() );

    f.Scene.DestroyWidget( group->GetLayoutID() );
    f.Layout();
    REQUIRE( f.Scene.GetCurrentNavScope() == f.Root->GetLayoutID() );
    REQUIRE( f.Scene.GetFocusedNode() == c_InvalidNodeID );
    REQUIRE( f.Scene.Input.NavStack.empty() );
}

TEST_CASE( "Scene: another button pressed during a drag doesn't take the pointer from the widget being dragged", "[Scene]" )
{
    NavFixture    f;
    SliderWidget* slider = f.Scene.CreateWidget<SliderWidget>( f.Root->GetLayoutID(), 0.f, 1.f, 0.f );
    slider->GetLayout().FixedWidth( 200_u ).FixedHeight( 20_u );
    f.AddButton( f.Root->GetLayoutID() );
    f.Layout();

    const auto button = [&]( EButtonID a_Button, bool a_Pressed, Vec2<Unit> a_Position )
    {
        f.Scene.DispatchInputEvent( { .Device  = EDeviceID::Mouse,
                                      .Payload = ButtonEvent{ .Button = a_Button, .Pressed = a_Pressed, .Released = !a_Pressed,
                                                              .Pointer = c_MousePointerID, .PointerPosition = a_Position } } );
    };
    const auto move = [&]( Vec2<Unit> a_Position )
    {
        f.Scene.DispatchInputEvent( { .Device = EDeviceID::Mouse, .Payload = PointerEvent{ .Position = a_Position, .Type = EPointerType::Mouse } } );
    };

    const Vec2<Unit> onSlider{ 60_u, 20_u };
    const Vec2<Unit> onButton{ 50_u, 60_u };

    move( onSlider );
    button( EButtonID::MouseLeft, true, onSlider );
    REQUIRE( f.Scene.GetCapturedWidget( c_MousePointerID ) == slider->GetLayoutID() );

    move( onButton );
    button( EButtonID::MouseRight, true, onButton );
    button( EButtonID::MouseRight, false, onButton );
    REQUIRE( f.Scene.GetCapturedWidget( c_MousePointerID ) == slider->GetLayoutID() );

    // The left release ends the drag: the slider no longer follows the pointer.
    button( EButtonID::MouseLeft, false, onButton );
    REQUIRE( f.Scene.GetCapturedWidget( c_MousePointerID ) == c_InvalidNodeID );
    const f32 value = slider->Value.Get();
    move( { 190_u, 20_u } );
    REQUIRE( slider->Value.Get() == value );
}

TEST_CASE( "Scene: the text input rect is the caret of the field being edited", "[Scene]" )
{
    NavFixture       f;
    InputTextWidget* field = f.Scene.CreateWidget<InputTextWidget>( f.Root->GetLayoutID() );
    f.Layout();

    f.Scene.SetFocus( field->GetLayoutID() );
    REQUIRE_FALSE( HasValue( f.Scene.GetTextInputRect() ) );

    f.Scene.Engage( field->GetLayoutID() );
    const Optional<Rect<Unit>> rect = f.Scene.GetTextInputRect();
    REQUIRE( HasValue( rect ) );
    REQUIRE( field->GetLayout().Layout.SceneRect.Contains( rect->Origin ) );

    f.Scene.Disengage();
    REQUIRE_FALSE( HasValue( f.Scene.GetTextInputRect() ) );
}

// ============================================================================
// Pressing and releasing off a button
// ============================================================================

TEST_CASE( "Scene: dragging off a pressed button and releasing doesn't click it", "[Scene]" )
{
    ButtonSceneFixture fixture;
    const Vec2<Unit>   on{ 50_u, 25_u };
    const Vec2<Unit>   off{ 300_u, 250_u };

    SECTION( "Mouse" )
    {
        fixture.MouseMove( on );
        fixture.Scene.DispatchInputEvent( { .Device = EDeviceID::Mouse, .Payload = ButtonEvent{ .Button = EButtonID::MouseLeft, .Pressed = true, .Pointer = c_MousePointerID, .PointerPosition = on } } );
        REQUIRE( fixture.First->IsPressed() );

        fixture.MouseMove( off );
        REQUIRE_FALSE( fixture.First->IsPressed() );
        REQUIRE_FALSE( fixture.First->IsHovered() );

        fixture.Scene.DispatchInputEvent( { .Device = EDeviceID::Mouse, .Payload = ButtonEvent{ .Button = EButtonID::MouseLeft, .Released = true, .Pointer = c_MousePointerID, .PointerPosition = off } } );
        REQUIRE( fixture.FirstClicks == 0 );
    }

    SECTION( "A touch lifted somewhere else, without a move in between" )
    {
        fixture.Touch( 1, on, true );
        fixture.Touch( 1, off, false );
        REQUIRE( fixture.FirstClicks == 0 );
        REQUIRE( fixture.Scene.GetCapturedWidget( 1 ) == c_InvalidNodeID );
    }

    SECTION( "Moving within the button keeps the press" )
    {
        fixture.Touch( 1, on, true );
        fixture.TouchMove( 1, { 90_u, 45_u } );
        fixture.Touch( 1, { 90_u, 45_u }, false );
        REQUIRE( fixture.FirstClicks == 1 );
    }
}

// ============================================================================
// Hit testing
// ============================================================================

TEST_CASE( "Scene: a widget that isn't hit-testable or is hidden takes no clicks but keeps its place", "[Scene]" )
{
    ButtonSceneFixture fixture;

    SECTION( "Not hit-testable" ) { fixture.First->GetLayout().HitTestable( false ); }
    SECTION( "Hidden" )           { fixture.First->GetLayout().Visibility( EVisibility::Hidden ); }

    fixture.Scene.UpdateLayout( { 400_u, 300_u } );
    fixture.Click( { 50_u, 25_u } );
    REQUIRE( fixture.FirstClicks == 0 );
    REQUIRE_UNIT( fixture.Second->GetLayout().Layout.SceneRect.Origin[1], 60.f );

    fixture.Click( { 50_u, 75_u } );
    REQUIRE( fixture.SecondClicks == 1 );
}

TEST_CASE( "Scene: a collapsed widget takes no clicks and the next one moves up", "[Scene]" )
{
    ButtonSceneFixture fixture;
    fixture.First->GetLayout().Visibility( EVisibility::Collapsed );
    fixture.Scene.UpdateLayout( { 400_u, 300_u } );

    fixture.Click( { 50_u, 25_u } );
    REQUIRE( fixture.FirstClicks == 0 );
    REQUIRE( fixture.SecondClicks == 1 );
}

// ============================================================================
// Focus rings
// ============================================================================

TEST_CASE( "Scene: a focus ring shows after keyboard navigation, not after a click", "[Scene][Navigation]" )
{
    NavFixture    f;
    ButtonWidget* a = f.AddButton( f.Root->GetLayoutID() );
    ButtonWidget* b = f.AddButton( f.Root->GetLayoutID() );
    f.Layout();

    f.Click( { 50_u, 25_u } );
    REQUIRE( f.Scene.GetFocusedNode() == a->GetLayoutID() );
    REQUIRE_FALSE( f.Scene.IsFocusVisible( a->GetLayoutID() ) );

    f.Tap( EButtonID::KeyDown );
    REQUIRE( f.Scene.GetFocusedNode() == b->GetLayoutID() );
    REQUIRE( f.Scene.IsFocusVisible( b->GetLayoutID() ) );
    REQUIRE_FALSE( f.Scene.IsFocusVisible( a->GetLayoutID() ) );

    // Using the mouse again hides it.
    f.Click( { 50_u, 75_u } );
    REQUIRE_FALSE( f.Scene.IsFocusVisible( b->GetLayoutID() ) );
}

// ============================================================================
// Layout passes
// ============================================================================

namespace
{
    /** @brief Height 1000 / width, like wrapped text. */
    struct SceneWrappingProbe : IWidget
    {
        SceneWrappingProbe() : IWidget( { .WidthDependentContent = true } ) {}

        Vec2<Unit> OnMeasureContent( const LayoutNode&, Vec2<Unit> a_Available, const LayoutContext& ) override
        {
            const f32 width = std::max( 1.f, std::min( a_Available[0].ToFloat(), 100.f ) );
            return { Unit{ width }, Unit{ 1000.f / width } };
        }
    };

    /** @brief Never settles: each measure asks for a different height than the last. */
    struct RestlessProbe : IWidget
    {
        RestlessProbe() : IWidget( { .WidthDependentContent = true } ) {}
        f32 Height{ 10.f };

        Vec2<Unit> OnMeasureContent( const LayoutNode&, Vec2<Unit>, const LayoutContext& ) override
        {
            Height = Height == 10.f ? 20.f : 10.f;
            return { 50_u, Unit{ Height } };
        }
    };
}

TEST_CASE( "Scene: content that grows at its final width grows the content-sized panels around it", "[Scene]" )
{
    NavFixture   f;
    // Measured 100 wide (10 tall), arranged at its 40 max width (25 tall).
    PanelWidget* panel = f.Scene.CreateWidget<PanelWidget>( f.Root->GetLayoutID() );
    panel->GetLayout().LayoutType( ELayoutType::Vertical ).FlexWidth();
    SceneWrappingProbe* wrapping = f.Scene.CreateWidget<SceneWrappingProbe>( panel->GetLayoutID() );
    wrapping->GetLayout().FlexWidth().SizeConstraints( Constraints{ .Max = { 40_u, Limits<Unit>::max() } } );
    ButtonWidget* below = f.AddButton( f.Root->GetLayoutID() );

    f.Layout();
    REQUIRE_UNIT( wrapping->GetLayout().Layout.SceneRect.Size[1], 25.f );
    REQUIRE_UNIT( panel->GetLayout().Layout.SceneRect.Size[1], 25.f );
    REQUIRE_UNIT( below->GetLayout().Layout.SceneRect.Origin[1], 10.f + 25.f + 10.f );
    REQUIRE_FALSE( f.Scene.IsLayoutPending() );
}

TEST_CASE( "Scene: layout that never settles stops after a few passes and carries on next time", "[Scene]" )
{
    NavFixture f;
    f.Scene.CreateWidget<RestlessProbe>( f.Root->GetLayoutID() );

    f.Layout();
    const u64 first = f.Scene.GetLayoutCount();
    f.Layout(); // Same size, nothing dirty: laid out again, as the last layout didn't finish.
    REQUIRE( f.Scene.GetLayoutCount() > first );
}

TEST_CASE( "Scene: a collapsed root is laid out once, then left alone", "[Scene]" )
{
    RatUI::UIContext ui;
    RatUI::Scene scene{ ui };
    PanelWidget* root = scene.CreateRootWidget<PanelWidget>();
    scene.CreateWidget<PanelWidget>( root->GetLayoutID() );
    root->GetLayout().Visibility( EVisibility::Collapsed );

    scene.UpdateLayout( { 100_u, 100_u } );
    const u64 count = scene.GetLayoutCount();
    REQUIRE_FALSE( scene.IsLayoutPending() );

    scene.UpdateLayout( { 100_u, 100_u } );
    REQUIRE( scene.GetLayoutCount() == count );

    root->GetLayout().Visibility( EVisibility::Visible );
    REQUIRE( scene.IsLayoutPending() );
    scene.UpdateLayout( { 100_u, 100_u } );
    REQUIRE( scene.GetLayoutCount() > count );
}

// ============================================================================
// Geometry events
// ============================================================================

TEST_CASE( "Scene: a watched node without a widget is reported to the widget it is inside", "[Scene]" )
{
    ProbeCounts  counts;
    NavFixture   f;
    ProbeWidget* probe = f.Scene.CreateWidget<ProbeWidget>( f.Root->GetLayoutID(), counts );
    LayoutNode&  inner = f.Scene.CreateLayoutNode( probe->GetLayoutID() );
    inner.FixedWidth( 30_u ).FixedHeight( 10_u );
    inner.NotifyGeometry = true;

    GeometryEvent last;
    probe->OnGeometry = [&]( const GeometryEvent& a_Event ) { last = a_Event; };
    f.Layout();

    REQUIRE( counts.GeometryChanges == 1 );
    REQUIRE_VEC2( last.Size, 30.f, 10.f );
}

TEST_CASE( "Scene: a content size change is reported with what it was", "[Scene]" )
{
    ProbeCounts  counts;
    NavFixture   f;
    ProbeWidget* probe = f.Scene.CreateWidget<ProbeWidget>( f.Root->GetLayoutID(), counts );
    probe->GetLayout().FixedWidth( 100_u ).FixedHeight( 100_u ).NotifyGeometry = true;
    LayoutNode& inner = f.Scene.CreateLayoutNode( probe->GetLayoutID() );
    inner.FixedWidth( 10_u ).FixedHeight( 10_u );

    GeometryEvent last;
    probe->OnGeometry = [&]( const GeometryEvent& a_Event ) { last = a_Event; };
    f.Layout();

    inner.FixedHeight( 150_u );
    f.Layout();
    REQUIRE( counts.GeometryChanges == 2 );
    REQUIRE_VEC2( last.Size, 100.f, 100.f );
    REQUIRE_VEC2( last.PreviousSize, 100.f, 100.f );
    REQUIRE_VEC2( last.PreviousContentSize, 10.f, 10.f );
    REQUIRE_VEC2( last.ContentSize, 10.f, 150.f );
}

TEST_CASE( "Scene: a node that changes in several passes of one layout is reported once, against where it started", "[Scene]" )
{
    ProbeCounts  counts;
    NavFixture   f;
    ProbeWidget* probe = f.Scene.CreateWidget<ProbeWidget>( f.Root->GetLayoutID(), counts );
    probe->GetLayout().LayoutType( ELayoutType::Vertical ).FixedWidth( 50_u ).NotifyGeometry = true;
    f.Scene.CreateWidget<SceneWrappingProbe>( probe->GetLayoutID() )->GetLayout().FlexWidth().SizeConstraints( Constraints{ .Max = { 40_u, Limits<Unit>::max() } } );

    GeometryEvent last;
    probe->OnGeometry = [&]( const GeometryEvent& a_Event ) { last = a_Event; };
    f.Layout();

    // The content reflows at its 40 max width: two passes, one report.
    REQUIRE( counts.GeometryChanges == 1 );
    REQUIRE_VEC2( last.PreviousSize, 0.f, 0.f );
    REQUIRE( last.Size == probe->GetLayout().Layout.ParentRect.Size );
}

TEST_CASE( "Scene: destroying a widget destroys every descendant, widgets and bare nodes alike", "[Scene]" )
{
    NavFixture   f;
    PanelWidget* outer = f.Scene.CreateWidget<PanelWidget>( f.Root->GetLayoutID() );
    PanelWidget* inner = f.Scene.CreateWidget<PanelWidget>( outer->GetLayoutID() );
    f.AddButton( inner->GetLayoutID() );
    f.Scene.CreateLayoutNode( inner->GetLayoutID() );
    f.Layout();

    Array<NodeID> descendants;
    outer->GetLayout().ForEachDescendant( [&]( LayoutNode& a_Node ) { PushBack( descendants, a_Node.ID ); } );
    REQUIRE( Size( descendants ) == 3 );

    const NodeID outerID = outer->GetLayoutID();
    f.Scene.DestroyWidget( outerID );
    f.Layout();

    REQUIRE( f.Scene.GetLayoutNode( outerID ) == nullptr );
    for ( NodeID id : descendants )
        REQUIRE( f.Scene.GetLayoutNode( id ) == nullptr );
    REQUIRE( f.Root->GetLayout().ChildCount() == 0 );
}

TEST_CASE( "Scene: a pressed button is hovered again when the pointer comes back, and hover follows the pointer after release", "[Scene]" )
{
    ButtonSceneFixture fixture;
    const Vec2<Unit>   on{ 50_u, 25_u };
    const Vec2<Unit>   second{ 50_u, 75_u };
    const auto         Mouse = [&]( Vec2<Unit> a_Position, bool a_Pressed )
    {
        fixture.Scene.DispatchInputEvent( { .Device = EDeviceID::Mouse, .Payload = ButtonEvent{ .Button = EButtonID::MouseLeft, .Pressed = a_Pressed, .Released = !a_Pressed, .Pointer = c_MousePointerID, .PointerPosition = a_Position } } );
    };

    fixture.MouseMove( on );
    Mouse( on, true );

    // While held, nothing else is hovered.
    fixture.MouseMove( second );
    REQUIRE_FALSE( fixture.First->IsHovered() );
    REQUIRE_FALSE( fixture.Second->IsHovered() );

    fixture.MouseMove( on );
    REQUIRE( fixture.First->IsHovered() );
    REQUIRE_FALSE( fixture.First->IsPressed() );

    fixture.MouseMove( second );
    Mouse( second, false );
    REQUIRE( fixture.FirstClicks == 0 );
    REQUIRE( fixture.Second->IsHovered() );
}

TEST_CASE( "Scene: a mouse press without a pointer ID is cancelled by leaving the button", "[Scene]" )
{
    ButtonSceneFixture fixture;
    fixture.MouseMove( { 50_u, 25_u } );
    fixture.Scene.DispatchInputEvent( { .Device = EDeviceID::Mouse, .Payload = ButtonEvent{ .Button = EButtonID::MouseLeft, .Pressed = true, .PointerPosition = Vec2<Unit>{ 50_u, 25_u } } } );
    REQUIRE( fixture.First->IsPressed() );

    fixture.MouseMove( { 300_u, 250_u } );
    REQUIRE_FALSE( fixture.First->IsPressed() );
}

TEST_CASE( "Scene: releasing over a clipped part of a button doesn't click it", "[Scene]" )
{
    RatUI::UIContext ui;
    RatUI::Scene scene{ ui };
    PanelWidget* root = scene.CreateRootWidget<PanelWidget>();
    PanelWidget* clip = scene.CreateWidget<PanelWidget>( root->GetLayoutID() );
    clip->GetLayout().FixedWidth( 100_u ).FixedHeight( 30_u );
    int           clicks = 0;
    ButtonWidget* button = scene.CreateWidget<ButtonWidget>( clip->GetLayoutID(), [&]( ButtonBaseWidget& ) { ++clicks; } );
    button->GetLayout().FixedWidth( 100_u ).FixedHeight( 60_u );
    scene.UpdateLayout( { 400_u, 300_u } );

    const auto Mouse = [&]( Vec2<Unit> a_Position, bool a_Pressed )
    {
        scene.DispatchInputEvent( { .Device = EDeviceID::Mouse, .Payload = ButtonEvent{ .Button = EButtonID::MouseLeft, .Pressed = a_Pressed, .Released = !a_Pressed, .Pointer = c_MousePointerID, .PointerPosition = a_Position } } );
    };

    Mouse( { 50_u, 10_u }, true );
    Mouse( { 50_u, 45_u }, false );
    REQUIRE( clicks == 0 );

    Mouse( { 50_u, 10_u }, true );
    Mouse( { 50_u, 20_u }, false );
    REQUIRE( clicks == 1 );
}

// Widgets point back at their scene, so it stays where it is.
static_assert( !std::is_move_constructible_v<RatUI::Scene> );
static_assert( !std::is_move_assignable_v<RatUI::Scene> );

/** @brief Counts how often it is painted. */
struct PaintProbe : IWidget
{
    int& Paints;

    explicit PaintProbe( int& a_Paints ) : Paints( a_Paints ) {}

    void OnPaint( const PaintEvent& ) override { ++Paints; }
};

TEST_CASE( "Scene: a widget under a bare layout node is painted", "[Scene]" )
{
    Null::NullRenderer    renderer;
    Null::NullTextMetrics textMetrics;
    GlyphAtlas            atlas{ renderer, textMetrics };
    DrawList              drawer{ atlas };

    RatUI::UIContext ui;

    RatUI::Scene scene{ ui };
    PanelWidget* root  = scene.CreateRootWidget<PanelWidget>();
    LayoutNode&  outer = scene.CreateLayoutNode( root->GetLayoutID() );
    LayoutNode&  inner = scene.CreateLayoutNode( outer.ID );
    int          paints = 0;
    scene.CreateWidget<PaintProbe>( inner.ID, paints );
    scene.UpdateLayout( { 400_u, 300_u } );

    scene.Render( drawer );
    REQUIRE( paints == 1 );

    outer.Visibility( EVisibility::Hidden );
    scene.Render( drawer );
    REQUIRE( paints == 1 );
}

TEST_CASE( "Builder: WithDebugName names the widget, and compiles without DebugMixin", "[Scene]" )
{
    RatUI::UIContext ui;
    RatUI::Scene scene{ ui };
    PanelWidget* root = scene.CreateRootWidget<PanelWidget>();

    Builder<PanelWidget> builder( scene, root->GetLayoutID() );
    builder.WithDebugName( "Inventory" );
#if RATUI_DEBUG
    REQUIRE( builder.Widget.DebugName == "Inventory" );
#endif
}

/** @brief ButtonSceneFixture with mouse helpers that return what DispatchInputEvent does. */
struct PointerOwnerFixture : ButtonSceneFixture
{
    static constexpr Vec2<Unit> c_OnButton{ 50_u, 30_u };
    static constexpr Vec2<Unit> c_OnPanel{ 115_u, 5_u }; // The root panel fills the scene; this is its padding.
    static constexpr Vec2<Unit> c_Outside{ 300_u, 250_u };

    bool Move( Vec2<Unit> a_Position )
    {
        return Scene.DispatchInputEvent( { .Device = EDeviceID::Mouse, .Payload = PointerEvent{ .Position = a_Position, .Type = EPointerType::Mouse } } );
    }

    bool Button( Vec2<Unit> a_Position, bool a_Pressed, EButtonID a_Button = EButtonID::MouseLeft )
    {
        return Scene.DispatchInputEvent( { .Device  = EDeviceID::Mouse,
                                           .Payload = ButtonEvent{ .Button = a_Button, .Pressed = a_Pressed, .Released = !a_Pressed,
                                                                   .Pointer = c_MousePointerID, .PointerPosition = a_Position } } );
    }
};

TEST_CASE( "Scene: the pointer is the UI's over an interactable widget, whatever the widget does with it", "[Scene]" )
{
    PointerOwnerFixture f;
    IWidget*            root = f.Scene.GetWidget( f.Scene.GetRootWidget() );

    // A panel passes the pointer through to the game by default.
    REQUIRE_FALSE( f.Move( f.c_OnPanel ) );
    REQUIRE_FALSE( f.Scene.IsPointerOverUI() );
    REQUIRE_FALSE( f.Button( f.c_OnPanel, true ) );
    REQUIRE_FALSE( f.Button( f.c_OnPanel, false ) );

    // Interactable, it keeps the pointer though it handles nothing.
    root->SetInteractable( true );
    REQUIRE( f.Move( f.c_OnPanel ) );
    REQUIRE( f.Scene.IsPointerOverUI() );
    REQUIRE( f.Button( f.c_OnPanel, true ) );
    REQUIRE( f.Button( f.c_OnPanel, false ) );

    root->SetInteractable( false );
    REQUIRE_FALSE( f.Move( f.c_OnPanel ) );
    REQUIRE_FALSE( f.Scene.IsPointerOverUI() );
}

TEST_CASE( "Scene: a press that began outside the UI stays the game's until it is released", "[Scene]" )
{
    PointerOwnerFixture f;

    REQUIRE_FALSE( f.Button( f.c_Outside, true ) );
    REQUIRE_FALSE( f.Move( f.c_OnButton ) );
    REQUIRE_FALSE( f.Scene.IsPointerOverUI() );
    REQUIRE_FALSE( f.Button( f.c_OnButton, false ) );
    REQUIRE( f.FirstClicks == 0 );

    REQUIRE( f.Move( f.c_OnButton ) );
    REQUIRE( f.Scene.IsPointerOverUI() );
}

TEST_CASE( "Scene: a press that began on a widget stays the UI's until it is released", "[Scene]" )
{
    PointerOwnerFixture f;

    REQUIRE( f.Move( f.c_OnButton ) );
    REQUIRE( f.Button( f.c_OnButton, true ) );
    REQUIRE( f.Move( f.c_Outside ) );
    REQUIRE( f.Scene.IsPointerOverUI() );
    REQUIRE( f.Button( f.c_Outside, false ) );
    REQUIRE( f.FirstClicks == 0 );

    REQUIRE_FALSE( f.Move( f.c_Outside ) );
    REQUIRE_FALSE( f.Scene.IsPointerOverUI() );
}

TEST_CASE( "Scene: another button of a held pointer goes where the pointer already goes", "[Scene]" )
{
    PointerOwnerFixture f;

    SECTION( "down in the game" )
    {
        REQUIRE_FALSE( f.Button( f.c_Outside, true, EButtonID::MouseRight ) );
        REQUIRE_FALSE( f.Move( f.c_OnButton ) );
        REQUIRE_FALSE( f.Button( f.c_OnButton, true ) );
        REQUIRE_FALSE( f.Scene.IsPointerOverUI() );

        // Released, the pointer is back with what is under it.
        REQUIRE_FALSE( f.Button( f.c_OnButton, false, EButtonID::MouseRight ) );
        REQUIRE( f.Scene.IsPointerOverUI() );
        REQUIRE( f.Button( f.c_OnButton, false ) );
        REQUIRE( f.FirstClicks == 0 );
    }
    SECTION( "captured by a widget" )
    {
        REQUIRE( f.Button( f.c_OnButton, true ) );
        REQUIRE( f.Button( f.c_Outside, true, EButtonID::MouseRight ) );
        REQUIRE( f.Button( f.c_Outside, false ) );

        REQUIRE_FALSE( f.Move( f.c_Outside ) );
        REQUIRE_FALSE( f.Button( f.c_Outside, false, EButtonID::MouseRight ) );
    }
}

TEST_CASE( "Scene: a press stays the UI's when its widget is destroyed", "[Scene]" )
{
    PointerOwnerFixture f;
    REQUIRE( f.Button( f.c_OnButton, true ) );

    f.Scene.DestroyWidget( f.First->GetLayoutID() );
    f.Scene.UpdateLayout( { 400_u, 300_u } );

    REQUIRE( f.Move( f.c_Outside ) );
    REQUIRE( f.Scene.IsPointerOverUI() );
    REQUIRE( f.Button( f.c_Outside, false ) );
    REQUIRE_FALSE( f.Scene.IsPointerOverUI() );
    REQUIRE_FALSE( f.Move( f.c_Outside ) );
}

TEST_CASE( "Scene: a widget that releases its capture mid-press leaves the pointer to what is under it", "[Scene]" )
{
    PointerOwnerFixture f;
    REQUIRE( f.Button( f.c_OnButton, true ) );
    f.Scene.ReleasePointerCapture( c_MousePointerID );

    // Another widget can hover and take the release, e.g. a slot an item is dragged to.
    const Vec2<Unit> onSecond{ 50_u, 80_u };
    REQUIRE( f.Move( onSecond ) );
    REQUIRE( f.Scene.Input.HoveredWidget == f.Second->GetLayoutID() );
    REQUIRE( f.Scene.IsPointerOverUI() );

    REQUIRE_FALSE( f.Move( f.c_Outside ) );
    REQUIRE_FALSE( f.Scene.IsPointerOverUI() );
    REQUIRE_FALSE( f.Button( f.c_Outside, false ) );
}

TEST_CASE( "Scene: IsPointerOverUI follows the pointer that hovers, not a touch that moved since", "[Scene]" )
{
    PointerOwnerFixture f;

    REQUIRE_FALSE( f.Button( f.c_Outside, true ) );
    REQUIRE_FALSE( f.Move( f.c_OnButton ) );
    f.TouchMove( 7, f.c_Outside );
    REQUIRE_FALSE( f.Scene.IsPointerOverUI() );
}

/** @brief Counts the pointer events it is sent. */
struct PointerProbe : IWidget
{
    int Enters{ 0 };
    int Moves{ 0 };
    int Releases{ 0 };

    PointerProbe() : IWidget( WidgetTraits{ .Interactable = true } ) {}

    Reply OnPointerEnter( const PointerEvent& ) override { ++Enters; return Reply::Unhandled(); }
    Reply OnPointerMove( const PointerEvent& ) override { ++Moves; return Reply::Unhandled(); }
    Reply OnButtonReleased( const ButtonEvent& ) override { ++Releases; return Reply::Unhandled(); }
};

TEST_CASE( "Scene: widgets don't hear a pointer whose press began outside the UI", "[Scene]" )
{
    PointerOwnerFixture f;
    PointerProbe*       probe = f.Scene.CreateWidget<PointerProbe>( f.Scene.GetRootWidget() );
    probe->GetLayout().FixedWidth( 100_u ).FixedHeight( 40_u );
    f.Scene.UpdateLayout( { 400_u, 300_u } );
    const Vec2<Unit> onProbe{ 50_u, 130_u };

    f.Button( f.c_Outside, true );
    f.Move( onProbe );
    f.Scene.UpdateLayout( { 400_u, 300_u } );
    REQUIRE( probe->Enters == 0 );
    REQUIRE( probe->Moves == 0 );

    // Released, the widget under the pointer is hovered, but isn't sent the release.
    f.Button( onProbe, false );
    REQUIRE( probe->Releases == 0 );
    REQUIRE( probe->Enters == 1 );
    REQUIRE( f.Scene.IsPointerOverUI() );
}

TEST_CASE( "Scene: ClearHover leaves nothing hovered until the pointer moves", "[Scene]" )
{
    PointerOwnerFixture f;

    REQUIRE( f.Move( f.c_OnButton ) );
    f.Scene.ClearHover();
    REQUIRE_FALSE( f.Scene.IsPointerOverUI() );
    REQUIRE( f.Scene.Input.HoveredWidget == c_InvalidNodeID );

    // Layout doesn't bring the hover back.
    f.First->GetLayout().FixedHeight( 44_u );
    f.Scene.UpdateLayout( { 400_u, 300_u } );
    REQUIRE_FALSE( f.Scene.IsPointerOverUI() );

    REQUIRE( f.Move( f.c_OnButton ) );
    REQUIRE( f.Scene.IsPointerOverUI() );
}

/** @brief Takes the wheel and counts it. */
struct WheelProbe : IWidget
{
    int Scrolls{ 0 };

    WheelProbe() : IWidget( WidgetTraits{ .Interactable = true } ) {}

    Reply OnPointerScroll( const PointerEvent& ) override { ++Scrolls; return Reply::Handled(); }
};

TEST_CASE( "Scene: the wheel is the game's during a press that began outside the UI", "[Scene]" )
{
    PointerOwnerFixture f;
    WheelProbe*         probe = f.Scene.CreateWidget<WheelProbe>( f.Scene.GetRootWidget() );
    probe->GetLayout().FixedWidth( 100_u ).FixedHeight( 40_u );
    f.Scene.UpdateLayout( { 400_u, 300_u } );

    const auto wheel = [&]
    {
        return f.Scene.DispatchInputEvent( { .Device  = EDeviceID::Mouse,
                                             .Payload = PointerEvent{ .Position = { 50_u, 130_u }, .Type = EPointerType::Mouse, .ScrollDelta = { 0_u, 1_u } } } );
    };

    REQUIRE( wheel() );
    REQUIRE( probe->Scrolls == 1 );

    f.Button( f.c_Outside, true );
    REQUIRE_FALSE( wheel() );
    REQUIRE( probe->Scrolls == 1 );
}

TEST_CASE( "Scene: ClearHover leaves a captured pointer with its widget", "[Scene]" )
{
    PointerOwnerFixture f;

    f.Move( f.c_OnButton );
    f.Button( f.c_OnButton, true );
    f.Scene.ClearHover();
    REQUIRE( f.Scene.Input.HoveredWidget == c_InvalidNodeID );
    REQUIRE( f.Scene.IsPointerOverUI() );

    REQUIRE( f.Button( f.c_OnButton, false ) );
    REQUIRE_FALSE( f.Scene.IsPointerOverUI() );
}

TEST_CASE( "Scene: a press after a lost release starts over from what is under it", "[Scene]" )
{
    PointerOwnerFixture f;
    const Vec2<Unit>    onSecond{ 50_u, 80_u };

    SECTION( "lost in the game" )
    {
        REQUIRE_FALSE( f.Button( f.c_Outside, true ) );
    }
    SECTION( "lost on a widget" )
    {
        REQUIRE( f.Button( f.c_OnButton, true ) );
    }

    REQUIRE( f.Button( onSecond, true ) );
    REQUIRE( f.Scene.GetCapturedWidget( c_MousePointerID ) == f.Second->GetLayoutID() );
    REQUIRE( f.Button( onSecond, false ) );
    REQUIRE( f.FirstClicks == 0 );
    REQUIRE( f.SecondClicks == 1 );
}

TEST_CASE( "Scene: a button event moves hover to where it happened", "[Scene]" )
{
    PointerOwnerFixture f;

    f.Move( f.c_OnButton );
    REQUIRE( f.Scene.Input.HoveredWidget == f.First->GetLayoutID() );

    f.Button( { 50_u, 80_u }, true );
    REQUIRE( f.Scene.Input.HoveredWidget == f.Second->GetLayoutID() );
}

TEST_CASE( "SliderWidget: a thumb grabbed off its centre doesn't jump", "[Scene]" )
{
    RatUI::UIContext ui;
    RatUI::Scene scene{ ui };
    PanelWidget* root = scene.CreateRootWidget<PanelWidget>();
    root->GetLayout().LayoutType( ELayoutType::Vertical ).Padding( Edges::All( 10_u ) );
    SliderWidget* slider = scene.CreateWidget<SliderWidget>( root->GetLayoutID(), 0.f, 1.f, 0.5f );
    slider->GetLayout().FixedWidth( 200_u ).FixedHeight( 20_u );
    scene.UpdateLayout( { 400_u, 300_u } );

    const auto button = [&]( Vec2<Unit> a_Position, bool a_Pressed ) {
        scene.DispatchInputEvent( { .Device  = EDeviceID::Mouse,
                                    .Payload = ButtonEvent{ .Button = EButtonID::MouseLeft, .Pressed = a_Pressed, .Released = !a_Pressed, .PointerPosition = a_Position } } );
    };

    // The 16 wide thumb is centred at x 110, over 184 of travel.
    button( { 114_u, 20_u }, true );
    REQUIRE( slider->Value.Get() == Catch::Approx( 0.5f ) );

    scene.DispatchInputEvent( { .Device = EDeviceID::Mouse, .Payload = PointerEvent{ .Position = { 160_u, 20_u }, .Type = EPointerType::Mouse } } );
    REQUIRE( slider->Value.Get() == Catch::Approx( 0.75f ) );
    button( { 160_u, 20_u }, false );

    // A press on the track still brings the thumb's centre to the pointer.
    button( { 18_u, 20_u }, true );
    REQUIRE( slider->Value.Get() == Catch::Approx( 0.f ) );
}

TEST_CASE( "Scene: a wheel gesture stays with the widget that took its first notch", "[Scene]" )
{
    PointerOwnerFixture f;
    WheelProbe*         upper = f.Scene.CreateWidget<WheelProbe>( f.Scene.GetRootWidget() );
    WheelProbe*         lower = f.Scene.CreateWidget<WheelProbe>( f.Scene.GetRootWidget() );
    upper->GetLayout().FixedWidth( 100_u ).FixedHeight( 40_u );
    lower->GetLayout().FixedWidth( 100_u ).FixedHeight( 40_u );
    f.Scene.UpdateLayout( { 400_u, 300_u } );

    const auto wheel = [&]
    {
        f.Scene.DispatchInputEvent( { .Device  = EDeviceID::Mouse,
                                      .Payload = PointerEvent{ .Position = { 50_u, 130_u }, .Type = EPointerType::Mouse, .ScrollDelta = { 0_u, 1_u } } } );
    };

    wheel();
    REQUIRE( upper->Scrolls == 1 );

    // The lower probe slides under the still pointer, and the gesture carries on where it began.
    upper->GetLayout().Visibility( EVisibility::Collapsed );
    f.Scene.UpdateLayout( { 400_u, 300_u } );
    wheel();
    REQUIRE( upper->Scrolls == 2 );
    REQUIRE( lower->Scrolls == 0 );

    // A pause ends it.
    f.Scene.Tick( f.Scene.GetContext().Gestures.WheelLatchSeconds + 0.1 );
    wheel();
    REQUIRE( upper->Scrolls == 2 );
    REQUIRE( lower->Scrolls == 1 );
}

TEST_CASE( "Scene: IsOver is true for the widget under a position and the widgets it is inside", "[Scene]" )
{
    PointerOwnerFixture f;

    REQUIRE( f.Scene.IsOver( f.First->GetLayoutID(), f.c_OnButton ) );
    REQUIRE( f.Scene.IsOver( f.Scene.GetRootWidget(), f.c_OnButton ) );
    REQUIRE_FALSE( f.Scene.IsOver( f.Second->GetLayoutID(), f.c_OnButton ) );
    REQUIRE_FALSE( f.Scene.IsOver( f.First->GetLayoutID(), f.c_Outside ) );
}

TEST_CASE( "Input: IsKeyboardButton is true for keys only", "[Scene]" )
{
    REQUIRE( IsKeyboardButton( EButtonID::KeyA ) );
    REQUIRE( IsKeyboardButton( EButtonID::KeyEscape ) );
    REQUIRE_FALSE( IsKeyboardButton( EButtonID::MouseLeft ) );
    REQUIRE_FALSE( IsKeyboardButton( EButtonID::GamepadA ) );
}

TEST_CASE( "Scene: Reset gives every widget its OnDestroy at the next layout, the destructor at once", "[Scene]" )
{
    ProbeCounts counts;
    {
        RatUI::UIContext ui;
        RatUI::Scene scene{ ui };
        ProbeWidget* root = scene.CreateRootWidget<ProbeWidget>( counts );
        scene.CreateWidget<ProbeWidget>( root->GetLayoutID(), counts );

        scene.Reset();
        REQUIRE( counts.Destroyed == 0 );
        REQUIRE( scene.GetWidget( scene.GetRootWidget() ) == nullptr );

        scene.CreateRootWidget<ProbeWidget>( counts );
        scene.UpdateLayout( { 400_u, 300_u } );
        REQUIRE( counts.Destroyed == 2 );
        REQUIRE( scene.GetWidget( scene.GetRootWidget() ) != nullptr );
    }
    REQUIRE( counts.Destroyed == 3 );
}

namespace
{
    struct SpawnOnDestroy : PanelWidget
    {
        ProbeCounts* Counts{ nullptr };
        void OnDestroy() override { GetScene().CreateRootWidget<ProbeWidget>( *Counts ); }
    };
}

TEST_CASE( "Scene: a widget an OnDestroy creates while the scene is destroyed gets its OnDestroy too", "[Scene]" )
{
    ProbeCounts counts;
    {
        RatUI::UIContext ui;
        RatUI::Scene scene{ ui };
        scene.CreateRootWidget<SpawnOnDestroy>()->Counts = &counts;
    }
    REQUIRE( counts.Destroyed == 1 );
}

TEST_CASE( "Scene: a widget an OnDestroy creates after Reset is kept", "[Scene]" )
{
    ProbeCounts  counts;
    RatUI::UIContext ui;
    RatUI::Scene scene{ ui };
    scene.CreateRootWidget<SpawnOnDestroy>()->Counts = &counts;

    scene.Reset();
    scene.UpdateLayout( { 400_u, 300_u } );
    scene.UpdateLayout( { 400_u, 300_u } );
    REQUIRE( counts.Destroyed == 0 );
    REQUIRE( scene.GetWidget<ProbeWidget>( scene.GetRootWidget() ) != nullptr );
}

TEST_CASE( "Scene: the destructor ends when an OnDestroy always creates another widget", "[Scene]" )
{
    struct Respawning : IWidget
    {
        int* Destroyed{ nullptr };

        void OnDestroy() override
        {
            ++*Destroyed;
            GetScene().CreateRootWidget<Respawning>()->Destroyed = Destroyed;
        }
    };

    int destroyed = 0;
    {
        RatUI::UIContext ui;
        RatUI::Scene scene{ ui };
        scene.CreateRootWidget<Respawning>()->Destroyed = &destroyed;
    }
    REQUIRE( destroyed > 1 );
}

TEST_CASE( "Scene: an OnDestroy that creates a widget inside itself gets that widget destroyed too", "[Scene]" )
{
    struct Nesting : IWidget
    {
        ProbeCounts* Counts{ nullptr };
        void OnDestroy() override { GetScene().CreateWidget<ProbeWidget>( GetLayoutID(), *Counts ); }
    };

    ProbeCounts  counts;
    RatUI::UIContext ui;
    RatUI::Scene scene{ ui };
    scene.CreateRootWidget<Nesting>()->Counts = &counts;
    scene.Reset();
    scene.UpdateLayout( { 400_u, 300_u } );
    REQUIRE( counts.Destroyed == 1 );
}

namespace
{
    /** @brief Runs Action, once, from the callback called Trigger. */
    struct TriggerProbe : ProbeWidget
    {
        const char*      Trigger;
        Callback<void()> Action;

        TriggerProbe( ProbeCounts& a_Counts, const char* a_Trigger, Callback<void()> a_Action )
            : ProbeWidget( a_Counts, WidgetTraits{ .Focus = EFocusPolicy::All, .Interactable = true } )
            , Trigger( a_Trigger )
            , Action( std::move( a_Action ) )
        {}

        void Fire( std::string_view a_Name )
        {
            if ( a_Name == Trigger && IsBound( Action ) )
                Invoke( std::exchange( Action, {} ) );
        }

        Reply OnPointerEnter( const PointerEvent& ) override { Fire( "OnPointerEnter" ); return Reply::Handled(); }
        Reply OnPointerExit( const PointerEvent& ) override { Fire( "OnPointerExit" ); return Reply::Handled(); }
        Reply OnButtonPressed( const ButtonEvent& ) override { Fire( "OnButtonPressed" ); return Reply::Handled(); }
        Reply OnButtonReleased( const ButtonEvent& ) override { Fire( "OnButtonReleased" ); return Reply::Handled(); }
        Reply OnPress( const PressEvent& ) override { Fire( "OnPress" ); return Reply::Handled(); }
        Reply OnDragStart( const DragEvent& ) override { Fire( "OnDragStart" ); return Reply::Handled(); }
        Reply OnDragMove( const DragEvent& ) override { Fire( "OnDragMove" ); return Reply::Handled(); }
        Reply OnDragEnd( const DragEvent& ) override { Fire( "OnDragEnd" ); return Reply::Handled(); }
        void OnFocusLost( const FocusEvent& a_Event ) override { ProbeWidget::OnFocusLost( a_Event ); Fire( "OnFocusLost" ); }
        void OnDestroy() override { ProbeWidget::OnDestroy(); Fire( "OnDestroy" ); }
    };
}

TEST_CASE( "Scene: any input callback can reset the scene and build a new one", "[Scene]" )
{
    const char* trigger = GENERATE( "OnPointerEnter", "OnPointerExit", "OnButtonPressed", "OnButtonReleased", "OnPress",
                                    "OnDragStart", "OnDragMove", "OnDragEnd" );
    CAPTURE( trigger );

    ProbeCounts         old, fresh;
    int                 destroyedInside = -1;
    PointerOwnerFixture f;
    TriggerProbe*       probe = f.Scene.CreateWidget<TriggerProbe>( f.Scene.GetRootWidget(), old, trigger, [&]
    {
        f.Scene.Reset();
        f.Scene.CreateRootWidget<ProbeWidget>( fresh );
        destroyedInside = old.Destroyed;
    } );
    probe->GetLayout().FixedWidth( 100_u ).FixedHeight( 40_u );
    f.Scene.UpdateLayout( { 400_u, 300_u } );

    const Vec2<Unit> onProbe{ 20_u, 130_u };
    f.Move( onProbe );
    f.Button( onProbe, true );
    f.Button( onProbe, false );
    f.Button( onProbe, true );
    f.Move( { 80_u, 130_u } );
    f.Move( { 90_u, 130_u } );
    f.Button( { 90_u, 130_u }, false );
    f.Move( f.c_Outside );
    REQUIRE( destroyedInside == 0 );

    f.Scene.UpdateLayout( { 400_u, 300_u } );
    REQUIRE( old.Destroyed == 1 );
    REQUIRE( fresh.Destroyed == 0 );
    REQUIRE( f.Scene.GetWidget<ProbeWidget>( f.Scene.GetRootWidget() ) != nullptr );
}

TEST_CASE( "Scene: a geometry handler can reset the scene, and the new one is laid out by the same UpdateLayout", "[Scene]" )
{
    ProbeCounts  old, fresh;
    RatUI::UIContext ui;
    RatUI::Scene scene{ ui };
    PanelWidget* root = scene.CreateRootWidget<PanelWidget>();
    int          resets = 0;
    for ( int i = 0; i < 2; ++i )
    {
        ProbeWidget* probe = scene.CreateWidget<ProbeWidget>( root->GetLayoutID(), old );
        probe->GetLayout().NotifyGeometry = true;
        probe->OnGeometry = [&]( const GeometryEvent& )
        {
            if ( ++resets > 1 )
                return;
            scene.Reset();
            scene.CreateRootWidget<ProbeWidget>( fresh );
        };
    }

    scene.UpdateLayout( { 400_u, 300_u } );
    REQUIRE( resets == 2 ); // The second is still told.
    REQUIRE( old.Destroyed == 0 );
    REQUIRE_RECT( scene.GetLayoutNode( scene.GetRootWidget() )->Layout.SceneRect, 0.f, 0.f, 400.f, 300.f );
    REQUIRE_FALSE( scene.IsLayoutPending() );

    scene.UpdateLayout( { 400_u, 300_u } );
    REQUIRE( old.Destroyed == 2 );
    REQUIRE( fresh.Destroyed == 0 );
}

TEST_CASE( "Scene: focus an OnFocusLost moves isn't overridden by the SetFocus that called it", "[Scene]" )
{
    ProbeCounts        old, fresh;
    const WidgetTraits focusable{ .Focus = EFocusPolicy::All };
    RatUI::UIContext   ui;
    RatUI::Scene       scene{ ui };
    const NodeID       root    = scene.CreateRootWidget<PanelWidget>()->GetLayoutID();
    const NodeID       target  = scene.CreateWidget<ProbeWidget>( root, old, focusable )->GetLayoutID();
    NodeID             focused = c_InvalidNodeID;
    Callback<void()>   action;

    SECTION( "to another widget" )
    {
        focused = scene.CreateWidget<ProbeWidget>( root, fresh, focusable )->GetLayoutID();
        action  = [&] { scene.SetFocus( focused ); };
    }
    SECTION( "to a widget of a new scene" )
    {
        action = [&]
        {
            scene.Reset();
            focused = scene.CreateRootWidget<ProbeWidget>( fresh, focusable )->GetLayoutID();
            scene.SetFocus( focused );
        };
    }
    SECTION( "to nothing, by a reset" )
    {
        action = [&] { scene.Reset(); };
    }

    scene.SetFocus( scene.CreateWidget<TriggerProbe>( root, old, "OnFocusLost", action )->GetLayoutID() );
    scene.SetFocus( target );
    REQUIRE( scene.GetFocusedNode() == focused );

    scene.UpdateLayout( { 400_u, 300_u } );
    REQUIRE( scene.GetFocusedNode() == focused );
    REQUIRE( old.FocusLost == 1 );
    REQUIRE( fresh.FocusLost == 0 );
}

TEST_CASE( "Scene: Reset from OnFocusLost or OnDestroy runs it once", "[Scene]" )
{
    ProbeCounts  counts;
    RatUI::UIContext ui;
    RatUI::Scene scene{ ui };
    int          fired = 0;
    const auto   reset = [&] { ++fired; scene.Reset(); };

    SECTION( "OnFocusLost" )
    {
        scene.SetFocus( scene.CreateRootWidget<TriggerProbe>( counts, "OnFocusLost", reset )->GetLayoutID() );
        scene.ClearFocus();
        REQUIRE( counts.FocusLost == 1 );
    }
    SECTION( "OnFocusLost of a widget being destroyed" )
    {
        const NodeID id = scene.CreateRootWidget<TriggerProbe>( counts, "OnFocusLost", reset )->GetLayoutID();
        scene.SetFocus( id );
        scene.DestroyWidget( id );
    }
    SECTION( "OnDestroy" )
    {
        scene.DestroyWidget( scene.CreateRootWidget<TriggerProbe>( counts, "OnDestroy", reset )->GetLayoutID() );
    }

    scene.UpdateLayout( { 400_u, 300_u } );
    REQUIRE( fired == 1 );
    REQUIRE( counts.Destroyed == 1 );
}

TEST_CASE( "Scene: after Reset, focus and nav scopes are the new scene's; key bindings and gesture settings stay", "[Scene]" )
{
    ProbeCounts        counts;
    const WidgetTraits focusable{ .Focus = EFocusPolicy::All };
    RatUI::UIContext ui;
    RatUI::Scene       scene{ ui };
    scene.GetContext().NavMap.BindDefaultDesktop();
    scene.GetContext().Gestures.LongPressSeconds = 3.0;

    ProbeWidget* old = scene.CreateWidget<ProbeWidget>( scene.CreateRootWidget<PanelWidget>()->GetLayoutID(), counts, focusable );
    scene.PushNavScope( scene.GetRootWidget() );
    scene.SetFocus( old->GetLayoutID() );

    scene.Reset();
    REQUIRE( counts.FocusLost == 1 );
    REQUIRE( scene.GetFocusedNode() == c_InvalidNodeID );

    PanelWidget* group = scene.CreateWidget<PanelWidget>( scene.CreateRootWidget<PanelWidget>()->GetLayoutID() );
    group->SetNavGroup( true );
    ProbeWidget* fresh = scene.CreateWidget<ProbeWidget>( group->GetLayoutID(), counts, focusable );
    scene.SetFocus( fresh->GetLayoutID() );
    scene.UpdateLayout( { 400_u, 300_u } );

    REQUIRE( scene.GetFocusedNode() == fresh->GetLayoutID() );
    REQUIRE( scene.GetCurrentNavScope() == group->GetLayoutID() );
    REQUIRE( counts.FocusLost == 1 );
    REQUIRE( scene.GetContext().NavMap.Resolve( EButtonID::KeyEnter ) != ENavAction::None );
    REQUIRE( scene.GetContext().Gestures.LongPressSeconds == 3.0 );
}

// ============================================================================
// Scenes sharing a UIContext
// ============================================================================

namespace
{
    void ClickAt( RatUI::Scene& a_Scene, Vec2<Unit> a_Position )
    {
        a_Scene.DispatchInputEvent( { .Device = EDeviceID::Mouse, .Payload = PointerEvent{ .Position = a_Position, .Type = EPointerType::Mouse } } );
        for ( const bool pressed : { true, false } )
        {
            a_Scene.DispatchInputEvent( { .Device  = EDeviceID::Mouse,
                                          .Payload = ButtonEvent{ .Button = EButtonID::MouseLeft, .Pressed = pressed, .Released = !pressed,
                                                                  .Pointer = c_MousePointerID, .PointerPosition = a_Position } } );
        }
    }

    ButtonWidget* MakeButtonScene( RatUI::Scene& a_Scene, int& a_Clicks )
    {
        PanelWidget*  root   = a_Scene.CreateRootWidget<PanelWidget>();
        ButtonWidget* button = a_Scene.CreateWidget<ButtonWidget>( root->GetLayoutID(), [&a_Clicks]( ButtonBaseWidget& ) { ++a_Clicks; } );
        button->GetLayout().FixedWidth( 100_u ).FixedHeight( 40_u );
        a_Scene.UpdateLayout( { 400_u, 300_u } );
        return button;
    }
}

TEST_CASE( "UIContext: scenes sharing one are laid out, hit and focused on their own", "[Scene][UIContext]" )
{
    RatUI::UIContext ui;
    RatUI::Scene     a{ ui };
    RatUI::Scene     b{ ui };
    int              clicksA = 0;
    int              clicksB = 0;
    ButtonWidget*    buttonA = MakeButtonScene( a, clicksA );
    ButtonWidget*    buttonB = MakeButtonScene( b, clicksB );

    REQUIRE_FALSE( a.GetRootWidget() == b.GetRootWidget() );
    REQUIRE_FALSE( buttonA->GetLayoutID() == buttonB->GetLayoutID() );
    REQUIRE_VEC2( buttonB->GetLayout().Layout.SceneRect.Size, 100.f, 40.f );

    ClickAt( a, { 50_u, 20_u } );
    REQUIRE( clicksA == 1 );
    REQUIRE( clicksB == 0 );

    a.SetFocus( buttonA->GetLayoutID() );
    REQUIRE( a.GetFocusedNode() == buttonA->GetLayoutID() );
    REQUIRE( b.GetFocusedNode() == c_InvalidNodeID );
}

TEST_CASE( "UIContext: resetting one scene leaves the others' widgets alone", "[Scene][UIContext]" )
{
    RatUI::UIContext ui;
    ProbeCounts      countsA, countsB;
    RatUI::Scene     b{ ui };
    ProbeWidget*     rootB = b.CreateRootWidget<ProbeWidget>( countsB );
    b.CreateWidget<ProbeWidget>( rootB->GetLayoutID(), countsB );
    {
        RatUI::Scene a{ ui };
        ProbeWidget* rootA = a.CreateRootWidget<ProbeWidget>( countsA );
        a.CreateWidget<ProbeWidget>( rootA->GetLayoutID(), countsA );

        a.Reset();
        a.UpdateLayout( { 100_u, 100_u } );
        REQUIRE( countsA.Destroyed == 2 );
        REQUIRE( countsB.Destroyed == 0 );
        REQUIRE( b.GetWidget( b.GetRootWidget() ) == rootB );

        a.CreateRootWidget<ProbeWidget>( countsA );
    }
    REQUIRE( countsA.Destroyed == 3 );
    REQUIRE( countsB.Destroyed == 0 );

    b.UpdateLayout( { 100_u, 100_u } );
    REQUIRE_VEC2( rootB->GetLayout().Layout.SceneRect.Size, 100.f, 100.f );
}

TEST_CASE( "UIContext: Reset keeps the navigation bindings", "[Scene][UIContext]" )
{
    RatUI::UIContext ui;
    ui.NavMap.BindDefaultDesktop();
    RatUI::Scene scene{ ui };
    int          clicks = 0;
    MakeButtonScene( scene, clicks );

    scene.Reset();
    ButtonWidget* button = MakeButtonScene( scene, clicks );
    REQUIRE( scene.DispatchInputEvent( { .Device  = EDeviceID::Keyboard,
                                         .Payload = ButtonEvent{ .Button = EButtonID::KeyTab, .Pressed = true } } ) );
    REQUIRE( scene.GetFocusedNode() == button->GetLayoutID() );
}

TEST_CASE( "UIContext: layout hands its scratch memory back", "[Scene][UIContext]" )
{
    RatUI::UIContext ui;
    RatUI::Scene     scene{ ui };
    int              clicks = 0;
    MakeButtonScene( scene, clicks );
    REQUIRE( ui.Scratch.Capacity() == 0 ); // Nothing here needs any.

    const Arena::Mark before = ui.Scratch.GetMark();
    scene.GetLayoutNode( scene.GetRootWidget() )->LayoutType( ELayoutType::Grid );
    scene.UpdateLayout( { 400_u, 300_u } );
    REQUIRE( ui.Scratch.Capacity() > 0 );
    REQUIRE( ui.Scratch.GetMark().Block == before.Block );
    REQUIRE( ui.Scratch.GetMark().Offset == before.Offset );
}

TEST_CASE( "Scene: a root can be replaced right after DestroyWidget asks for it to go", "[Scene]" )
{
    ProbeCounts      counts;
    RatUI::UIContext ui;
    RatUI::Scene     scene{ ui };
    scene.CreateRootWidget<ProbeWidget>( counts );

    scene.DestroyWidget( scene.GetRootWidget() );
    PanelWidget* root = scene.CreateRootWidget<PanelWidget>();
    REQUIRE( counts.Destroyed == 0 );

    scene.UpdateLayout( { 400_u, 300_u } );
    REQUIRE( counts.Destroyed == 1 );
    REQUIRE( scene.GetRootWidget() == root->GetLayoutID() );
    REQUIRE_VEC2( root->GetLayout().Layout.SceneRect.Size, 400.f, 300.f );
}

TEST_CASE( "Scene: a child's OnDestroy can create a widget under the root being destroyed", "[Scene]" )
{
    struct SpawnUnderRoot : IWidget
    {
        ProbeCounts* Counts{ nullptr };
        void OnDestroy() override { GetScene().CreateWidget<ProbeWidget>( GetScene().GetRootWidget(), *Counts ); }
    };

    ProbeCounts counts;
    {
        RatUI::UIContext ui;
        RatUI::Scene     scene{ ui };
        scene.CreateWidget<SpawnUnderRoot>( scene.CreateRootWidget<PanelWidget>()->GetLayoutID() )->Counts = &counts;

        SECTION( "by DestroyWidget" )
        {
            scene.DestroyWidget( scene.GetRootWidget() );
            scene.UpdateLayout( { 400_u, 300_u } );
            REQUIRE( counts.Destroyed == 1 );
            REQUIRE( scene.GetRootWidget() == c_InvalidNodeID );
        }
        SECTION( "by the destructor" ) {}
    }
    REQUIRE( counts.Destroyed == 1 );
}

TEST_CASE( "Scene: a child's OnDestroy can replace the root being destroyed", "[Scene]" )
{
    ProbeCounts counts;
    {
        RatUI::UIContext ui;
        RatUI::Scene     scene{ ui };
        scene.CreateWidget<SpawnOnDestroy>( scene.CreateRootWidget<PanelWidget>()->GetLayoutID() )->Counts = &counts;

        SECTION( "by DestroyWidget" )
        {
            scene.DestroyWidget( scene.GetRootWidget() );
            scene.UpdateLayout( { 400_u, 300_u } );
            REQUIRE( counts.Destroyed == 0 );
            REQUIRE( scene.GetWidget<ProbeWidget>( scene.GetRootWidget() ) != nullptr );
        }
        SECTION( "by the destructor" ) {}
    }
    REQUIRE( counts.Destroyed == 1 );
}

TEST_CASE( "Scene: what is detached from the tree still goes with the scene", "[Scene]" )
{
    const auto CountNodes = []( RatUI::UIContext& a_UI )
    {
        int count = 0;
        a_UI.Nodes.ForEach( [&]( const LayoutNode& ) { ++count; } );
        return count;
    };

    ProbeCounts      counts, otherCounts;
    RatUI::UIContext ui;
    RatUI::Scene     other{ ui };
    other.CreateRootWidget<ProbeWidget>( otherCounts );
    {
        RatUI::Scene scene{ ui };
        const NodeID root = scene.CreateRootWidget<PanelWidget>()->GetLayoutID();

        // A widget, and a widget inside a bare node.
        scene.CreateWidget<ProbeWidget>( root, counts )->GetLayout().DetachFromParent();
        LayoutNode& row = scene.CreateLayoutNode( root );
        scene.CreateWidget<ProbeWidget>( row.ID, counts );
        row.DetachFromParent();

        SECTION( "by Reset" )
        {
            scene.Reset();
            scene.UpdateLayout( { 400_u, 300_u } );
            REQUIRE( counts.Destroyed == 2 );
            REQUIRE( CountNodes( ui ) == 1 );
        }
        SECTION( "by the destructor" ) {}
        SECTION( "by the destructor, already queued" ) { scene.DestroyWidget( row.ID ); }
    }
    REQUIRE( counts.Destroyed == 2 );
    REQUIRE( otherCounts.Destroyed == 0 );
    REQUIRE( CountNodes( ui ) == 1 );
}

#include <RatUI/Widget/Scene.h>

#include <algorithm>
#include <utility>

namespace RatUI
{
    namespace
    {
        NodeID HitTestNode( const LayoutNode& a_Node, Vec2<Unit> a_Position, bool a_InteractableOnly )
        {
            if ( !a_Node.Layout.HitTestable )
                return c_InvalidNodeID;

            if ( !a_Node.Layout.SceneRect.Contains( a_Position ) )
                return c_InvalidNodeID;

            // Later children are drawn on top, so they are tried first.
            for ( const LayoutNode* child = a_Node.LastChild(); child; child = child->PrevSibling() )
            {
                if ( const NodeID hit = HitTestNode( *child, a_Position, a_InteractableOnly ); hit != c_InvalidNodeID )
                    return hit;
            }

            if ( !a_InteractableOnly || ( a_Node.Widget && a_Node.Widget->IsInteractable() ) )
                return a_Node.ID;

            return c_InvalidNodeID;
        }

        constexpr bool IsMove( ENavAction a_Action )
        {
            return a_Action == ENavAction::MoveLeft || a_Action == ENavAction::MoveRight ||
                   a_Action == ENavAction::MoveUp   || a_Action == ENavAction::MoveDown;
        }

        /** @brief Whether a pointer is down in a press that landed on no widget: the game's until it is released. */
        bool IsGamePress( const PointerGestureState& a_Gesture )
        {
            return a_Gesture.IsDown && a_Gesture.PressedWidget == c_InvalidNodeID;
        }

        /** @brief Frees a node and everything below it, without telling the widgets (IWidget::OnDestroy). */
        void FreeTree( NodePool& a_Nodes, LayoutNode& a_Node )
        {
            while ( LayoutNode* child = a_Node.FirstChild() )
                FreeTree( a_Nodes, *child );

            a_Node.DetachFromParent();
            a_Nodes.Deallocate( a_Node.ID );
        }

        /** @brief Sets a flag, and puts it back to what it was at the end of the scope. */
        class ScopedFlag
        {
        public:
            explicit ScopedFlag( bool& a_Flag ) : m_Flag( a_Flag ), m_Previous( std::exchange( a_Flag, true ) ) {}
            ~ScopedFlag() { m_Flag = m_Previous; }
            ScopedFlag( const ScopedFlag& ) = delete;
            ScopedFlag& operator=( const ScopedFlag& ) = delete;

        private:
            bool& m_Flag;
            bool  m_Previous;
        };

    } // namespace

    // ========================================================================
    // Layout
    // ========================================================================

    void Scene::UpdateLayout( Vec2<Unit> a_AvailableSize )
    {
        RATUI_USER_ASSERT( !m_InCallbacks, "Scene::UpdateLayout called from a widget's callback." );
        if ( m_InCallbacks )
            return;

        const ScopedFlag inCallbacks{ m_InCallbacks };
        CleanupDestroyedWidgets();

        const auto NeedsLayout = [&]
        {
            return IsLayoutPending() || !( a_AvailableSize == m_LaidOutSize ) || !( m_SafeArea == m_LaidOutSafeArea );
        };

        // Arrange can ask for another pass (wrapped text changing height), and a geometry handler can change layout,
        // which is then laid out again here. Bounded, as content that never settles would loop forever.
        constexpr u32 c_MaxLayoutPasses = 4;
        u32           passes            = 0;
        LayoutNode*   rootNode          = m_Context.Nodes.Get( m_Root );
        while ( rootNode && passes < c_MaxLayoutPasses && NeedsLayout() )
        {
            ++m_LayoutCount;
            const Rect<Unit>      rootRect{ Vec2<Unit>{ 0_u, 0_u }, a_AvailableSize };
            Array<GeometryChange> changes;
            LayoutContext         layoutCtx{ m_Context.Scratch, m_SafeArea, &changes };

            bool settled = false;
            {
                const ArenaMark scratchMark( m_Context.Scratch );
                for ( ; passes < c_MaxLayoutPasses && !settled; ++passes )
                {
                    MeasureLayoutNode( *rootNode, a_AvailableSize, layoutCtx );
                    settled = !ArrangeLayoutNode( *rootNode, rootRect, layoutCtx );
                }
            }

            ComposeLayout( *rootNode );

            // Layout that ran out of passes carries on at the next call.
            m_LaidOutSize     = settled ? a_AvailableSize : Vec2<Unit>{ Unit{ -1.f }, Unit{ -1.f } };
            m_LaidOutSafeArea = m_SafeArea;

            // Layout is done, so the handlers may change the scene.
            for ( size i = 0; i < Size( changes ); ++i )
            {
                // A node arranged in several passes is reported once, against what it was before the first.
                LayoutNode& node = *changes[i].Node;
                if ( std::any_of( Begin( changes ), Begin( changes ) + i, [&]( const GeometryChange& a_Change ) { return a_Change.Node == &node; } ) )
                    continue;

                const GeometryEvent event{ .Size                = node.Layout.ParentRect.Size,
                                           .PreviousSize        = changes[i].PreviousSize,
                                           .ContentSize         = node.Layout.ContentSize,
                                           .PreviousContentSize = changes[i].PreviousContentSize };
                if ( event.Size == event.PreviousSize && event.ContentSize == event.PreviousContentSize )
                    continue;

                for ( LayoutNode* owner = &node; owner; owner = owner->Parent() )
                {
                    if ( owner->Widget )
                    {
                        owner->Widget->OnGeometryChanged( node, event );
                        break;
                    }
                }
            }

            rootNode = m_Context.Nodes.Get( m_Root ); // A handler may have reset the scene and built a new one.
        }

        if ( !rootNode )
            return;

        if ( m_PendingBringIntoView != c_InvalidNodeID )
        {
            const NodeID target    = m_PendingBringIntoView;
            m_PendingBringIntoView = c_InvalidNodeID;
            BringIntoView( target );
        }

        // Layout or a content offset moved widgets under a pointer that didn't move, or one was shown or hidden.
        if ( rootNode->Layout.IsHitTestDirty )
        {
            rootNode->Layout.IsHitTestDirty = false;
            RefreshHover();
        }
    }

    void Scene::RefreshHover()
    {
        if ( !Input.Hover )
            return;

        // A pen that Tick has forgotten no longer points anywhere.
        const PointerGestureState* gesture = FindValue( Input.PointerStates, Input.Hover->ID );
        if ( !Input.Hover->IsMouse() && !gesture )
            return;

        // The pointer is where it was: only what is under it changed.
        PointerEvent still = *Input.Hover;
        still.Delta        = { 0_u, 0_u };
        still.ScrollDelta  = { 0_u, 0_u };
        SetHovered( HoverTarget( gesture, PointerTarget( gesture, still.Position ), still.Position ), still );
    }

    void Scene::ClearHover()
    {
        if ( !Input.Hover )
            return;

        const PointerEvent last = *Input.Hover;
        Input.Hover = NullOpt;
        SetHovered( c_InvalidNodeID, last );
    }

    bool Scene::DispatchWheel( const PointerEvent& a_Event, NodeID a_Captured )
    {
        WheelLatch&          latch = Input.Wheel;
        const GestureConfig& cfg   = m_Context.Gestures;

        // Moving the pointer or pausing ends the gesture, and a widget holding the pointer takes its wheel.
        const bool latched = a_Captured == c_InvalidNodeID && latch.Widget != c_InvalidNodeID && latch.Pointer == a_Event.ID &&
                             m_ClockSeconds - latch.LastTime <= cfg.WheelLatchSeconds &&
                             Math::DistanceSq( a_Event.Position, latch.Position ) <= Math::Sq( cfg.WheelLatchDistance );
        if ( latched )
        {
            if ( IWidget* widget = GetWidget( latch.Widget ) )
            {
                latch.LastTime = m_ClockSeconds;
                ApplyReply( widget->OnPointerScroll( a_Event ), a_Event.ID );
                return true; // Still the latched widget's at its end: the rest of the gesture doesn't pass to the widgets around it.
            }
        }
        latch = {};

        // Bubbles up, so a scroll container scrolls with the pointer over any of its content.
        // From the topmost node, not just interactable ones, so the wheel works over a scroll container's empty space too.
        const NodeID from = a_Captured != c_InvalidNodeID ? a_Captured : HitTest( a_Event.Position, false );
        for ( LayoutNode* node = m_Context.Nodes.Get( from ); node; node = node->Parent() )
        {
            if ( !node->Widget )
                continue;

            const Reply reply = node->Widget->OnPointerScroll( a_Event );
            ApplyReply( reply, a_Event.ID );
            if ( reply.IsHandled() )
            {
                latch = WheelLatch{ .Widget = node->ID, .Pointer = a_Event.ID, .Position = a_Event.Position, .LastTime = m_ClockSeconds };
                return true;
            }
        }
        return false;
    }

    void Scene::SetHovered( NodeID a_Target, const PointerEvent& a_Event )
    {
        if ( a_Target == Input.HoveredWidget )
            return;

        if ( IWidget* prev = GetWidget( Input.HoveredWidget ) )
            ApplyReply( prev->OnPointerExit( a_Event ), a_Event.ID );

        Input.HoveredWidget = a_Target;

        if ( IWidget* next = GetWidget( a_Target ) )
            ApplyReply( next->OnPointerEnter( a_Event ), a_Event.ID );
    }

    void Scene::Tick( f64 a_DeltaSeconds )
    {
        RATUI_USER_ASSERT( !m_InCallbacks, "Scene::Tick called from a widget's callback." );
        if ( m_InCallbacks )
            return;

        const ScopedFlag inCallbacks{ m_InCallbacks };
        CleanupDestroyedWidgets();

        m_ClockSeconds += a_DeltaSeconds;

        const f64 now = m_ClockSeconds;
        const GestureConfig& cfg = m_Context.Gestures;

        // Long-press detection: scan pointers currently down, not dragging, not already fired.
        for ( auto& [pointerID, gesture] : Input.PointerStates )
        {
            if ( !gesture.IsDown || gesture.IsDragging || gesture.LongPressFired )
                continue;

            if ( now - gesture.LastDownTime < cfg.LongPressSeconds )
                continue;

            gesture.LongPressFired = true;

            if ( IWidget* widget = GetWidget( gesture.PressedWidget ) )
            {
                LongPressEvent evt{ .Position = gesture.DownPosition, .Modifiers = Input.ModifierState };
                ApplyReply( widget->OnLongPress( evt ), pointerID );
            }
        }

        // Touches and pens get a new ID per contact on some platforms, so a pointer that has lifted and can no longer
        // continue a multi-press is forgotten. The mouse is kept: it is always there.
        Array<PointerID> finished;
        for ( const auto& [pointerID, gesture] : Input.PointerStates )
        {
            if ( pointerID != c_MousePointerID && !gesture.IsDown && gesture.CapturedWidget == c_InvalidNodeID
                 && now - gesture.LastPressTime > cfg.MultiPressWindowSeconds )
                PushBack( finished, pointerID );
        }
        for ( const PointerID pointerID : finished )
            Erase( Input.PointerStates, pointerID );

        UpdateWidgets( UpdateEvent{ .DeltaSeconds = static_cast<f32>( a_DeltaSeconds ), .Time = m_ClockSeconds } );
    }

    void Scene::StartUpdating( IWidget& a_Widget )
    {
        if ( a_Widget.m_InUpdateList )
            return;

        a_Widget.m_InUpdateList = true;
        PushBack( m_Updating, a_Widget.GetLayoutID() );
    }

    void Scene::UpdateWidgets( const UpdateEvent& a_Event )
    {
        // Widgets that begin updating during the pass are appended and wait for the next Tick.
        const size count = Size( m_Updating );
        for ( size i = 0; i < count; ++i )
        {
            if ( IWidget* widget = GetWidget( m_Updating[i] ) )
                widget->Update( a_Event );
        }

        // Drop those that are gone or no longer want updates.
        const auto finished = [&]( NodeID a_ID )
        {
            IWidget* widget = GetWidget( a_ID );
            if ( widget && widget->WantsUpdate() )
                return false;

            if ( widget )
                widget->m_InUpdateList = false;
            return true;
        };
        Erase( m_Updating, std::remove_if( Begin( m_Updating ), End( m_Updating ), finished ), End( m_Updating ) );
    }

    void Scene::Render( DrawList& a_DrawList )
    {
        RATUI_USER_ASSERT( !m_InCallbacks, "Scene::Render called from a widget's callback." );
        if ( m_InCallbacks )
            return;

        const ScopedFlag inCallbacks{ m_InCallbacks };
        CleanupDestroyedWidgets();

        if ( LayoutNode* rootNode = m_Context.Nodes.Get( m_Root ) )
            if ( rootNode->Widget )
                rootNode->Widget->Paint( PaintEvent{ a_DrawList } );
    }

    // ========================================================================
    // Widget Lookup
    // ========================================================================

    IWidget* Scene::GetWidget( NodeID a_ID )
    {
        LayoutNode* node = m_Context.Nodes.Get( a_ID );
        return ( node && node->Widget ) ? node->Widget.get() : nullptr;
    }

    const IWidget* Scene::GetWidget( NodeID a_ID ) const
    {
        const LayoutNode* node = m_Context.Nodes.Get( a_ID );
        return ( node && node->Widget ) ? node->Widget.get() : nullptr;
    }

    // ========================================================================
    // Reply Application
    // ========================================================================

    void Scene::ApplyReply( const Reply& a_Reply, PointerID a_Pointer )
    {
        if ( a_Reply.ShouldCapturePointer() )
            CapturePointer( a_Pointer, a_Reply.GetPointerCaptureTarget() );

        if ( a_Reply.ShouldReleasePointer() )
            ReleasePointerCapture( a_Pointer );

        if ( a_Reply.ShouldDisengage() )
            Disengage();

        if ( a_Reply.ShouldSetFocus() )
            SetFocus( a_Reply.GetFocusTarget() );

        if ( a_Reply.ShouldClearFocus() )
            SetFocus( c_InvalidNodeID );

        if ( a_Reply.ShouldEngage() )
            Engage( a_Reply.GetEngageTarget() );
    }

    // ========================================================================
    // Focus
    // ========================================================================

    void Scene::SetFocus( NodeID a_Node )
    {
        CheckOwned( a_Node );
        if ( Input.FocusedWidget == a_Node )
            return;

        // Reject focusing a non-existent or non-focusable widget; c_InvalidNodeID (clear) is always allowed.
        if ( a_Node != c_InvalidNodeID )
        {
            IWidget* target = GetWidget( a_Node );
            if ( !target || !target->IsFocusable() )
                return;
        }

        // An engaged widget stays engaged only while it has focus.
        Disengage();

        // Cleared first, so an OnFocusLost that resets the scene isn't called again for it.
        if ( IWidget* prev = GetWidget( std::exchange( Input.FocusedWidget, c_InvalidNodeID ) ) )
            prev->OnFocusLost( FocusEvent{} );

        // A callback moved focus itself, or a_Node is going away, e.g. because one reset the scene.
        if ( Input.FocusedWidget != c_InvalidNodeID || IsQueuedForDestruction( a_Node ) )
            return;

        Input.FocusedWidget = a_Node;
        SyncNavScopes( a_Node );

        // A pointer focuses what it can already see; keyboard or gamepad focus may land out of view.
        if ( Input.InputMode == EInputMode::Navigation )
            BringIntoView( a_Node );

        if ( IWidget* next = GetWidget( a_Node ) )
            next->OnFocusReceived( FocusEvent{} );
    }

    void Scene::Engage( NodeID a_Node )
    {
        CheckOwned( a_Node );
        IWidget* widget = GetWidget( a_Node );
        if ( !widget || !widget->CanEngage() )
            return;

        SetFocus( a_Node );
        if ( Input.FocusedWidget != a_Node || Input.EngagedWidget == a_Node )
            return;

        Input.EngagedWidget = a_Node;
        widget->OnEngage();
    }

    void Scene::Disengage()
    {
        const NodeID engaged = Input.EngagedWidget;
        if ( engaged == c_InvalidNodeID )
            return;

        Input.EngagedWidget = c_InvalidNodeID;
        if ( IWidget* widget = GetWidget( engaged ) )
            widget->OnDisengage();
    }

    void Scene::OnFocusTraitsChanged( IWidget& a_Widget )
    {
        const NodeID id = a_Widget.GetLayoutID();

        // Navigation was inside it as a group, so it leaves. A scope pushed by hand stays.
        if ( !a_Widget.IsNavGroup() )
        {
            Array<NavScope>& stack = Input.NavStack;
            Erase( stack, std::remove_if( Begin( stack ), End( stack ), [id]( const NavScope& a_Scope ) { return a_Scope.Scope == id && !a_Scope.Modal; } ),
                        End( stack ) );
        }

        if ( !a_Widget.IsFocusable() && Input.FocusedWidget == id )
            ClearFocus();
    }

    void Scene::SyncNavScopes( NodeID a_Focused )
    {
        LayoutNode* node = m_Context.Nodes.Get( a_Focused );
        if ( !node )
            return; // Clearing focus leaves the scopes as they are.

        // Ancestors of the focused widget, outermost first.
        Array<LayoutNode*> path;
        for ( LayoutNode* parent = node->Parent(); parent; parent = parent->Parent() )
            PushBack( path, parent );
        std::reverse( Begin( path ), End( path ) );

        const auto IsOnPath = [&]( NodeID a_ID )
        {
            return std::any_of( Begin( path ), End( path ), [&]( const LayoutNode* a_Node ) { return a_Node->ID == a_ID; } );
        };

        // A scope pushed by hand (e.g. a dialog) stays until it is popped, wherever focus goes, and so does what is
        // under it. Above the innermost one, keep the scopes that still contain the widget; drop the rest.
        size keep = Size( Input.NavStack );
        while ( keep > 0 && !Input.NavStack[keep - 1].Modal )
            --keep;
        while ( keep < Size( Input.NavStack ) && IsOnPath( Input.NavStack[keep].Scope ) )
            ++keep;
        while ( Size( Input.NavStack ) > keep )
            PopBack( Input.NavStack );

        // Push the groups between the innermost kept scope (or the root) and the widget.
        // Each one restores to itself on pop, as if it had been entered with Activate.
        const NodeID innermost = keep > 0 ? Input.NavStack[keep - 1].Scope : m_Root;
        bool         below     = false;
        for ( LayoutNode* scope : path )
        {
            if ( below && scope->Widget && scope->Widget->IsNavGroup() )
                Input.PushNavScope( scope->ID, scope->ID );
            if ( scope->ID == innermost )
                below = true;
        }
    }

    void Scene::EnsureInitialFocus()
    {
        if ( Input.FocusedWidget != c_InvalidNodeID )
            return;

        // Start in the current nav scope (e.g. the group of a text field that Escape just left),
        // and only fall back to the whole scene if that scope has nothing focusable.
        Array<const LayoutNode*> candidates;
        if ( const LayoutNode* scope = m_Context.Nodes.Get( GetCurrentNavScope() ) )
            CollectNavTargets( *scope, candidates );

        if ( Empty( candidates ) )
        {
            if ( const LayoutNode* root = m_Context.Nodes.Get( m_Root ) )
                CollectNavTargets( *root, candidates );
        }

        if ( !Empty( candidates ) )
            SetFocus( candidates[0]->ID );
    }

    // ========================================================================
    // Hit Testing
    // ========================================================================

    NodeID Scene::HitTest( Vec2<Unit> a_Position, bool a_InteractableOnly ) const
    {
        const LayoutNode* root = m_Context.Nodes.Get( m_Root );
        return root ? HitTestNode( *root, a_Position, a_InteractableOnly ) : c_InvalidNodeID;
    }

    bool Scene::IsOver( NodeID a_Node, Vec2<Unit> a_Position ) const
    {
        for ( const LayoutNode* node = m_Context.Nodes.Get( HitTest( a_Position ) ); node; node = node->Parent() )
        {
            if ( node->ID == a_Node )
                return true;
        }
        return false;
    }

    NodeID Scene::PointerTarget( const PointerGestureState* a_Gesture, Vec2<Unit> a_Position ) const
    {
        if ( a_Gesture && a_Gesture->CapturedWidget != c_InvalidNodeID )
            return a_Gesture->CapturedWidget;
        if ( a_Gesture && IsGamePress( *a_Gesture ) )
            return c_InvalidNodeID;
        return HitTest( a_Position );
    }

    NodeID Scene::HoverTarget( const PointerGestureState* a_Gesture, NodeID a_Target, Vec2<Unit> a_Position ) const
    {
        const bool captured = a_Gesture && a_Gesture->CapturedWidget != c_InvalidNodeID;
        return captured && !IsOver( a_Target, a_Position ) ? c_InvalidNodeID : a_Target;
    }

    bool Scene::IsPointerOverUI() const
    {
        for ( const auto& [pointerID, gesture] : Input.PointerStates )
        {
            if ( gesture.CapturedWidget != c_InvalidNodeID )
                return true;
        }

        // Nothing is hovered while the pointer that hovers is down in the game.
        return Input.HoveredWidget != c_InvalidNodeID;
    }

    // ========================================================================
    // Input Dispatch
    // ========================================================================

    bool Scene::DispatchInputEvent( const InputEvent& a_Event )
    {
        // May be nested: a widget's callback can send input (e.g. an on-screen keyboard's key).
        const ScopedFlag inCallbacks{ m_InCallbacks };

		if ( Holds<PointerEvent>( a_Event.Payload ) )
			return ProcessPointerEvent( Get<PointerEvent>( a_Event.Payload ) );

		if ( Holds<ButtonEvent>( a_Event.Payload ) )
			return ProcessButtonEvent( Get<ButtonEvent>( a_Event.Payload ) );

		if ( Holds<TextInputEvent>( a_Event.Payload ) )
			return ProcessTextInputEvent( Get<TextInputEvent>( a_Event.Payload ) );

		return false;
    }

    Optional<Rect<Unit>> Scene::GetTextInputRect() const
    {
        const IWidget* focused = GetWidget( Input.FocusedWidget );
        return focused ? focused->GetTextInputRect() : NullOpt;
    }

    void Scene::ReleaseAllKeys()
    {
        // Taken first: a handler may change what is held.
        const HashMap<EButtonID, KeyPressTarget> presses = std::move( Input.KeyPresses );
        Clear( Input.KeyPresses );
        Input.ModifierState     = EModifier::None;
        Input.DropNextTextInput = false;

        for ( const auto& [button, press] : presses )
        {
            if ( IWidget* target = GetWidget( press.Widget ) )
                target->OnPressCancelled( {} );
        }
    }

    void Scene::CancelPointer( PointerID a_Pointer )
    {
        PointerGestureState* gesture = FindValue( Input.PointerStates, a_Pointer );
        if ( !gesture || ( !gesture->IsDown && gesture->CapturedWidget == c_InvalidNodeID ) )
            return;

        const NodeID held = gesture->CapturedWidget != c_InvalidNodeID ? gesture->CapturedWidget : gesture->PressedWidget;
        gesture->IsDown         = false;
        gesture->IsDragging     = false;
        gesture->PressCount     = 0;
        gesture->CapturedWidget = c_InvalidNodeID;
        gesture->PressedWidget  = c_InvalidNodeID;

        if ( IWidget* widget = GetWidget( held ) )
            widget->OnPressCancelled( { .Pointer = a_Pointer } );

        // The capture is gone, so hover goes back to what is under the pointer.
        RefreshHover();
    }

    void Scene::ReleaseAllPointers()
    {
        Array<PointerID> pointers;
        for ( const auto& [pointerID, gesture] : Input.PointerStates )
            PushBack( pointers, pointerID );
        for ( const PointerID pointerID : pointers )
            CancelPointer( pointerID );
    }

    bool Scene::ProcessTextInputEvent( const TextInputEvent& a_Event )
    {
        // Text produced by a key that navigation used (e.g. Space activating a group, which may
        // focus a text field before the " " arrives) is not typed.
        if ( Input.DropNextTextInput )
        {
            Input.DropNextTextInput = false;
            return true;
        }

        IWidget* focused = GetWidget( Input.FocusedWidget );
        if ( !focused )
            return false;

        const Reply reply = focused->OnTextInput( a_Event );
        ApplyReply( reply );
        return reply.IsHandled();
    }

    bool Scene::ProcessPointerEvent( const PointerEvent& a_Event )
    {
        if ( a_Event.IsMouse() || Math::LengthSq( a_Event.Delta ) > 0_u )
            Input.InputMode = EInputMode::Pointer;

        PointerGestureState& gesture = Input.PointerStates[a_Event.ID];
        const NodeID captured = gesture.CapturedWidget;
        const NodeID target   = PointerTarget( &gesture, a_Event.Position );

        // --- Hover transitions ---
        // Touches have no hover: a finger only points while it presses, and hover is shared by every pointer.
        if ( a_Event.Type != EPointerType::Touch )
        {
            Input.Hover = a_Event;
            SetHovered( HoverTarget( &gesture, target, a_Event.Position ), a_Event );
        }

        bool handled = false;

        // --- Drag detection & movement ---
        const GestureConfig& cfg = m_Context.Gestures;

        if ( gesture.IsDown && !gesture.IsDragging )
        {
            if ( Math::DistanceSq( a_Event.Position, gesture.DownPosition ) > Math::Sq( cfg.DragThreshold ) )
            {
                gesture.IsDragging = true;

                if ( IWidget* widget = GetWidget( gesture.PressedWidget ) )
                {
                    DragEvent drag{
                        .Origin = gesture.DownPosition,
                        .Current = a_Event.Position,
                        .Delta = a_Event.Position - gesture.DownPosition,  // Initial delta (threshold exceeded)
                        .Modifiers = a_Event.Modifiers
                    };
                    ApplyReply( widget->OnDragStart( drag ), a_Event.ID );
                }
            }
        }

        // --- Drag move ---
        if ( gesture.IsDragging )
        {
            if ( IWidget* widget = GetWidget( gesture.PressedWidget ) )
            {
                DragEvent drag{
                    .Origin = gesture.DownPosition,
                    .Current = a_Event.Position,
                    .Delta = a_Event.Delta,  // Per-frame delta
                    .Modifiers = a_Event.Modifiers
                };
                ApplyReply( widget->OnDragMove( drag ), a_Event.ID );
            }
        }

        // --- Raw pointer dispatch (move / scroll) ---
        const bool scrolls = a_Event.ScrollDelta[0] != 0_u || a_Event.ScrollDelta[1] != 0_u;
        if ( scrolls && ( captured != c_InvalidNodeID || !IsGamePress( gesture ) ) )
            handled = DispatchWheel( a_Event, captured );

        if ( IWidget* widget = GetWidget( target ) )
        {
            Reply moveReply = widget->OnPointerMove( a_Event );
            ApplyReply( moveReply, a_Event.ID );
            handled = handled || moveReply.IsHandled();
        }

        // A pointer is the UI's by who it went to, whether or not the widget does anything with it.
        return handled || target != c_InvalidNodeID;
    }

    bool Scene::ProcessButtonEvent( const ButtonEvent& a_Event )
    {
        if ( a_Event.Pressed || a_Event.Released )
            Input.UpdateModifiers( a_Event.Button, a_Event.Pressed );

        const bool isKey = !IsPointerButton( a_Event.Button );

        // A key's text arrives between its press and release, so a later key event ends the window
        // in which text is dropped (see ProcessTextInputEvent).
        if ( isKey )
            Input.DropNextTextInput = false;

        // --- Key release: goes to whatever took the press, even if focus moved since ---
        if ( isKey && a_Event.Released )
        {
            if ( KeyPressTarget* pressed = FindValue( Input.KeyPresses, a_Event.Button ) )
            {
                const KeyPressTarget press = *pressed;
                Erase( Input.KeyPresses, a_Event.Button );

                if ( IWidget* target = GetWidget( press.Widget ) )
                    ApplyReply( press.Activate ? target->OnActivate( { .Pressed = false } ) : target->OnButtonReleased( a_Event ) );
                return true;
            }
        }

        if ( isKey && a_Event.Pressed )
        {
            // --- The focused widget, then its ancestors ---
            for ( LayoutNode* node = m_Context.Nodes.Get( Input.FocusedWidget ); node; node = node->Parent() )
            {
                if ( !node->Widget )
                    continue;

                const NodeID handler = node->ID;
                const Reply  reply   = node->Widget->OnButtonPressed( a_Event );
                ApplyReply( reply );
                if ( reply.IsHandled() )
                {
                    Input.KeyPresses[a_Event.Button] = { .Widget = handler };
                    return true;
                }
            }

            // --- Then navigation ---
            ENavAction navAction = m_Context.NavMap.Resolve( a_Event.Button );
            if ( navAction == ENavAction::Next && HasAnyFlag( a_Event.Modifiers, EModifier::Shift ) )
                navAction = ENavAction::Previous;

            if ( navAction == ENavAction::None )
                return false;

            Input.InputMode = EInputMode::Navigation;
            if ( !ProcessNavPress( navAction, a_Event ) )
                return false;

            // Navigation used the press, so it takes the text and the release that follow.
            Input.DropNextTextInput = true;
            if ( !FindValue( Input.KeyPresses, a_Event.Button ) )
                Input.KeyPresses[a_Event.Button] = {};
            return true;
        }

        // --- Pointer buttons go to the captured widget or the one under the pointer; other releases to the focused widget ---
        NodeID targetWidget = Input.FocusedWidget;

        const PointerID pointer   = ( RatUI::HasValue( a_Event.Pointer ) ? RatUI::Value( a_Event.Pointer ) : c_MousePointerID );
        const bool      isPointer = a_Event.PointerPosition && IsPointerButton( a_Event.Button );
        if ( isPointer )
        {
            Input.InputMode = EInputMode::Pointer;

            // A press of the button that is already down means its release was lost: the old press is cancelled.
            const PointerGestureState* stale = FindValue( Input.PointerStates, pointer );
            if ( a_Event.Pressed && !a_Event.Repeat && stale && stale->IsDown && stale->Button == a_Event.Button )
                CancelPointer( pointer );

            // Found before the gesture changes, so the release that ends a press still goes with it.
            targetWidget = PointerTarget( FindValue( Input.PointerStates, pointer ), *a_Event.PointerPosition );
            UpdateGestureState( a_Event, targetWidget );
        }

        Reply reply = Reply::Unhandled();
        if ( IWidget* widget = GetWidget( targetWidget ) )
        {
            if ( a_Event.Pressed )
                reply = widget->OnButtonPressed( a_Event );
            else if ( a_Event.Released )
                reply = widget->OnButtonReleased( a_Event );

            ApplyReply( reply, pointer );
        }

        if ( !isPointer )
            return reply.IsHandled();

        // The press or release may have changed who holds the pointer, and so what it hovers. Touches don't hover.
        if ( Input.Hover && Input.Hover->ID == pointer )
        {
            Input.Hover->Position = *a_Event.PointerPosition;
            RefreshHover();
        }

        // A pointer button is the UI's by who it went to, whether or not the widget does anything with it.
        return targetWidget != c_InvalidNodeID;
    }

    bool Scene::ProcessNavPress( ENavAction a_Action, const ButtonEvent& a_Event )
    {
        // An engaged widget left this key unhandled: it is offered the action, then arrows stay with it and the rest disengage it.
        if ( IsEngaged( Input.FocusedWidget ) )
        {
            if ( IWidget* engaged = GetWidget( Input.FocusedWidget ) )
            {
                const Reply reply = engaged->OnNavigate( NavEvent{ .Action = a_Action } );
                ApplyReply( reply );
                if ( reply.IsHandled() )
                    return true;
            }

            if ( a_Action == ENavAction::Next || a_Action == ENavAction::Previous )
            {
                Disengage();
                Navigate( a_Action );
            }
            else if ( !IsMove( a_Action ) && !a_Event.Repeat ) // Holding Activate down engages once; its repeats must not disengage again.
            {
                Disengage();
            }
            return true;
        }

        switch ( a_Action )
        {
            case ENavAction::Cancel:
                return Navigate( a_Action );

            case ENavAction::ActivatePressed:
            {
                // Holding the key down activates once, not once per key repeat.
                if ( a_Event.Repeat )
                    return Input.FocusedWidget != c_InvalidNodeID;

                // With nothing focused, the first press only picks the starting widget, as a move does.
                if ( Input.FocusedWidget == c_InvalidNodeID )
                {
                    EnsureInitialFocus();
                    return Input.FocusedWidget != c_InvalidNodeID;
                }

                const NodeID   target       = Input.FocusedWidget;
                const IWidget* widget       = GetWidget( target );
                const bool     sendsRelease = widget && !widget->IsNavGroup() && !widget->CanEngage();

                if ( !Navigate( a_Action ) )
                    return false;

                if ( sendsRelease )
                    Input.KeyPresses[a_Event.Button] = { .Widget = target, .Activate = true };
                return true;
            }

            case ENavAction::MoveLeft:
            case ENavAction::MoveRight:
            case ENavAction::MoveUp:
            case ENavAction::MoveDown:
            case ENavAction::Next:
            case ENavAction::Previous:
            {
                // With nothing focused, the first move or Tab only picks the starting widget. Shift+Tab still
                // moves on from it, wrapping to the last widget.
                const bool hadFocus = Input.FocusedWidget != c_InvalidNodeID;
                EnsureInitialFocus();
                const bool pickedStart = !hadFocus && Input.FocusedWidget != c_InvalidNodeID;
                if ( pickedStart && a_Action != ENavAction::Previous )
                    return true;

                return Navigate( a_Action ) || pickedStart;
            }

            default:
                return false;
        }
    }

    void Scene::UpdateGestureState( const ButtonEvent& a_Event, NodeID a_Hit )
    {
        if ( !a_Event.PointerPosition )
            return;

        // An event without a pointer ID is the mouse's, as in ProcessButtonEvent.
        const PointerID pointer = ( RatUI::HasValue( a_Event.Pointer ) ? RatUI::Value( a_Event.Pointer ) : c_MousePointerID );
        PointerGestureState& gesture = Input.PointerStates[pointer];
        const GestureConfig& cfg = m_Context.Gestures;
        const f64 now = m_ClockSeconds;

        if ( a_Event.Pressed )
        {
            // Another button of a pointer that is already down doesn't start a new gesture or take its capture.
            if ( gesture.IsDown && a_Event.Button != gesture.Button )
                return;

            gesture.Button = a_Event.Button;
            const bool withinWindow = ( now - gesture.LastPressTime ) <= cfg.MultiPressWindowSeconds;
            const bool withinRange  = Math::DistanceSq( *a_Event.PointerPosition, gesture.DownPosition ) <= Math::Sq( cfg.MultiPressDistance );

            if ( !withinWindow || !withinRange )
                gesture.PressCount = 0;

            gesture.PressCount += 1;
            gesture.DownPosition = *a_Event.PointerPosition;
            gesture.LastDownTime = now;
            gesture.PressedWidget = a_Hit;
            gesture.IsDragging = false;
            gesture.LongPressFired = false;
            gesture.IsDown = true;

            if ( IWidget* widget = GetWidget( a_Hit ) )
            {
                // Captured on press, so the drag and the release stay with this widget.
                // The widget can change that in OnButtonPressed.
                gesture.CapturedWidget = a_Hit;

                // Focus moves on press, before the widget sees it, so a drag or a long press focuses too.
                // Pressing something that can't take focus leaves focus where it is.
                if ( widget->IsFocusable() )
                    SetFocus( a_Hit );
            }
            else
            {
                // Pressing empty space (or a non-interactable panel) unfocuses, e.g. leaves a text field.
                SetFocus( c_InvalidNodeID );
            }
        }
        else if ( a_Event.Released && gesture.IsDown && a_Event.Button == gesture.Button )
        {
            // --- Drag end ---
            if ( gesture.IsDragging )
            {
                if ( IWidget* widget = GetWidget( gesture.PressedWidget ) )
                {
                    DragEvent drag{
                        .Origin = gesture.DownPosition,
                        .Current = *a_Event.PointerPosition,
                        .Delta = *a_Event.PointerPosition - gesture.DownPosition,  // Total delta
                        .Modifiers = a_Event.Modifiers
                    };
                    ApplyReply( widget->OnDragEnd( drag ), pointer );
                }
            }
            // --- Click (single, double, triple, etc.) ---
            else if ( !gesture.LongPressFired )
            {
                if ( IWidget* widget = GetWidget( gesture.PressedWidget ) )
                {
                    PressEvent press{
                        .Position = *a_Event.PointerPosition,
                        .PressCount = gesture.PressCount,
                        .Modifiers = a_Event.Modifiers
                    };
                    Reply reply = widget->OnPress( press );
                    ApplyReply( reply, pointer );
                }
            }

            gesture.LastPressTime = now;
            gesture.IsDown = false;
            gesture.IsDragging = false;

            // Release this pointer's capture on button up; other pointers keep theirs
            gesture.CapturedWidget = c_InvalidNodeID;
        }
    }

    // ========================================================================
    // Navigation
    // ========================================================================

    void Scene::PushNavScope( NodeID a_ScopeID )
    {
        CheckOwned( a_ScopeID );
        Input.PushNavScope( a_ScopeID, Input.FocusedWidget, true );
    }

    bool Scene::PopNavScope()
    {
        const Optional<NavScope> popped = Input.PopNavScope();
        if ( !popped )
            return false;

        if ( popped->Restored != c_InvalidNodeID )
            SetFocus( popped->Restored );
        return true;
    }

    NavReply Scene::QueryBoundaryReply( ENavAction a_Action )
    {
        // The scope navigation is in decides: an entered group, or a widget pushed with PushNavScope (e.g. a modal).
        if ( IWidget* scope = GetWidget( GetCurrentNavScope() ) )
            return scope->OnNavigationBoundary( NavEvent{ .Action = a_Action } );
        return NavReply::Escape();
    }

    void Scene::CollectNavTargets( const LayoutNode& a_Scope, Array<const LayoutNode*>& a_Out, bool a_IntoGroups, NodeID a_Keep ) const
    {
        a_Scope.ForEachChild( [&]( const LayoutNode& child )
        {
            if ( !Visibility::IsRendered( child.Layout.Visibility ) )
                return;

            const bool stop  = child.Widget && child.Widget->IsNavStop();
            const bool group = child.Widget && child.Widget->IsNavGroup();

            if ( stop && ( !group || !a_IntoGroups || child.ID == a_Keep ) )
                PushBack( a_Out, &child );

            if ( !group || a_IntoGroups )
                CollectNavTargets( child, a_Out, a_IntoGroups, a_Keep );
        } );
    }

    void Scene::BringIntoView( NodeID a_Node )
    {
        CheckOwned( a_Node );
        // Until the pending layout has run, the node may not be where (or as large as) it is going to be.
        if ( IsLayoutPending() )
        {
            m_PendingBringIntoView = a_Node;
            return;
        }

        const LayoutNode* node = m_Context.Nodes.Get( a_Node );
        if ( !node )
            return;

        // Innermost first: each widget may move the node, so the next one out sees where it ended up.
        for ( LayoutNode* ancestor = node->Parent(); ancestor; ancestor = ancestor->Parent() )
        {
            if ( ancestor->Widget )
                ancestor->Widget->OnBringIntoView( *node );
        }
    }

    void Scene::SetContentOffset( NodeID a_Node, Vec2<Unit> a_Offset )
    {
        CheckOwned( a_Node );
        if ( LayoutNode* node = m_Context.Nodes.Get( a_Node ) )
            RatUI::SetContentOffset( *node, a_Offset );
    }

    bool Scene::Navigate( ENavAction a_Action )
    {
        const auto FocusEnd = [&]( NodeID a_ScopeID, bool a_Last )
        {
            Array<const LayoutNode*> targets;
            if ( const LayoutNode* scopeNode = m_Context.Nodes.Get( a_ScopeID ) )
                CollectNavTargets( *scopeNode, targets );
            if ( Empty( targets ) )
                return false;

            SetFocus( ( a_Last ? Back( targets ) : targets[0] )->ID );
            return true;
        };

        if ( a_Action == ENavAction::None )
            return false;

        if ( a_Action == ENavAction::Cancel )
        {
            // A scope pushed by hand belongs to its widget (e.g. a dialog), which may close itself or stay open instead.
            IWidget* owner = !Empty( Input.NavStack ) && Back( Input.NavStack ).Modal ? GetWidget( Back( Input.NavStack ).Scope ) : nullptr;
            if ( owner )
            {
                const Reply reply = owner->OnNavigate( NavEvent{ .Action = a_Action } );
                ApplyReply( reply );
                if ( reply.IsHandled() )
                    return true;
            }
            return PopNavScope();
        }

        if ( a_Action == ENavAction::ActivatePressed || a_Action == ENavAction::ActivateReleased )
        {
            const NodeID focusedID = Input.FocusedWidget;
            IWidget*     focused   = GetWidget( focusedID );
            if ( !focused )
                return false;

            const bool pressed = a_Action == ENavAction::ActivatePressed;
            if ( pressed && focused->IsNavGroup() )
            {
                Input.PushNavScope( focusedID, focusedID );
                FocusEnd( focusedID, false );
                return true;
            }

            if ( pressed && focused->CanEngage() )
            {
                Engage( focusedID );
                return IsEngaged( focusedID );
            }

            const Reply reply = focused->OnActivate( { .Pressed = pressed } );
            ApplyReply( reply );
            return reply.IsHandled();
        }

        const LayoutNode* focusedNode = m_Context.Nodes.Get( Input.FocusedWidget );

        // Tab order is layout order through every group, wrapping at either end. Only a scope pushed by hand confines it.
        if ( a_Action == ENavAction::Next || a_Action == ENavAction::Previous )
        {
            NodeID rootID = m_Root;
            for ( size i = Size( Input.NavStack ); i-- > 0; )
            {
                if ( Input.NavStack[i].Modal )
                {
                    rootID = Input.NavStack[i].Scope;
                    break;
                }
            }

            Array<const LayoutNode*> targets;
            if ( const LayoutNode* rootNode = m_Context.Nodes.Get( rootID ) )
                CollectNavTargets( *rootNode, targets, true, Input.FocusedWidget );
            if ( Empty( targets ) )
                return false;

            const size  count   = Size( targets );
            const size  current = static_cast<size>( std::find( Begin( targets ), End( targets ), focusedNode ) - Begin( targets ) );
            const bool  forward = a_Action == ENavAction::Next;
            size        next;
            if ( current == count )
                next = forward ? 0 : count - 1;
            else
                next = forward ? ( current + 1 ) % count : ( current + count - 1 ) % count;

            SetFocus( targets[next]->ID );
            return true;
        }

        const NodeID      scopeID   = GetCurrentNavScope();
        const LayoutNode* scopeNode = m_Context.Nodes.Get( scopeID );
        if ( !scopeNode )
            return false;

        if ( !focusedNode )
            return FocusEnd( scopeID, false );

        Array<const LayoutNode*> targets;
        CollectNavTargets( *scopeNode, targets );

        if ( const LayoutNode* nextNode = FindNavigatableNode( a_Action, focusedNode, targets ) )
        {
            SetFocus( nextNode->ID );
            return true;
        }

        // Nothing further that way in the current scope: its widget decides.
        const NavReply navReply = QueryBoundaryReply( a_Action );

        switch ( navReply.GetRule() )
        {
            case NavReply::EBoundaryRule::Escape:
                // Arrows leave a group, back to the group itself. A scope pushed by hand is only left by Cancel or PopNavScope.
                if ( Empty( Input.NavStack ) || Back( Input.NavStack ).Modal )
                    return false;
                return PopNavScope();

            case NavReply::EBoundaryRule::Wrap:
                return FocusEnd( scopeID, a_Action == ENavAction::MoveLeft || a_Action == ENavAction::MoveUp );

            case NavReply::EBoundaryRule::Explicit:
                SetFocus( navReply.GetExplicitTarget() );
                return Input.FocusedWidget == navReply.GetExplicitTarget();
        }

        return false;
    }

    // ========================================================================
    // Widget Lifetime
    // ========================================================================

    void Scene::DestroyWidgetImmediately( LayoutNode& a_Node )
    {
        a_Node.DetachFromParent();

        // Each child detaches itself, so take the first until none are left.
        while ( LayoutNode* child = a_Node.FirstChild() )
            DestroyWidgetImmediately( *child );

        const NodeID id = a_Node.ID;

        // Only now, as a child's OnDestroy may use the root. The root's own may create another.
        if ( m_Root == id )
            m_Root = c_InvalidNodeID;

        // Drop what refers to it. (m_Updating keeps its ID until the next Tick; a stale ID resolves to nothing.)
        if ( IWidget* widget = a_Node.Widget.get() )
        {
            if ( Input.EngagedWidget == id )
            {
                Input.EngagedWidget = c_InvalidNodeID;
                widget->OnDisengage();
            }
            if ( Input.FocusedWidget == id )
            {
                Input.FocusedWidget = c_InvalidNodeID;
                widget->OnFocusLost( FocusEvent{} );
            }
            widget->OnDestroy();

            // It may have created widgets inside itself.
            while ( LayoutNode* child = a_Node.FirstChild() )
                DestroyWidgetImmediately( *child );
        }

        Array<NavScope>& stack = Input.NavStack;
        Erase( stack, std::remove_if( Begin( stack ), End( stack ), [id]( const NavScope& a_Scope ) { return a_Scope.Scope == id; } ), End( stack ) );
        for ( NavScope& scope : stack )
        {
            if ( scope.Restored == id )
                scope.Restored = c_InvalidNodeID;
        }

        for ( auto it = Begin( Input.KeyPresses ); it != End( Input.KeyPresses ); )
            it = it->second.Widget == id ? Erase( Input.KeyPresses, it ) : std::next( it );

        for ( auto& [pointerID, gesture] : Input.PointerStates )
        {
            // A widget destroyed mid-press keeps the pointer until the release, so the rest of the press doesn't go to the game.
            if ( gesture.IsDown )
                continue;

            if ( gesture.CapturedWidget == id )
                gesture.CapturedWidget = c_InvalidNodeID;
            if ( gesture.PressedWidget == id )
                gesture.PressedWidget = c_InvalidNodeID;
        }
        if ( Input.HoveredWidget == id )
            Input.HoveredWidget = c_InvalidNodeID;
        if ( Input.Wheel.Widget == id )
            Input.Wheel = {};

        m_Context.Nodes.Deallocate( id );
        --m_NodeCount;
    }

    bool Scene::IsQueuedForDestruction( NodeID a_Node ) const
    {
        for ( const LayoutNode* node = m_Context.Nodes.Get( a_Node ); node; node = node->Parent() )
        {
            if ( std::find( Begin( m_ToDestroy ), End( m_ToDestroy ), node->ID ) != End( m_ToDestroy ) )
                return true;
        }
        return false;
    }

    void Scene::CleanupDestroyedWidgets()
    {
        // Destroying can queue more (e.g. from OnDestroy), so by index, until none are left.
        for ( size i = 0; i < Size( m_ToDestroy ); ++i )
        {
            if ( LayoutNode* node = m_Context.Nodes.Get( m_ToDestroy[i] ) )
                DestroyWidgetImmediately( *node );
        }

        Clear( m_ToDestroy );
    }

    void Scene::Reset()
    {
        // Queued, not destroyed here: one of the widgets may have called this. What the next screen would inherit goes now.
        ClearFocus();
        Clear( Input.NavStack );
        m_PendingBringIntoView = c_InvalidNodeID;

        for ( NodeID id : CollectTrees() )
            DestroyWidget( id );
        m_Root = c_InvalidNodeID;
    }

    Scene::~Scene()
    {
        m_InCallbacks = true;

        // Queued too, so an OnDestroy may create another root, as when Tick destroys it.
        DestroyWidget( m_Root );
        if ( LayoutNode* root = m_Context.Nodes.Get( m_Root ) )
            DestroyWidgetImmediately( *root );

        // Then what was outside the root, or created by an OnDestroy. In rounds, as those can create more. Bounded, as
        // one that always does would never let it end: what is left then goes without its OnDestroy.
        constexpr u32 c_MaxRounds = 8;
        for ( u32 round = 0; round < c_MaxRounds && m_NodeCount > 0; ++round )
        {
            for ( NodeID id : CollectTrees() )
                if ( LayoutNode* node = m_Context.Nodes.Get( id ) )
                    DestroyWidgetImmediately( *node );
        }

        if ( m_NodeCount > 0 )
        {
            for ( NodeID id : CollectTrees() )
                FreeTree( m_Context.Nodes, *m_Context.Nodes.Get( id ) );
        }

        --m_Context.m_SceneCount;
    }

    LayoutNode& Scene::CreateLayoutNode( NodeID a_ParentID, LayoutStyle a_Style )
    {
        if ( const IWidget* parent = GetWidget( a_ParentID ) )
            a_ParentID = parent->GetContentNodeID();

        // A node made under a parent that is gone is never drawn. Without asserts it is kept until Reset or the scene's end.
        LayoutNode* parentNode = m_Context.Nodes.Get( a_ParentID );
        RATUI_USER_ASSERT( parentNode, "Creating a widget or layout node under a parent that doesn't exist." );
        CheckOwned( a_ParentID );

        LayoutNode& node = AllocateLayoutNode( a_Style );
        if ( parentNode )
            parentNode->PushBackChild( node );
        return node;
    }

    LayoutNode& Scene::CreateRootNode()
    {
        // A root queued for destruction may be replaced: it goes at the next Tick, UpdateLayout or Render.
        RATUI_USER_ASSERT( !m_Context.Nodes.IsValid( m_Root ) || std::find( Begin( m_ToDestroy ), End( m_ToDestroy ), m_Root ) != End( m_ToDestroy ),
                           "A scene has one root widget: Reset() the scene before creating another." );

        LayoutNode& node = AllocateLayoutNode( {} );
        m_Root           = node.ID;
        m_LaidOutSize    = { Unit{ -1.f }, Unit{ -1.f } };
        return node;
    }

    void Scene::CheckOwned( NodeID a_ID ) const
    {
        [[maybe_unused]] const LayoutNode* node = m_Context.Nodes.Get( a_ID );
        RATUI_USER_ASSERT( !node || node->m_Scene == this, "Passed a node of another scene sharing this UIContext." );
    }

    Array<NodeID> Scene::CollectTrees()
    {
        Array<NodeID> trees;
        m_Context.Nodes.ForEach( [&]( const LayoutNode& a_Node )
        {
            if ( !a_Node.Parent() && a_Node.m_Scene == this )
                PushBack( trees, a_Node.ID );
        } );
        return trees;
    }

    LayoutNode& Scene::AllocateLayoutNode( LayoutStyle a_Style )
    {
        LayoutNode* node = m_Context.Nodes.Get( m_Context.Nodes.Allocate( a_Style ) );
        RATUI_ASSERT( node, "Failed to allocate layout node." );
        node->m_Scene = this;
        ++m_NodeCount;
        return *node;
    }

} // namespace RatUI

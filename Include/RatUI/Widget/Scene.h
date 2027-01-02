#pragma once
#include "../Core.h"
#include "../Layout/LayoutEngine.h"
#include "../Input/InputEvent.h"
#include "../Input/Navigation.h"
#include "../Input/InputState.h"
#include "../Text/ITextMetrics.h"
#include "IWidget.h"
#include "UIContext.h"

namespace RatUI
{

    /**
     * @brief One tree of widgets under a single root, with its own focus, hover and input state. Its nodes and settings
     * come from the UIContext it is made with, which many scenes can share.
     *
     * @example
     * UIContext ui;
     * ui.NavMap.BindDefaultDesktop();
     *
     * Scene scene{ ui };
     * PanelWidget*  root   = scene.CreateRootWidget<PanelWidget>();
     * ButtonWidget* button = scene.CreateWidget<ButtonWidget>( root->GetLayoutID() );
     *
     * // In your main loop:
     * scene.DispatchInputEvent( event );
     * scene.Tick( deltaSeconds );
     * scene.UpdateLayout( { 800_u, 600_u } );
     * scene.Render( drawList );
     */
    class Scene
    {
    public:
        explicit Scene( UIContext& a_Context ) : m_Context( a_Context ) { ++m_Context.m_SceneCount; }
        /**
         * @brief Destroys every widget as DestroyWidget does, so their callbacks run here: destroy the scene before anything
         * they use. Widgets an OnDestroy creates are destroyed too, but an OnDestroy that keeps creating more is cut off
         * after a few rounds, and the widgets left then get no OnDestroy.
         */
        ~Scene();
        Scene( const Scene& ) = delete;
        Scene& operator=( const Scene& ) = delete;
        Scene( Scene&& ) = delete; // Widgets point back at their scene.
        Scene& operator=( Scene&& ) = delete;

        InputState Input{}; ///< The current input state. Prefer Scene's methods (SetFocus, Navigate, etc.) over mutating this directly.

        RATUI_NODISCARD       UIContext& GetContext()       { return m_Context; }
        RATUI_NODISCARD const UIContext& GetContext() const { return m_Context; }

        /** @brief The scene's root widget, or c_InvalidNodeID if it has none: before CreateRootWidget, after Reset, and once the root is destroyed. */
        RATUI_NODISCARD NodeID GetRootWidget() const { return m_Root; }

        // - Scene Management

        /**
         * @brief Sends an input event to the widgets. Returns whether the UI used it; an event it returns false for
         * (e.g. Escape with nothing to cancel) is the host's to act on. A pointer event is the UI's while the pointer
         * is over an interactable widget or held by one (see IsPointerOverUI), whatever the widget does with it.
         * A press is tracked by its first button, so with several buttons held a release can be returned true for
         * a button whose press was the game's: act on releases whatever this returns.
         */
        bool DispatchInputEvent( const InputEvent& a_Event );

        /**
         * @brief Updates the layout of all widgets in the scene based on the given available size.
         * Does nothing when no node was marked dirty and the size and safe area are unchanged since the last call.
         * Layout results (ParentRect, SceneRect, ContentSize) are up to date when it returns.
         * Like Tick and Render, not to be called from a widget's callback: it is where destroyed widgets go.
         * @param a_AvailableSize The total available size for the scene, which is typically the size of the window or rendering area.
         */
        void UpdateLayout( Vec2<Unit> a_AvailableSize );

        /** @brief How many times layout has run. Lets a widget tell whether a layout has gone by since it noted the count. */
        RATUI_NODISCARD u64 GetLayoutCount() const { return m_LayoutCount; }

        /** @brief Whether a node changed since the last layout, so the next UpdateLayout will lay the scene out again. */
        RATUI_NODISCARD bool IsLayoutPending() const
        {
            const LayoutNode* root = m_Context.Nodes.Get( m_Root );
            return root && ( root->Layout.IsDirty || root->Layout.IsDescendantDirty );
        }

        /**
         * @brief Sets the insets from the scene's edges that content should avoid, such as a phone's notch,
         * rounded corners and home bar, or a TV's overscan. A node opts in per edge with LayoutStyle::SafeAreaEdges and
         * is inset by what its ancestors haven't already cleared (SafeAreaInsets( node )). Applied by the next
         * UpdateLayout, which re-measures only the nodes the change reaches.
         */
        void SetSafeArea( const Edges& a_SafeArea ) { m_SafeArea = a_SafeArea; }
        RATUI_NODISCARD const Edges& GetSafeArea() const { return m_SafeArea; }

        /**
         * @brief Advances the scene's clock: resolves time-based gestures (long-press), then advances playing animations
         * and updates the widgets that asked for it (IWidget::OnUpdate). Call once per frame, after input and before
         * UpdateLayout, so what an update changes is laid out the same frame. The delta is used as given: clamp it
         * after a stall (a breakpoint, a suspended app).
         */
        void Tick( f64 a_DeltaSeconds );

        /**
         * @brief Renders the scene by invoking the OnPaint method of the root widget, which recursively renders all child widgets.
         * @param a_DrawList The draw list to which rendering commands should be added.
         */
        void Render( DrawList& a_DrawList );

        // - Focus Management

        /** @brief Returns the NodeID of the currently focused widget, or c_InvalidNodeID if no widget is focused. */
        RATUI_NODISCARD NodeID GetFocusedNode() const { return Input.FocusedWidget; }

        /**
         * @brief Whether a_Node should draw its focus ring: it has focus and input is navigation-driven.
         * A click focuses a button too, but pointer users don't need a ring for it.
         */
        RATUI_NODISCARD bool IsFocusVisible( NodeID a_Node ) const
        {
            return Input.FocusedWidget == a_Node && Input.InputMode == EInputMode::Navigation;
        }

        /**
         * @brief Sets the focus to the specified widget, if it is focusable. Fires OnFocusLost/OnFocusReceived.
         * An OnFocusLost that focuses another widget, or resets the scene, has the last word.
         */
        void SetFocus( NodeID a_Node );

        /** @brief Clears the focus from the current focused widget. */
        void ClearFocus() { SetFocus( c_InvalidNodeID ); }

        /**
         * @brief Asks every widget a_Node is inside, innermost first, to bring it into view (IWidget::OnBringIntoView),
         * e.g. a scroll container scrolling to it. Done for focus that keyboard or gamepad navigation moves.
         * While a layout is pending, where the node is isn't known yet: it is done at the end of the next UpdateLayout.
         */
        void BringIntoView( NodeID a_Node );

        /**
         * @brief Moves a_Node's children by a_Offset from where layout put them (LayoutNode::ContentOffset), e.g. to
         * scroll them. Layout isn't run: only where they are drawn and hit changes.
         */
        void SetContentOffset( NodeID a_Node, Vec2<Unit> a_Offset );

        /** @brief Focuses a_Node and engages it, if it can be engaged (see IWidget::CanEngage). */
        void Engage( NodeID a_Node );

        /** @brief Disengages the engaged widget, if any, keeping it focused. */
        void Disengage();

        /** @brief Whether a_Node is the engaged widget. */
        RATUI_NODISCARD bool IsEngaged( NodeID a_Node ) const
        {
            return a_Node != c_InvalidNodeID && Input.EngagedWidget == a_Node;
        }

        // - Pointer Capture: each pointer (the mouse, each touch, each pen) is captured on its own, so several fingers can
        //   hold different widgets at once.

        /** @brief Sends a_Pointer's events to a_Node until the capture is released, wherever the pointer goes. */
        void CapturePointer( PointerID a_Pointer, NodeID a_Node )
        {
            CheckOwned( a_Node );
            Input.PointerStates[a_Pointer].CapturedWidget = a_Node;
        }

        /** @brief Ends a_Pointer's capture, if it has one. */
        void ReleasePointerCapture( PointerID a_Pointer )
        {
            if ( PointerGestureState* gesture = FindValue( Input.PointerStates, a_Pointer ) )
                gesture->CapturedWidget = c_InvalidNodeID;
        }

        /** @brief The widget capturing a_Pointer, or c_InvalidNodeID. A widget destroyed mid-press stays here until the release. */
        RATUI_NODISCARD NodeID GetCapturedWidget( PointerID a_Pointer ) const
        {
            const PointerGestureState* gesture = FindValue( Input.PointerStates, a_Pointer );
            return gesture ? gesture->CapturedWidget : c_InvalidNodeID;
        }

        /**
         * @brief Whether a_Position would hit a_Node or something inside it: inside its parents' clips and not under
         * another interactable widget. A captured widget is hovered only while this holds.
         */
        RATUI_NODISCARD bool IsOver( NodeID a_Node, Vec2<Unit> a_Position ) const;

        /**
         * @brief Whether the pointer is the UI's, so the game should leave it alone: it is over an interactable
         * widget (WidgetTraits::Interactable), or a widget has captured it. A press that landed on no widget is the
         * game's until it is released, so a drag begun in the game stays the game's when it crosses the UI. A widget
         * that releases its capture mid-press leaves the pointer to whatever is under it.
         * With several pointers it is true while any is captured; DispatchInputEvent answers for the pointer of
         * its event. Touches don't hover, so a touch host should use what DispatchInputEvent returns.
         */
        RATUI_NODISCARD bool IsPointerOverUI() const;

        /**
         * @brief Tells the scene the mouse or pen is no longer over it, e.g. it left the window or the game took it
         * for mouse look. Nothing is hovered until it moves again.
         */
        void ClearHover();

        /** @brief Whether input is currently pointer-driven or navigation-driven; useful for widgets deciding whether to show a focus ring. */
        RATUI_NODISCARD EInputMode GetInputMode() const { return Input.InputMode; }

        /**
         * @brief Where the focused widget is taking typed text (see IWidget::GetTextInputRect), or empty if it isn't.
         * Platform layers use it to show an on-screen keyboard and place the IME.
         */
        RATUI_NODISCARD Optional<Rect<Unit>> GetTextInputRect() const;

        /** @brief Whether the focused widget is taking typed text. Platform layers can use this to skip their own key shortcuts. */
        RATUI_NODISCARD bool WantsTextInput() const { return HasValue( GetTextInputRect() ); }

        /**
         * @brief Forgets held keys and modifiers without sending releases. Call when the window loses
         * keyboard focus, since the releases of keys held at that moment go to another window.
         * Each widget holding a key is told (IWidget::OnPressCancelled), so nothing stays pressed or gets activated.
         */
        void ReleaseAllKeys();

        /**
         * @brief Ends a_Pointer's press and capture without a release, e.g. when the platform cancels a touch.
         * The widget holding it is told (IWidget::OnPressCancelled); no click or drag end is sent.
         */
        void CancelPointer( PointerID a_Pointer );

        /**
         * @brief CancelPointer for every pointer, e.g. when the window loses the mouse while a button is down.
         * A press whose release never arrives keeps its pointer (no widget hovers during one that began outside
         * the UI) until this, CancelPointer, or the next press of the same button.
         */
        void ReleaseAllPointers();

        // - Navigation

        /** @brief Performs a navigation action. Returns whether it did anything (moved focus, entered or left a scope, activated a widget). */
        bool Navigate( ENavAction a_Action );

        /**
         * @brief Confines navigation to a_ScopeID's widgets (e.g. a dialog) until it is popped, remembering the
         * focused widget so it can be restored then. Cancel pops it, unless its widget handles the Cancel in
         * IWidget::OnNavigate.
         */
        void PushNavScope( NodeID a_ScopeID );

        /** @brief Leaves the current nav scope, restoring the focus it remembered. Returns false if there was none. */
        bool PopNavScope();
        RATUI_NODISCARD NodeID GetCurrentNavScope() const { return Input.GetCurrentNavScope( m_Root ); }

        /** @brief If no widget is currently focused, focuses the first focusable widget in the scene. Called automatically the first time navigation input arrives. */
        void EnsureInitialFocus();

        // - Widget Management

        /**
         * @brief Creates a layout node as the last child of a_ParentID, a live node of this scene. If the parent is a
         * widget that keeps its children in an inner node (IWidget::GetContentNodeID, e.g. a scroll container), the node goes there.
         */
        LayoutNode& CreateLayoutNode( NodeID a_ParentID, LayoutStyle a_Style = {} );

        /** @brief The node with a_ID. The pool is shared with the context's other scenes: pass only this scene's ids. */
        RATUI_NODISCARD       LayoutNode* GetLayoutNode( NodeID a_ID )       { return m_Context.Nodes.Get( a_ID ); }
        RATUI_NODISCARD const LayoutNode* GetLayoutNode( NodeID a_ID ) const { return m_Context.Nodes.Get( a_ID ); }

        /**
         * @brief Creates a widget as the last child of a_ParentID, a live node of this scene. If the parent is a widget
         * that keeps its children in an inner node (IWidget::GetContentNodeID, e.g. a scroll container), the widget goes there.
         */
        template<std::derived_from<IWidget> WidgetType, typename... Args>
        WidgetType* CreateWidget( NodeID a_ParentID, Args&&... a_Args );

        /** @brief Creates the scene's root widget. A scene has one: Reset() or destroy it before making another. */
        template<std::derived_from<IWidget> WidgetType, typename... Args>
        WidgetType* CreateRootWidget( Args&&... a_Args );

        /** @brief Destroys the widget with the specified ID, including its children, at the start of the next Tick, UpdateLayout or Render. */
        void DestroyWidget( NodeID a_WidgetID )
        {
            CheckOwned( a_WidgetID );
            PushBack( m_ToDestroy, a_WidgetID );
        }

        RATUI_NODISCARD IWidget* GetWidget( NodeID a_ID );

        RATUI_NODISCARD const IWidget* GetWidget( NodeID a_ID ) const;

        template<std::derived_from<IWidget> WidgetType>
        RATUI_NODISCARD WidgetType* GetWidget( NodeID a_ID ) { return dynamic_cast<WidgetType*>( GetWidget( a_ID ) ); }

        template<std::derived_from<IWidget> WidgetType>
        RATUI_NODISCARD const WidgetType* GetWidget( NodeID a_ID ) const { return dynamic_cast<const WidgetType*>( GetWidget( a_ID ) ); }

        template<std::invocable<IWidget&> Func>
        void ForEachChildWidget( NodeID a_NodeID, Func&& a_Func );

        template<std::invocable<const IWidget&> Func>
        void ForEachChildWidget( NodeID a_NodeID, Func&& a_Func ) const;

        /**
         * @brief Empties the scene, e.g. to build another screen right after. May be called from any widget's callback.
         * Focus and nav scopes are cleared here. The widgets are destroyed as DestroyWidget does, at the start of the next
         * Tick, UpdateLayout or Render, so keep what their OnDestroy uses until then. What is created after this call is
         * kept, also by an OnDestroy. The scene has no root until you create one, so an OnDestroy that creates widgets
         * under GetRootWidget() has to check it. The context and the other scenes on it aren't touched.
         */
        void Reset();

    protected:
        friend class IWidget;

        // --- Internal State ---

        UIContext&         m_Context;
        NodeID             m_Root{};
        u32                m_NodeCount{ 0 }; ///< Live nodes of this scene, so destroying it only searches the shared pool if some are outside its root.
        Array<NodeID>      m_ToDestroy;
        Array<NodeID>      m_Updating;       ///< Widgets that are updated each Tick, in the order they began. A destroyed widget's entry is dropped by the next Tick.
        bool               m_InCallbacks{ false }; ///< Widgets may be running (inside Tick, UpdateLayout, Render or DispatchInputEvent), so none can be destroyed.
        u64                m_LayoutCount{ 0 };   ///< Layouts run so far.
        f64                m_ClockSeconds{ 0.0 };
        Edges              m_SafeArea{};
        Vec2<Unit>         m_LaidOutSize{ Unit{ -1.f }, Unit{ -1.f } }; ///< What the last layout ran with, to skip one that would change nothing. Negative: none yet.
        Edges              m_LaidOutSafeArea{};
        NodeID             m_PendingBringIntoView{}; ///< Asked for while a layout was pending.

        // --- Internal Methods ---

        /** @brief Applies a_Reply's requests; a capture request or release applies to a_Pointer. */
        void ApplyReply( const Reply& a_Reply, PointerID a_Pointer = c_MousePointerID );

        /** @brief Lists a_Widget in m_Updating, unless it already is. */
        void StartUpdating( IWidget& a_Widget );

        /** @brief Updates the widgets in m_Updating, then drops those that are gone or no longer want updates (IWidget::WantsUpdate). */
        void UpdateWidgets( const UpdateEvent& a_Event );

        /** @brief A widget's focus policy or group flag changed: drops the focus and group scope it can no longer hold. */
        void OnFocusTraitsChanged( IWidget& a_Widget );

        /** @brief What to do when a move inside the current nav scope finds nothing: asks the group it is inside. */
        NavReply QueryBoundaryReply( ENavAction a_Action );

        /**
         * @brief Makes the nav scope stack match the newly focused widget's position in the tree.
         * Scopes that don't contain the widget are dropped, and its enclosing groups are pushed,
         * so arrow keys move between its siblings after it was focused by a click, Tab or SetFocus().
         */
        void SyncNavScopes( NodeID a_Focused );

        bool ProcessPointerEvent( const PointerEvent& a_Event );

        /**
         * @brief Re-hit-tests the last pointer position after layout moved or removed widgets, so hover follows
         * without a new pointer event. Sends only OnPointerExit/OnPointerEnter: the pointer itself didn't move.
         */
        void RefreshHover();

        /**
         * @brief Sends a wheel event to the widget its gesture is latched to (WheelLatch), or else bubbles it up from the
         * deepest node under the pointer (or its captor) and latches the gesture to the widget that takes it.
         */
        bool DispatchWheel( const PointerEvent& a_Event, NodeID a_Captured );

        /** @brief Moves hover to a_Target, sending OnPointerExit and OnPointerEnter if it changed. */
        void SetHovered( NodeID a_Target, const PointerEvent& a_Event );

        bool ProcessButtonEvent( const ButtonEvent& a_Event );
        bool ProcessTextInputEvent( const TextInputEvent& a_Event );

        /** @brief Handles a press of a button mapped to a_Action. Returns whether navigation used it. */
        bool ProcessNavPress( ENavAction a_Action, const ButtonEvent& a_Event );

        /** @brief Tracks a pointer button's gesture (press, drag, multi-press). a_Hit is the widget under a press. */
        void UpdateGestureState( const ButtonEvent& a_Event, NodeID a_Hit );

        /**
         * @brief The topmost node under a_Position: the topmost interactable widget, or with a_InteractableOnly false
         * any node (e.g. the empty area of a scroll container).
         */
        NodeID HitTest( Vec2<Unit> a_Position, bool a_InteractableOnly = true ) const;

        /**
         * @brief The widget a pointer's events go to: the one capturing it, none while it is down in a press that
         * landed on no widget (the game's), else the one under a_Position. a_Gesture may be null.
         */
        NodeID PointerTarget( const PointerGestureState* a_Gesture, Vec2<Unit> a_Position ) const;

        /** @brief What a pointer at a_Position hovers: a_Target (its PointerTarget), but a capturing widget only while the pointer is over it. */
        NodeID HoverTarget( const PointerGestureState* a_Gesture, NodeID a_Target, Vec2<Unit> a_Position ) const;

        /**
         * @brief The navigation stops inside a_Scope, in layout order. Arrow keys move between stops outside groups:
         * a group is a stop itself and its contents are reached by entering it. With a_IntoGroups (Tab) the stops
         * inside groups are collected instead of the groups, except a_Keep, the group focus is on.
         */
        void CollectNavTargets( const LayoutNode& a_Scope, Array<const LayoutNode*>& a_Out, bool a_IntoGroups = false, NodeID a_Keep = c_InvalidNodeID ) const;

        /** @brief Whether a_Node or something it is inside is queued for destruction. */
        bool IsQueuedForDestruction( NodeID a_Node ) const;

        /** @brief Asserts a_ID isn't a live node of another scene sharing the context. */
        void CheckOwned( NodeID a_ID ) const;

        /** @brief The tops of this scene's trees: its root, and nodes reset or detached from it. Searches the whole shared pool. */
        Array<NodeID> CollectTrees();

        /** @brief Allocates the root's node. Asserts the scene has no root, other than one queued for destruction. */
        LayoutNode& CreateRootNode();

        /** @brief Allocates a node of this scene, with no parent, from the context's pool. */
        LayoutNode& AllocateLayoutNode( LayoutStyle a_Style );

        /** @brief Makes a widget in a_Node and links it to this scene. */
        template<std::derived_from<IWidget> WidgetType, typename... Args>
        WidgetType* ConstructWidget( LayoutNode& a_Node, Args&&... a_Args );

        void DestroyWidgetImmediately( LayoutNode& a_Node );
        void CleanupDestroyedWidgets();
    };

    // === Inline Implementations ===

    template<std::derived_from<IWidget> WidgetType, typename... Args>
    WidgetType* Scene::CreateRootWidget( Args&&... a_Args )
    {
        return ConstructWidget<WidgetType>( CreateRootNode(), std::forward<Args>( a_Args )... );
    }

    template<std::derived_from<IWidget> WidgetType, typename... Args>
    WidgetType* Scene::CreateWidget( NodeID a_ParentID, Args&&... a_Args )
    {
        return ConstructWidget<WidgetType>( CreateLayoutNode( a_ParentID ), std::forward<Args>( a_Args )... );
    }

    template<std::derived_from<IWidget> WidgetType, typename... Args>
    WidgetType* Scene::ConstructWidget( LayoutNode& a_Node, Args&&... a_Args )
    {
        a_Node.Widget = MakeUnique<WidgetType>( std::forward<Args>( a_Args )... );

        // Wire up back-references for the widget
        a_Node.Widget->m_Scene    = this;
        a_Node.Widget->m_LayoutID = a_Node.ID;

        if constexpr ( IWidget::HasMixin<ThemeMixin> )
        {
            if ( !a_Node.Widget->Theme )
                a_Node.Widget->Theme = m_Context.DefaultTheme;
        }

        if ( a_Node.Widget->WantsUpdate() )
            StartUpdating( *a_Node.Widget );

        // Call construct after fully initialized and linked into hierarchy, in case widget logic depends on that
        WidgetType& widget = static_cast<WidgetType&>( *a_Node.Widget );
        widget.OnConstruct();

        return &widget;
    }

    template<std::invocable<IWidget&> Func>
    void Scene::ForEachChildWidget( NodeID a_NodeID, Func&& a_Func )
    {
        LayoutNode* node = m_Context.Nodes.Get( a_NodeID );
        if ( !node ) return;

        node->ForEachChild( [&]( LayoutNode& childNode )
        {
            if ( childNode.Widget ) a_Func( *childNode.Widget );
        } );
    }

    template<std::invocable<const IWidget&> Func>
    void Scene::ForEachChildWidget( NodeID a_NodeID, Func&& a_Func ) const
    {
        const LayoutNode* node = m_Context.Nodes.Get( a_NodeID );
        if ( !node ) return;

        node->ForEachChild( [&]( const LayoutNode& childNode )
        {
            if ( childNode.Widget ) a_Func( *childNode.Widget );
        } );
    }

} // namespace RatUI

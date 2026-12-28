#pragma once
#include "../Animation/Animation.h"
#include "../Layout/Layout.h"
#include "../Renderer/RenderTransform.h"
#include "../Renderer/DrawList.h"
#include "Theme.h"

namespace RatUI
{
    struct FocusEvent 
    {
        // TODO: Add more stuff here
        // TODO: Should this be in a different file?
    };

    struct PaintEvent
    {
        DrawList& Drawer; ///< The draw list to which the widget should add its rendering commands.
    };

    struct UpdateEvent
    {
        f32 DeltaSeconds{}; ///< Since the last Scene::Tick.
        f64 Time{};         ///< The scene's clock: the sum of every Tick's delta.
    };

    /**
     * @brief WidgetMixinBase is a base class for all widget mixins. 
     * Mixins are a way to compose additional functionality into widgets, 
     * allowing you to pick and choose which features you want for each widget without needing a complex inheritance hierarchy.
     * The hooks reach the mixins IWidget is made of (DefaultWidgetMixins), not one added to a widget of your own.
     */
    struct WidgetMixinBase
    {
        /** 
         * @brief Determines whether this widget can be painted based on the given layout node. 
         * @param a_Node The layout node associated with the widget being painted.
         * @return true if the widget should be painted, false otherwise.
         */
        bool CanPaint( LayoutNode& ) const { return true; }

        /** 
         * @brief Called before 'OnPaint' is called on the widget, allowing the mixin to modify the draw list or perform other actions. 
         * @param a_DrawList The draw list that will be used for rendering the widget. Mixins can push transforms, set styles, etc. on this draw list.
         * @param a_Node The layout node associated with the widget being painted, providing access to layout information and properties.
         */
        void PrePaint( const PaintEvent&, LayoutNode& ) {}

        /** 
         * @brief Called after 'OnPaint' is called on the widget, allowing the mixin to clean up any state or perform additional drawing. 
         * @param a_DrawList The draw list that was used for rendering the widget. Mixins can use this to pop transforms, draw debug information, etc.
         * @param a_Node The layout node associated with the widget being painted, providing access to layout information and properties.
         */
        void PostPaint( const PaintEvent&, LayoutNode& ) {}

        /**
         * @brief Whether this mixin has something to advance each Scene::Tick (e.g. a playing animation).
         * The widget is updated while any of its mixins does (see IWidget::WantsUpdate). A mixin whose answer turns true
         * calls RequestUpdates.
         */
        bool WantsUpdate() const { return false; }

        /**
         * @brief Called each Scene::Tick while the widget is updated, hidden or not, before its OnUpdate.
         * @param a_Node The widget's layout node. Valid on entry: don't keep it across something that may create or destroy widgets.
         */
        void Update( const UpdateEvent&, LayoutNode& ) {}

    protected:
        /** @brief Lists the mixin's widget for updates. A mixin calls RequestUpdates( *this ) when its WantsUpdate() turns true. */
        template<std::derived_from<WidgetMixinBase> Mixin>
        static void RequestUpdates( Mixin& a_Mixin ); // Defined in IWidget.h.
    };

    /**
     * @brief WidgetMixins is a variadic template that allows for composing multiple mixin classes into a single widget class.
     */
    template<std::derived_from<WidgetMixinBase>... Mixins>
    class WidgetMixins : public Mixins...
    {
    public:
        template<std::derived_from<WidgetMixinBase> MixinType>
        static inline constexpr bool HasMixin = ( std::derived_from<MixinType, Mixins> || ... );

        bool CanPaint( LayoutNode& node ) const
        {
            return ( ... && Mixins::CanPaint( node ) );
        }

        void PrePaint( const PaintEvent& a_Event, LayoutNode& a_Node )
        {
            ( Mixins::PrePaint( a_Event, a_Node ), ... );
        }

        void PostPaint( const PaintEvent& a_Event, LayoutNode& a_Node )
        {
            ( Mixins::PostPaint( a_Event, a_Node ), ... );
        }

        bool WantsUpdate() const
        {
            return ( ... || Mixins::WantsUpdate() );
        }

        void Update( const UpdateEvent& a_Event, LayoutNode& a_Node )
        {
            ( Mixins::Update( a_Event, a_Node ), ... );
        }
    };

    /**
     * @brief Adds support for applying a render transform to a widget.
     * It automatically pushes the appropriate transformation matrix to the draw list before painting and pops it afterward, 
     * ensuring that the transform is applied correctly to all drawing operations performed by the widget and its children.
     */
    struct RenderTransformMixin : WidgetMixinBase
    {
        RenderTransform Transform{};

        void PrePaint( const PaintEvent& a_Event, LayoutNode& a_Node )
        {
            if ( !Transform.IsIdentity() )
            {
                a_Event.Drawer.PushTransform( Transform.ToMatrix( a_Node.Layout.SceneRect ) );
                m_Pushed++;
            }  
        }

        void PostPaint( const PaintEvent& a_Event, LayoutNode& a_Node )
        {
            if ( m_Pushed > 0 )
            {
                a_Event.Drawer.PopTransform();
                m_Pushed--;
                RATUI_USER_ASSERT( m_Pushed >= 0, "Mismatched Push/PopTransform calls in RenderTransformMixin." );
            }
        }

    private:
        i32 m_Pushed{ 0 };
    };

    /**
     * @brief Adds animation clips to a widget. The widget is updated while a clip is playing, so clips advance on
     * every Scene::Tick whether the widget is hidden or not, except those with AnimationClip::PauseWhileHidden.
     */
    struct AnimationMixin : WidgetMixinBase
    {
        /**
         * @brief Adds a clip under a_ID, replacing any clip already there.
         * May be called at any time, including from a clip's callback or a track's setter; a clip added from this
         * widget's own clips first advances on the next Tick. But don't replace a clip from its own setter, or from a
         * callback that setter sets off (e.g. by stopping the clip).
         * @return The clip, valid until it is removed; replacing it keeps its address.
         */
        AnimationClip& AddAnimation( StringID a_ID, AnimationClip a_Clip )
        {
            m_Animations.AddClip( a_ID, std::move( a_Clip ) );
            return *m_Animations.TryGetClip( a_ID );
        }

        /** @brief The clip added under a_ID, or null. Valid until the clip is removed; replacing it keeps its address. */
        AnimationClip* FindAnimation( StringID a_ID ) { return m_Animations.TryGetClip( a_ID ); }

        /** @brief Removes the clip added under a_ID. Not from a clip's callback: stop the clip there instead. */
        void RemoveAnimation( StringID a_ID ) { m_Animations.RemoveClip( a_ID ); }

        /**
         * @brief Plays the clip from its start. Does nothing if it is already playing.
         * Played from the callback of another of this widget's clips, it first advances on the next Tick. On another
         * widget it may advance in the same Tick, if that widget is updated later.
         * @param a_RepeatCount How many times to play it. Used only in Repeat mode; 0 counts as 1.
         */
        void PlayAnimation( StringID a_ID, u32 a_RepeatCount = 1 )
        {
            RequestUpdates( *this ); // First: a clip's OnStart may destroy the widget.
            m_Animations.Play( a_ID, a_RepeatCount );
        }

        /**
         * @brief Plays the clip from its start, even if it is playing. Its OnComplete is not called for the run it cuts short.
         * @param a_RepeatCount As in PlayAnimation.
         */
        void RestartAnimation( StringID a_ID, u32 a_RepeatCount = 1 )
        {
            RequestUpdates( *this );
            m_Animations.Restart( a_ID, a_RepeatCount );
        }

        void PauseAnimation( StringID a_ID ) { m_Animations.Pause( a_ID ); }

        void ResumeAnimation( StringID a_ID )
        {
            RequestUpdates( *this );
            m_Animations.Resume( a_ID );
        }

        /** @brief Jumps the clip to its end, calling its OnComplete. */
        void StopAnimation( StringID a_ID ) { m_Animations.Stop( a_ID ); }

        bool WantsUpdate() const { return m_Animations.IsPlaying(); }

        void Update( const UpdateEvent& a_Event, LayoutNode& a_Node )
        {
            const bool hidden = !a_Node.IsVisibleInTree();
            m_Animations.Tick( a_Event.DeltaSeconds, hidden );
        }

    private:
        AnimationPlayer m_Animations;
    };

    struct ThemeMixin : WidgetMixinBase
    {
        ThemeHandle Theme;
    };

    /**
     * @brief A mixin that adds debug drawing capabilities to a widget. 
     * When enabled, it draws the widget's bounds and center point, which can be useful for visualizing layout and debugging rendering issues. 
     * The debug drawing is only performed if the draw list has debug mode enabled.
     */
	struct DebugMixin : WidgetMixinBase
    {
        String DebugName; ///< An optional name for the widget that can be displayed in debug mode to help identify it.

		void PrePaint( const PaintEvent& a_Event, LayoutNode& a_Node )
		{
			if ( !a_Event.Drawer.IsDebugEnabled() )
				return;

			a_Event.Drawer.AddRect( a_Node.Layout.SceneRect,
			{
				.FillColor = FromColorF32( 1.0f, 0.0f, 0.0f, 0.25f )
			} );
		}

        void PostPaint( const PaintEvent& a_Event, LayoutNode& a_Node )
        {
            if ( !a_Event.Drawer.IsDebugEnabled() )
                return;

			constexpr Color c_FlowBoundsColor = Colors::Red;
			constexpr Color c_AnchorBoundsColor = Colors::Blue;
			constexpr Color c_CenterColor = Colors::Green;


            if ( a_Node.Style.PositionMode == EPositioning::Anchored )
            {
                // Draw bounds
                a_Event.Drawer.AddRect( a_Node.Layout.SceneRect,
                {
					.BorderColor = Colors::Orange,
                    .BorderThickness = 1_u
                } );

				// Draw pivot point
				Vec2<Unit> pivotPoint = a_Node.Layout.SceneRect.TopLeft();
				pivotPoint[0] += a_Node.Layout.SceneRect.Width() * a_Node.Style.PositionAnchor.Pivot[0];
				pivotPoint[1] += a_Node.Layout.SceneRect.Height() * a_Node.Style.PositionAnchor.Pivot[1];
                a_Event.Drawer.AddCircle( pivotPoint, 4_u,
                {
					.FillColor = Colors::Orange
                } );
            }
            else
            {
                // Draw bounds
                a_Event.Drawer.AddRect( a_Node.Layout.SceneRect,
                {
                    .BorderColor = Colors::Red,
                    .BorderThickness = 1_u
                } );
            }

            // Draw center point
            a_Event.Drawer.AddCircle( a_Node.Layout.SceneRect.Center(), 4_u,
            {
                .FillColor = c_CenterColor
            } );
        }
    };

    /**
     * @brief DefaultWidgetMixins is a convenient alias for a common set of mixins that are applied to all widgets.
     * IWidget inherits from this type.
     */
    using DefaultWidgetMixins = WidgetMixins<
        RenderTransformMixin, 
        AnimationMixin,
        ThemeMixin
        #if RATUI_DEBUG
        , DebugMixin
        #endif
    >;

} // namespace RatUI
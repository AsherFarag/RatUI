#include <RatUI/Layout/LayoutEngine.h>
#include <RatUI/Widget/IWidget.h>

namespace RatUI
{
namespace
{
    struct GridDimensions
    {
        u32 Columns;
        u32 Rows;
    };

    /** @brief a_Size within the child's SizeConstraints. Arrange re-applies them to every size it works out itself. */
    static Vec2<Unit> ClampToConstraints( const LayoutNode& a_Child, Vec2<Unit> a_Size )
    {
        const Constraints& c = a_Child.Style.SizeConstraints;
        return { std::clamp( a_Size[0], c.Min[0], c.Max[0] ), std::clamp( a_Size[1], c.Min[1], c.Max[1] ) };
    }

    /**
     * @brief Resolves the final arranged size of a child on both axes,
     * substituting Percent-based sizes from the known inner container size.
     */
    static Vec2<Unit> ResolveChildArrangeSize( const LayoutNode& a_Child, Vec2<Unit> a_InnerSize )
    {
        const LayoutStyle& s = a_Child.Style;
        Vec2<Unit> size = a_Child.Layout.DesiredSize;

        if ( s.WidthMode  == ESizing::Percent ) size[0] = s.PercentWidth  * a_InnerSize[0];
        if ( s.HeightMode == ESizing::Percent ) size[1] = s.PercentHeight * a_InnerSize[1];

        return ClampToConstraints( a_Child, size );
    }

    /**
     * @brief The size an anchored child is measured against: the parent's padded
     * inner size, less the child's own margin (which insets its anchor container).
     */
    static Vec2<Unit> AnchoredAvailableSize( const LayoutNode& a_Child, Vec2<Unit> a_InnerSize )
    {
        return {
            std::max( 0_u, a_InnerSize[0] - a_Child.Style.Margin.Horizontal() ),
            std::max( 0_u, a_InnerSize[1] - a_Child.Style.Margin.Vertical() )
        };
    }

    /** @brief Measures @p a_Child with the safe area its parent passes down: what reached the parent, less what the parent cleared. */
    static Vec2<Unit> MeasureChild( const LayoutNode& a_Parent, LayoutNode& a_Child, Vec2<Unit> a_AvailableSize, LayoutContext& a_Ctx )
    {
        const Edges saved = a_Ctx.RemainingSafeArea;
        a_Ctx.RemainingSafeArea = a_Parent.Layout.LastSafeArea - SafeAreaInsets( a_Parent );

        const Vec2<Unit> desired = MeasureLayoutNode( a_Child, a_AvailableSize, a_Ctx );
        a_Ctx.RemainingSafeArea = saved;
        return desired;
    }

    /**
     * @brief Resolves the grid column/row counts from the layout style and
     * the number of flow children.  At least one of GridColumns / GridRows
     * must be non-zero.  The other dimension is auto-calculated.  If both
     * are set but their product is smaller than a_NumFlowChildren, the
     * primary dimension (whichever was explicitly set) is kept fixed and
     * the other is expanded to fit.
     */
    static GridDimensions ResolveGridDimensions( const LayoutStyle& a_Style, u32 a_NumFlowChildren )
    {
        RATUI_USER_ASSERT( a_Style.GridColumns != 0 || a_Style.GridRows != 0,
                           "Grid layout requires at least one of GridColumns or GridRows to be set" );

        const auto CeilDiv = []( u32 a_Numerator, u32 a_Denominator ) -> u32
        {
            RATUI_USER_ASSERT( a_Denominator != 0, "Grid layout dimension cannot divide by zero" );
            return ( a_Numerator + a_Denominator - 1 ) / a_Denominator;
        };

        u32 cols = a_Style.GridColumns;
        u32 rows = a_Style.GridRows;

        if ( a_NumFlowChildren == 0 )
        {
            if ( cols == 0 ) cols = 1;
            if ( rows == 0 ) rows = 1;
            return { cols, rows };
        }

        if ( cols == 0 ) cols = std::max( 1u, CeilDiv( a_NumFlowChildren, rows ) );
        if ( rows == 0 ) rows = std::max( 1u, CeilDiv( a_NumFlowChildren, cols ) );

        // If both were explicitly set but don't fit all children, expand
        // whichever dimension was auto-resolved.
        if ( cols * rows < a_NumFlowChildren )
        {
            if ( a_Style.GridColumns != 0 ) rows = CeilDiv( a_NumFlowChildren, cols );
            else                            cols = CeilDiv( a_NumFlowChildren, rows );
        }

        return { std::max( 1u, cols ), std::max( 1u, rows ) };
    }

    // =========================================================================
    // Visibility
    // =========================================================================

    static EVisibility ResolveNodeVisibility( LayoutNode& a_Node )
    {
        a_Node.ResolveVisibility();
        return a_Node.Layout.Visibility;
    }

} // namespace

    // =========================================================================
    // Measure
    // =========================================================================

    Vec2<Unit> MeasureLayoutNode( LayoutNode& a_Node, Vec2<Unit> a_AvailableSize, LayoutContext& a_Ctx )
    {
        if ( !a_Node.Layout.IsDirty && 
             !a_Node.Layout.IsDescendantDirty && 
             a_Node.Layout.LastAvailableSize == a_AvailableSize &&
             a_Node.Layout.LastSafeArea == a_Ctx.RemainingSafeArea )
        {
            return a_Node.Layout.DesiredSize; // Unchanged, skip entirely
        }

        // The node clears the safe area that reached it on the edges it opts into (SafeAreaInsets); MeasureChild passes the rest down.
        a_Node.Layout.LastSafeArea = a_Ctx.RemainingSafeArea;

        ResolveNodeVisibility( a_Node );

        if ( !Visibility::AffectsLayout( a_Node.Layout.Visibility ) )
        {
            // Settled until it is shown again (which marks it dirty). Its subtree keeps its own dirty flags for then,
            // but takes its visibility now, so nothing below reads as drawn or hit-testable.
            a_Node.ForEachDescendant( []( LayoutNode& a_Child ) { a_Child.ResolveVisibility(); } );
            a_Node.Layout.DesiredSize       = { 0_u, 0_u };
            a_Node.Layout.LastAvailableSize = a_AvailableSize;
            a_Node.Layout.IsDirty           = false;
            a_Node.Layout.IsDescendantDirty = false;
            return { 0_u, 0_u };
        }

        const LayoutStyle& s = a_Node.Style;
        Vec2<Unit> desired{ 0_u, 0_u };

        // - Step 1:
        // Resolve the desired size of the node itself, based on its sizing mode and available size.
        // If it is sized to content, measure the content size of the node's widget (if any) and use that as the desired size.
        // For example, if the widget is a text label, the content size would be the size of the text. 

             if ( s.WidthMode == ESizing::Fixed )    desired[0] = s.FixedWidth;
        else if ( s.WidthMode == ESizing::Percent )  desired[0] = s.PercentWidth * a_AvailableSize[0];

             if ( s.HeightMode == ESizing::Fixed )   desired[1] = s.FixedHeight;
        else if ( s.HeightMode == ESizing::Percent ) desired[1] = s.PercentHeight * a_AvailableSize[1];

        const Edges      contentPadding = ContentPadding( a_Node );
        const Vec2<Unit> childAvailSize{
            ( s.WidthMode == ESizing::Fixed || s.WidthMode == ESizing::Percent )
                ? std::max( 0_u, desired[0] - contentPadding.Horizontal() )
                : std::max( 0_u, a_AvailableSize[0] - contentPadding.Horizontal() ),
            ( s.HeightMode == ESizing::Fixed || s.HeightMode == ESizing::Percent )
                ? std::max( 0_u, desired[1] - contentPadding.Vertical() )
                : std::max( 0_u, a_AvailableSize[1] - contentPadding.Vertical() )
        };

        Vec2<Unit> contentSize{ 0_u, 0_u };
        if ( a_Node.Widget )
			contentSize = a_Node.Widget->OnMeasureContent( a_Node, childAvailSize, a_Ctx );

        if ( s.WidthMode == ESizing::Flex  || s.WidthMode == ESizing::Content )  desired[0] = contentSize[0];
        if ( s.HeightMode == ESizing::Flex || s.HeightMode == ESizing::Content ) desired[1] = contentSize[1];

        // - Step 2:
        // Resolve the desired size of the node's children, based on the layout type and available size.

        const Vec2<Unit> padding = contentPadding.Total();
        u32              numFlow = 0;

        const auto computeChildDesired = +[]( const LayoutNode& child ) -> Vec2<Unit>
        {
            return Vec2<Unit>{
                child.Style.WidthMode  == ESizing::Percent ? 0_u : child.Layout.DesiredSize[0] + child.Style.Margin.Horizontal(),
                child.Style.HeightMode == ESizing::Percent ? 0_u : child.Layout.DesiredSize[1] + child.Style.Margin.Vertical()
            };
        };

        if ( s.LayoutType == ELayoutType::Horizontal || s.LayoutType == ELayoutType::Vertical )
        {
            const auto accumulateChild = [&]( const LayoutNode& child )
            {
                const Vec2<Unit> childDesired = computeChildDesired( child );
            
                switch ( s.LayoutType )
                {
                    case ELayoutType::Horizontal:
                        contentSize[0] += childDesired[0] + s.Spacing;
                        contentSize[1]  = std::max( contentSize[1], childDesired[1] );
                        break;
                
                    case ELayoutType::Vertical:
                        contentSize[0]  = std::max( contentSize[0], childDesired[0] );
                        contentSize[1] += childDesired[1] + s.Spacing;
                        break;
            
                    default:
                        RATUI_UNREACHABLE( "Measured node has had its LayoutType changed whilst measuring." );
                }
            };

            const bool isHz = s.LayoutType == ELayoutType::Horizontal;

            // Pass 1: 
            // Measure non-flex-main children at the full available size, and
            // accumulate totals for flex-main children, mirrors ArrangeLinear's first
            // pass, so flex-main children are measured against their true share of
            // space rather than the container's full inner size.
            Unit totalFixed = 0_u;
            Unit flexMarginSpace = 0_u;
            f32  totalPercent = 0.f;
            f32  totalGrow = 0.f;

            ScopedMark        flexMark( a_Ctx.Allocator );
            Span<LayoutNode*> flexMainChildren = a_Ctx.Allocator.Allocate<LayoutNode*>( a_Node.ChildCount() );
            u32               flexMainCount = 0;

            a_Node.ForEachChild( [&]( LayoutNode& child )
            {
                ResolveNodeVisibility( child );
                if ( !Visibility::AffectsLayout( child.Layout.Visibility ) ) return;

                if ( child.Style.PositionMode == EPositioning::Anchored )
                {
                    MeasureChild( a_Node, child, AnchoredAvailableSize( child, childAvailSize ), a_Ctx );
                    return;
                }

                numFlow++;

                const bool isFlexMain    = isHz ? ( child.Style.WidthMode == ESizing::Flex ) : ( child.Style.HeightMode == ESizing::Flex );
                const bool isPercentMain = isHz ? ( child.Style.WidthMode == ESizing::Percent ) : ( child.Style.HeightMode == ESizing::Percent );
                const Unit marginMain    = isHz ? child.Style.Margin.Horizontal() : child.Style.Margin.Vertical();

                if ( isFlexMain )
                {
					flexMainChildren[flexMainCount++] = &child;
                    if ( !isPercentMain ) 
                        flexMarginSpace += marginMain;

                    totalGrow += child.Style.FlexGrow > 0.f ? child.Style.FlexGrow : 1.f;
                    return; // measured in pass 2, once its share of space is known
                }

                MeasureChild( a_Node, child, childAvailSize, a_Ctx );

                // A percent child's size waits for the container's; its margin doesn't.
                totalFixed += marginMain;
                if ( isPercentMain )
                    totalPercent += isHz ? child.Style.PercentWidth : child.Style.PercentHeight;
                else
                    totalFixed += isHz ? child.Layout.DesiredSize[0] : child.Layout.DesiredSize[1];

                // A sized child with FlexGrow takes a share of the leftover as well.
                if ( child.Style.FlexGrow > 0.f )
                    totalGrow += child.Style.FlexGrow;

                accumulateChild( child );
            } );

            const Unit innerMain     = isHz ? childAvailSize[0] : childAvailSize[1];
            const Unit availableMain = innerMain - s.Spacing * static_cast<f32>( numFlow > 0 ? numFlow - 1 : 0 );
            const Unit leftover      = std::max( 0_u, availableMain - totalFixed - flexMarginSpace - innerMain * totalPercent );

            // Pass 2: 
            // Measure flex-main children with their true distributed share.
			for ( u32 i = 0; i < flexMainCount; ++i )
            {
                LayoutNode& child = *flexMainChildren[i];

                const f32          growWeight = child.Style.FlexGrow > 0.f ? child.Style.FlexGrow : 1.f;
                const Unit         share = totalGrow > 0.f ? leftover * ( growWeight / totalGrow ) : 0_u;
                const Constraints& c = child.Style.SizeConstraints;

                Vec2<Unit> flexAvail = childAvailSize;
                if ( isHz ) flexAvail[0] = std::clamp( share, c.Min[0], c.Max[0] );
                else        flexAvail[1] = std::clamp( share, c.Min[1], c.Max[1] );

                MeasureChild( a_Node, child, flexAvail, a_Ctx );
                accumulateChild( child );
            }

			// Cache the totals for ArrangeLinear to use.
            a_Node.Layout.CachedLinear = { 
                .TotalFixed = totalFixed, 
                .FlexMarginSpace = flexMarginSpace,
                .TotalPercent = totalPercent, 
                .TotalGrow = totalGrow, 
                .NumFlow = numFlow 
            };
        }
        else // Overlay, Grid - no main-axis space-sharing between siblings
        {
            ScopedMark       gridSizesMark( a_Ctx.Allocator );
            Span<Vec2<Unit>> gridChildSizes = {};
            u32              gridChildCount = 0;

            if ( s.LayoutType == ELayoutType::Grid )
            {
                gridChildSizes = a_Ctx.Allocator.Allocate<Vec2<Unit>>( a_Node.ChildCount() );
            }

            const auto accumulateChild = [&]( const LayoutNode& child )
            {
                const Vec2<Unit> childDesired = computeChildDesired( child );
            
                switch ( s.LayoutType )
                {
                    case ELayoutType::Overlay:
                        contentSize[0] = std::max( contentSize[0], childDesired[0] );
                        contentSize[1] = std::max( contentSize[1], childDesired[1] );
                        break;
                
                    case ELayoutType::Grid:
                        gridChildSizes[gridChildCount++] = childDesired;
                        break;

                    default:
                        RATUI_UNREACHABLE( "Measured node has had its LayoutType changed whilst measuring." );
                }
            };

            a_Node.ForEachChild( [&]( LayoutNode& child )
            {
                ResolveNodeVisibility( child );
                if ( !Visibility::AffectsLayout( child.Layout.Visibility ) ) 
                {
                    return;
                }

                if ( child.Style.PositionMode == EPositioning::Anchored )
                {
                    MeasureChild( a_Node, child, AnchoredAvailableSize( child, childAvailSize ), a_Ctx );
                    return;
                }

                numFlow++;
                MeasureChild( a_Node, child, childAvailSize, a_Ctx );
                accumulateChild( child );
            } );

            // Grid: sum per-track maximums to get the grid's intrinsic size.
            if ( s.LayoutType == ELayoutType::Grid && gridChildCount > 0 )
            {
                const GridDimensions dims = ResolveGridDimensions( s, gridChildCount );

                ScopedMark trackMark( a_Ctx.Allocator );
                Span<Unit> colWidths = a_Ctx.Allocator.Allocate<Unit>( dims.Columns );
                Span<Unit> rowHeights = a_Ctx.Allocator.Allocate<Unit>( dims.Rows );
		    	std::fill( Begin( colWidths ), End( colWidths ), 0_u );
		    	std::fill( Begin( rowHeights ), End( rowHeights ), 0_u );

                for ( u32 i = 0; i < gridChildCount; ++i )
                {
                    const u32 row = i / dims.Columns, col = i % dims.Columns;
                    if ( row >= dims.Rows ) 
                        break;

                    colWidths[col]  = std::max( colWidths[col], gridChildSizes[i][0] );
                    rowHeights[row] = std::max( rowHeights[row], gridChildSizes[i][1] );
                }

                Unit gridW = 0_u;
                for ( Unit w : colWidths  ) 
                    gridW += w;

                Unit gridH = 0_u;
                for ( Unit h : rowHeights ) 
                    gridH += h;

                if ( dims.Columns > 1 ) gridW += s.Spacing * static_cast<f32>( dims.Columns - 1 );
                if ( dims.Rows    > 1 ) gridH += s.Spacing * static_cast<f32>( dims.Rows    - 1 );

                contentSize[0] = std::max( contentSize[0], gridW );
                contentSize[1] = std::max( contentSize[1], gridH );
            }
        }

        // Remove the trailing spacing that was added after the last child.
        if ( numFlow > 0 )
        {
                 if ( s.LayoutType == ELayoutType::Horizontal ) contentSize[0] = std::max( 0_u, contentSize[0] - s.Spacing );
            else if ( s.LayoutType == ELayoutType::Vertical   ) contentSize[1] = std::max( 0_u, contentSize[1] - s.Spacing );
        }

        contentSize = contentSize + padding;

        // Anchored nodes sit outside flow layout, so there is no space for Flex to share - treat it as Content.
        const bool isAnchored = s.PositionMode == EPositioning::Anchored;
        if ( s.WidthMode  == ESizing::Content || ( isAnchored && s.WidthMode  == ESizing::Flex ) ) desired[0] = contentSize[0];
        if ( s.HeightMode == ESizing::Content || ( isAnchored && s.HeightMode == ESizing::Flex ) ) desired[1] = contentSize[1];

        // - Step 3:
        // Clamp the desired size to the node's size constraints, and store the final desired size in the layout node.

        desired[0] = std::clamp( desired[0], s.SizeConstraints.Min[0], s.SizeConstraints.Max[0] );
        desired[1] = std::clamp( desired[1], s.SizeConstraints.Min[1], s.SizeConstraints.Max[1] );

        a_Node.Layout.DesiredSize = desired;
        a_Node.Layout.LastAvailableSize = a_AvailableSize;

        // TODO: Since we mark the node as clean here, we can't check if a node is dirty during the arrange phase.
		// I might need to make the arrange phase clean the node instead of the measure phase idk
        a_Node.Layout.IsDirty = false;
        a_Node.Layout.IsDescendantDirty = false;

        return desired;
    }

    // =========================================================================
    // Alignment helpers
    // =========================================================================

namespace
{

    static EAlign ResolveAlign( const LayoutNode& a_Child, const LayoutNode& a_Parent )
    {
        return a_Child.Style.SelfAlign != EAlign::Inherit
            ? a_Child.Style.SelfAlign
            : a_Parent.Style.ChildAlign;
    }

    static Rect<Unit> AlignRect( Vec2<Unit> a_ContentSize, Rect<Unit> a_Container, EAlign a_Align )
    {
        Vec2<Unit> offset{ 0_u, 0_u };

             if ( HasFlag( a_Align, EAlign::HCenter ) ) offset[0] = ( a_Container.Size[0] - a_ContentSize[0] ) / 2.f;
        else if ( HasFlag( a_Align, EAlign::Right   ) ) offset[0] =   a_Container.Size[0] - a_ContentSize[0];

             if ( HasFlag( a_Align, EAlign::VCenter ) ) offset[1] = ( a_Container.Size[1] - a_ContentSize[1] ) / 2.f;
        else if ( HasFlag( a_Align, EAlign::Bottom  ) ) offset[1] =   a_Container.Size[1] - a_ContentSize[1];

        return { .Origin = a_Container.Origin + offset, .Size = a_ContentSize };
    }

    static Unit AlignCrossAxis( Unit a_ChildSize, Unit a_ParentPos, Unit a_ParentSize,
                                EAlign a_Align, bool a_IsMainAxisHorizontal )
    {
        const bool center = a_IsMainAxisHorizontal
            ? HasFlag( a_Align, EAlign::VCenter )
            : HasFlag( a_Align, EAlign::HCenter );

        const bool end = a_IsMainAxisHorizontal
            ? HasFlag( a_Align, EAlign::Bottom )
            : HasFlag( a_Align, EAlign::Right  );

        if ( center ) return a_ParentPos + ( a_ParentSize - a_ChildSize ) * 0.5f;
        if ( end    ) return a_ParentPos +   a_ParentSize - a_ChildSize;
        return a_ParentPos;
    }

    // =========================================================================
    // Arrange
    // =========================================================================

    static bool ArrangeAnchored( LayoutNode& a_Node, Rect<Unit> a_Container, LayoutContext& a_Ctx )
    {
        const LayoutStyle& s      = a_Node.Style;
        const Anchor&      anchor = s.PositionAnchor;

        // The node's margin insets the space its anchors are resolved against.
        const Rect<Unit> container{
            .Origin = a_Container.Origin + Vec2<Unit>{ s.Margin.L, s.Margin.T },
            .Size   = AnchoredAvailableSize( a_Node, a_Container.Size )
        };

        Vec2<Unit> origin{ 0_u, 0_u };
        Vec2<Unit> size = ResolveChildArrangeSize( a_Node, container.Size );

        for ( u32 axis = 0; axis < 2; ++axis )
        {
            const Unit minEdge = container.Origin[axis] + ( container.Size[axis] * anchor.Min[axis] );

            if ( anchor.Min[axis] != anchor.Max[axis] ) // Stretch
            {
                const Unit start = minEdge + anchor.Offset[axis];
                const Unit end   = container.Origin[axis] + ( container.Size[axis] * anchor.Max[axis] ) - anchor.Offset[axis];
                const Unit span  = std::max( 0_u, end - start );

                // Constraints still apply. A node clamped smaller than the span is placed within it by its pivot;
                // one forced larger (by Min) starts at the span's start and overflows past its end.
                size[axis]   = std::clamp( span, s.SizeConstraints.Min[axis], s.SizeConstraints.Max[axis] );
                origin[axis] = start + std::max( 0_u, span - size[axis] ) * anchor.Pivot[axis];
            }
            else
            {
                origin[axis] = minEdge - ( size[axis] * anchor.Pivot[axis] ) + anchor.Offset[axis];
            }
        }

        return ArrangeLayoutNode( a_Node, Rect<Unit>{ origin, size }, a_Ctx );
    }

    static bool ArrangeOverlay( LayoutNode& a_Node, Rect<Unit> a_Inner, LayoutContext& a_Ctx )
    {
        bool reflowed = false;
        a_Node.ForEachChild( [&]( LayoutNode& child )
        {
            ResolveNodeVisibility( child );

            if ( !Visibility::AffectsLayout( child.Layout.Visibility ) )
                return;

            if ( child.Style.PositionMode == EPositioning::Anchored )
            {
                reflowed |= ArrangeAnchored( child, a_Inner, a_Ctx );
                return;
            }

            Vec2<Unit> childSize = ResolveChildArrangeSize( child, a_Inner.Size );

            if (child.Style.WidthMode == ESizing::Flex) childSize[0] = std::max( 0_u, a_Inner.Size[0] - child.Style.Margin.Horizontal() );
            if (child.Style.HeightMode == ESizing::Flex) childSize[1] = std::max( 0_u, a_Inner.Size[1] - child.Style.Margin.Vertical() );
            childSize = ClampToConstraints( child, childSize );

            // Align within the margin-inset container space
            const Rect<Unit> marginInnerRect{
                .Origin = { a_Inner.Origin[0] + child.Style.Margin.L, a_Inner.Origin[1] + child.Style.Margin.T },
                .Size   = { std::max( 0_u, a_Inner.Size[0] - child.Style.Margin.Horizontal() ),
                            std::max( 0_u, a_Inner.Size[1] - child.Style.Margin.Vertical() ) }
            };

            Rect<Unit> childRect = AlignRect( childSize, marginInnerRect, ResolveAlign( child, a_Node ) );
            reflowed |= ArrangeLayoutNode( child, childRect, a_Ctx );
        });
		return reflowed;
    }

    static bool ArrangeLinear( LayoutNode& a_Node, Rect<Unit> a_Inner, LayoutContext& a_Ctx )
    {
        const LayoutStyle&     s    = a_Node.Style;
        const bool             isHz = s.LayoutType == ELayoutType::Horizontal;
		const LinearAggregate& cached = a_Node.Layout.CachedLinear;

        const Unit innerMain = isHz ? a_Inner.Size[0] : a_Inner.Size[1];
        const Unit available = innerMain - s.Spacing * static_cast<f32>( cached.NumFlow > 0 ? cached.NumFlow - 1 : 0 );
        const Unit leftover  = std::max( 0_u, available - cached.TotalFixed - cached.FlexMarginSpace - innerMain * cached.TotalPercent );
        Unit cursor = isHz ? a_Inner.Origin[0] : a_Inner.Origin[1];

        // ---- Second pass: place each child ----

        bool reflowed = false;
        a_Node.ForEachChild( [&]( LayoutNode& child )
        {
            ResolveNodeVisibility( child );

            if ( !Visibility::AffectsLayout( child.Layout.Visibility ) )
                return;

            if ( child.Style.PositionMode == EPositioning::Anchored )
            {
                reflowed |= ArrangeAnchored( child, a_Inner, a_Ctx );
                return;
            }

            Vec2<Unit> childSize = ResolveChildArrangeSize( child, a_Inner.Size );

            const bool isFlexMain = ( isHz  && child.Style.WidthMode  == ESizing::Flex )
                                 || ( !isHz && child.Style.HeightMode  == ESizing::Flex );

            f32 growWeight = child.Style.FlexGrow > 0.f ? child.Style.FlexGrow : ( isFlexMain ? 1.f : 0.f );

            if ( growWeight > 0.f && cached.TotalGrow > 0.f )
            {
                const Constraints& c    = child.Style.SizeConstraints;
                const Unit         share = leftover * ( growWeight / cached.TotalGrow );

                if ( isHz )
                    childSize[0] = std::clamp( isFlexMain ? share : childSize[0] + share, c.Min[0], c.Max[0] );
                else
                    childSize[1] = std::clamp( isFlexMain ? share : childSize[1] + share, c.Min[1], c.Max[1] );
            }

            const EAlign align = ResolveAlign( child, a_Node );

            // Cross-axis flex/stretch fills the full cross-axis extent, within the child's SizeConstraints.
            const Constraints& crossConstraints = child.Style.SizeConstraints;
            if (isHz && (HasFlag( align, EAlign::VStretch ) || child.Style.HeightMode == ESizing::Flex))
                childSize[1] = std::clamp( std::max( 0_u, a_Inner.Size[1] - child.Style.Margin.Vertical() ), crossConstraints.Min[1], crossConstraints.Max[1] );
            if (!isHz && (HasFlag( align, EAlign::HStretch ) || child.Style.WidthMode == ESizing::Flex))
                childSize[0] = std::clamp( std::max( 0_u, a_Inner.Size[0] - child.Style.Margin.Horizontal() ), crossConstraints.Min[0], crossConstraints.Max[0] );

            // The child's slot is its size plus its margin; the margin then insets the slot, leaving the child its size.
            const Vec2<Unit> slotSize = childSize + child.Style.Margin.Total();
            Rect<Unit>       childRect{ .Size = slotSize };

            if ( isHz )
            {
                childRect.Origin[0] = cursor;
                childRect.Origin[1] = AlignCrossAxis( slotSize[1], a_Inner.Origin[1], a_Inner.Size[1], align, isHz );
            }
            else
            {
                childRect.Origin[0] = AlignCrossAxis( slotSize[0], a_Inner.Origin[0], a_Inner.Size[0], align, isHz );
                childRect.Origin[1] = cursor;
            }

            childRect = child.Style.Margin.Apply( childRect );

            const Unit advance = isHz
                ? childSize[0] + child.Style.Margin.Horizontal()
                : childSize[1] + child.Style.Margin.Vertical();

            cursor += advance + s.Spacing;

            reflowed |= ArrangeLayoutNode( child, childRect, a_Ctx );
        });
		return reflowed;
    }

    static bool ArrangeGrid( LayoutNode& a_Node, Rect<Unit> a_Inner, LayoutContext& a_Ctx )
    {
        const LayoutStyle& s = a_Node.Style;
		BumpAllocator& alloc = a_Ctx.Allocator;

        // ---- Collect flow children ----

        ScopedMark        flowMark( alloc );
        Span<LayoutNode*> flowChildren = alloc.Allocate<LayoutNode*>( a_Node.ChildCount() );
        u32               flowCount = 0;

		bool reflowed = false;
        a_Node.ForEachChild( [&]( LayoutNode& child )
        {
            ResolveNodeVisibility( child );

            if ( !Visibility::AffectsLayout( child.Layout.Visibility ) )
                return;

            if ( child.Style.PositionMode == EPositioning::Anchored )
            {
                reflowed |= ArrangeAnchored( child, a_Inner, a_Ctx );
                return;
            }

            flowChildren[flowCount++] = &child;
        });

		if ( flowCount == 0 )
            return reflowed;

        const GridDimensions dims = ResolveGridDimensions( s, flowCount );

        // ---- Compute per-child arranged sizes ----

        // TODO: Replace with an arena allocator
        ScopedMark cellsMark( alloc );
        Span<Vec2<Unit>> childSizes = alloc.Allocate<Vec2<Unit>>( flowCount );
        Span<Unit>       colWidths  = alloc.Allocate<Unit>( dims.Columns );
        Span<Unit>       rowHeights = alloc.Allocate<Unit>( dims.Rows );
		std::fill( Begin( colWidths ), End( colWidths ), 0_u );
        std::fill( Begin( rowHeights ), End( rowHeights ), 0_u );

		for ( u32 i = 0; i < flowCount; ++i )
        {
            const LayoutNode& child = *flowChildren[i];
            const u32 row = i / dims.Columns;
            const u32 col = i % dims.Columns;

            if ( row >= dims.Rows )
                break;

            const Vec2<Unit> childSize = ResolveChildArrangeSize( child, a_Inner.Size );
            childSizes[i] = childSize;

            const Vec2<Unit> occupied{
                childSize[0] + child.Style.Margin.Horizontal(),
                childSize[1] + child.Style.Margin.Vertical()
            };

            colWidths[col]   = std::max( colWidths[col],   occupied[0] );
            rowHeights[row]  = std::max( rowHeights[row],  occupied[1] );
        }

        // If both dimensions are explicitly set, divide the inner rect evenly
        // across all tracks so children fill the container.
        if ( s.GridColumns > 0 && s.GridRows > 0 )
        {
            const Unit hGaps = s.Spacing * static_cast<f32>( dims.Columns > 1 ? dims.Columns - 1 : 0 );
            const Unit vGaps = s.Spacing * static_cast<f32>( dims.Rows    > 1 ? dims.Rows    - 1 : 0 );

            const Unit colW = std::max( 0_u, a_Inner.Size[0] - hGaps ) / static_cast<f32>( dims.Columns );
            const Unit rowH = std::max( 0_u, a_Inner.Size[1] - vGaps ) / static_cast<f32>( dims.Rows    );

            for ( Unit& w : colWidths  ) w = colW;
            for ( Unit& h : rowHeights ) h = rowH;
        }

        // ---- Build cumulative origin arrays ----

        ScopedMark originsMark( alloc );
        Span<Unit> colOrigins = alloc.Allocate<Unit>( dims.Columns );
        Span<Unit> rowOrigins = alloc.Allocate<Unit>( dims.Rows );
        colOrigins[0]         = a_Inner.Origin[0];
        rowOrigins[0]         = a_Inner.Origin[1];

        for ( u32 c = 1; c < dims.Columns; ++c ) 
            colOrigins[c] = colOrigins[c - 1] + colWidths[c - 1] + s.Spacing;
        for ( u32 r = 1; r < dims.Rows; ++r ) 
            rowOrigins[r] = rowOrigins[r - 1] + rowHeights[r - 1] + s.Spacing;

        // ---- Arrange each child within its cell ----

		for ( u32 i = 0; i < flowCount; ++i )
        {
            LayoutNode& child = *flowChildren[i];
            const u32 row = i / dims.Columns;
            const u32 col = i % dims.Columns;

            if ( row >= dims.Rows )
                break;

            const Rect<Unit> cellRect{
                .Origin = { colOrigins[col], rowOrigins[row] },
                .Size   = { colWidths[col],  rowHeights[row] }
            };

            Vec2<Unit>   childSize = childSizes[i];
            const EAlign align     = ResolveAlign( child, a_Node );

            // As in linear layouts, the margin sits around the child: stretching fills the cell less the margin.
            const Edges& margin = child.Style.Margin;
            if ( HasFlag( align, EAlign::HStretch ) || child.Style.WidthMode  == ESizing::Flex ) childSize[0] = std::max( 0_u, cellRect.Size[0] - margin.Horizontal() );
            if ( HasFlag( align, EAlign::VStretch ) || child.Style.HeightMode == ESizing::Flex ) childSize[1] = std::max( 0_u, cellRect.Size[1] - margin.Vertical() );
            childSize = ClampToConstraints( child, childSize );

            const Rect<Unit> childRect = margin.Apply( AlignRect( childSize + margin.Total(), cellRect, align ) );

            reflowed |= ArrangeLayoutNode( child, childRect, a_Ctx );
        }

		return reflowed;
    }

} // namespace

    bool ArrangeLayoutNode( LayoutNode& a_Node, Rect<Unit> a_AllocatedRect, LayoutContext& a_Ctx )
    {
        ResolveNodeVisibility( a_Node );

        // Measure skipped it, so its sizes are stale.
        if ( !Visibility::AffectsLayout( a_Node.Layout.Visibility ) )
            return false;

        const Vec2<Unit> previousSize        = a_Node.Layout.ParentRect.Size;
        const Vec2<Unit> previousContentSize = a_Node.Layout.ContentSize;
        a_Node.Layout.ParentRect = a_AllocatedRect;

        bool        reflowed       = false;
        const Edges contentPadding = ContentPadding( a_Node );

        if ( a_Node.Widget && a_Node.Widget->GetTraits().WidthDependentContent )
        {
            const LayoutStyle& s            = a_Node.Style;
            const Vec2<Unit>   contentSize  = contentPadding.Apply( a_AllocatedRect ).Size;
            const Vec2<Unit>   newIntrinsic = a_Node.Widget->OnMeasureContent( a_Node, contentSize, a_Ctx );

            if ( s.HeightMode == ESizing::Content || s.HeightMode == ESizing::Flex )
            {
                const Unit newHeight = std::clamp( newIntrinsic[1] + contentPadding.Vertical(),
                                                   s.SizeConstraints.Min[1], s.SizeConstraints.Max[1] );

                if ( !IsApproxEqual( newHeight.ToFloat(), a_Node.Layout.DesiredSize[1].ToFloat() ) )
                {
                    a_Node.Layout.DesiredSize[1] = newHeight;
                    reflowed = true;

                    // The ancestors measured the old height: the next pass measures them again. The node itself
                    // isn't dirtied, so it keeps the height its final width gave it.
                    if ( LayoutNode* parent = a_Node.Parent() )
                        parent->MarkDescendantDirty();
                }
            }
        }

        // Children are laid out in this node's own space: its top-left is the origin. Content starts after the start padding.
        Vec2<Unit> contentEnd{ contentPadding.L, contentPadding.T };
        if ( a_Node.FirstChild() )
        {
            const Rect<Unit> inner = contentPadding.Apply( Rect<Unit>{ Vec2<Unit>{ 0_u, 0_u }, a_AllocatedRect.Size } );

            switch ( a_Node.Style.LayoutType )
            {
                case ELayoutType::Horizontal:
                case ELayoutType::Vertical:
                    reflowed |= ArrangeLinear( a_Node, inner, a_Ctx );
                    break;

                case ELayoutType::Overlay:
                    reflowed |= ArrangeOverlay( a_Node, inner, a_Ctx );
                    break;

                case ELayoutType::Grid:
                    reflowed |= ArrangeGrid( a_Node, inner, a_Ctx );
                    break;
            }

            for ( const LayoutNode* child = a_Node.FirstChild(); child; child = child->NextSibling() )
            {
                if ( !Visibility::AffectsLayout( child->Layout.Visibility ) )
                    continue;

                // What overflows a child counts too, unless the child clips it.
                // A child's trailing margin counts, so the space after the last child scrolls into view too.
                const Rect<Unit>& rect = child->Layout.ParentRect;
                Vec2<Unit>        end{ rect.Right() + child->Style.Margin.R, rect.Bottom() + child->Style.Margin.B };
                if ( !child->ClipsContent )
                {
                    end = { std::max( end[0], rect.Origin[0] + child->Layout.ContentSize[0] ),
                            std::max( end[1], rect.Origin[1] + child->Layout.ContentSize[1] ) };
                }
                contentEnd = { std::max( contentEnd[0], end[0] ), std::max( contentEnd[1], end[1] ) };
            }
        }
        a_Node.Layout.ContentSize = { contentEnd[0] + contentPadding.R, contentEnd[1] + contentPadding.B };

        if ( a_Node.NotifyGeometry && a_Ctx.GeometryChanges &&
             !( previousSize == a_AllocatedRect.Size && previousContentSize == a_Node.Layout.ContentSize ) )
        {
            PushBack( *a_Ctx.GeometryChanges, GeometryChange{ &a_Node, previousSize, previousContentSize } );
        }

        return reflowed;
    }

    static void ComposeChildren( LayoutNode& a_Node )
    {
        const Vec2<Unit> origin = a_Node.Layout.SceneRect.Origin + a_Node.ContentOffset;
        for ( LayoutNode* child = a_Node.FirstChild(); child; child = child->NextSibling() )
        {
            child->Layout.SceneRect = { origin + child->Layout.ParentRect.Origin, child->Layout.ParentRect.Size };
            ComposeChildren( *child );
        }
    }

    void ComposeLayout( LayoutNode& a_Node )
    {
        if ( !a_Node.Parent() )
            a_Node.Layout.SceneRect = a_Node.Layout.ParentRect;

        ComposeChildren( a_Node );
        a_Node.MarkHitTestDirty();
    }

    bool SetContentOffset( LayoutNode& a_Node, Vec2<Unit> a_Offset )
    {
        if ( a_Node.ContentOffset == a_Offset )
            return false;

        a_Node.ContentOffset = a_Offset;
        ComposeChildren( a_Node );
        a_Node.MarkHitTestDirty();
        return true;
    }

} // namespace RatUI

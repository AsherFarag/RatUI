#pragma once
#include "../Core.h"
#include "../Layout/Layout.h"
#include "../Input/InputState.h"
#include "../Text/ITextMetrics.h"
#include "Theme.h"

namespace RatUI
{

    /**
     * @brief What every Scene made with it shares: the node memory, scratch memory and settings. Many scenes on one
     * context cost little more than their own widgets, so one per world panel or healthbar is fine.
     * Owned by the game; it must outlive its scenes and stay where it is while they exist.
     * Scenes sharing a context must not be used from different threads at the same time.
     *
     * @example
     * UIContext ui;
     * ui.TextMetrics = &metrics;
     * ui.NavMap.BindDefaultDesktop();
     *
     * Scene hud{ ui };
     * Scene healthbar{ ui };
     */
    struct UIContext
    {
        UIContext() = default;
        ~UIContext() { RATUI_USER_ASSERT( m_SceneCount == 0, "A UIContext was destroyed before the scenes made with it." ); }
        UIContext( const UIContext& ) = delete;
        UIContext& operator=( const UIContext& ) = delete;
        UIContext( UIContext&& ) = delete; // Scenes point at it.
        UIContext& operator=( UIContext&& ) = delete;

        NodePool      Nodes{};        ///< The layout nodes of every scene on this context.
        Arena         Scratch{};      ///< Temporary memory, e.g. for layout. Use it inside an ArenaMark. It grows as needed.
        ITextMetrics* TextMetrics{};  ///< Measures text during layout, set by the user.
        ThemeHandle   DefaultTheme{}; ///< Given to new widgets (with ThemeMixin) that have no theme, before OnConstruct().
        InputNavMap   NavMap{};       ///< Which buttons perform which navigation actions.
        GestureConfig Gestures{};     ///< Timings and distances for multi-press, drag, long-press and wheel latching.

    private:
        friend class Scene;
        u32 m_SceneCount{ 0 };
    };

} // namespace RatUI

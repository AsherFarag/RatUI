#include "Application.h"

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#include <GLES3/gl3.h>
#else
#include <GL/glew.h>
#endif

#include <RatUI/Backends/FreeType/TextMetrics.h>
#include <RatUI/Backends/OpenGL/OpenGLRenderer.h>
#include <SDL2/SDL.h>
#include <algorithm>
#include <iostream>

namespace
{
    constexpr const char* c_WindowTitle  = "RatUI Examples";
    constexpr int         c_WindowWidth  = 1280;
    constexpr int         c_WindowHeight = 720;
    constexpr int         c_MinWindowWidth  = 640; // Smaller than this, the examples have no room to lay out.
    constexpr int         c_MinWindowHeight = 480;

    // Smallest space (in Units) the examples are laid out in. Smaller screens, such as phones,
    // scale the whole UI down to fit instead of cutting it off.
    constexpr f32 c_MinLayoutWidth  = 480.f;
    constexpr f32 c_MinLayoutHeight = 700.f;

    /** @brief A file's bytes, or none if it can't be read. Unlike FreeType's, SDL's paths are UTF-8 on Windows too. */
    Array<u8> ReadFile( const std::string& a_Path )
    {
        size_t    length = 0;
        void*     data   = SDL_LoadFile( a_Path.c_str(), &length );
        Array<u8> bytes( static_cast<const u8*>( data ), static_cast<const u8*>( data ) + length );
        SDL_free( data );
        return bytes;
    }

    // -------------------------------------------------------------------------
    // SDL -> RatUI conversions
    // -------------------------------------------------------------------------

    EButtonID ToButton( SDL_Keycode a_Key )
    {
        if ( a_Key >= SDLK_a && a_Key <= SDLK_z )
            return static_cast<EButtonID>( (int)EButtonID::KeyA + ( a_Key - SDLK_a ) );
        if ( a_Key >= SDLK_0 && a_Key <= SDLK_9 )
            return static_cast<EButtonID>( (int)EButtonID::Key0 + ( a_Key - SDLK_0 ) );

        switch ( a_Key )
        {
            case SDLK_RETURN:    return EButtonID::KeyEnter;
            case SDLK_ESCAPE:    return EButtonID::KeyEscape;
            case SDLK_SPACE:     return EButtonID::KeySpace;
            case SDLK_TAB:       return EButtonID::KeyTab;
            case SDLK_BACKSPACE: return EButtonID::KeyBackspace;
            case SDLK_UP:        return EButtonID::KeyUp;
            case SDLK_DOWN:      return EButtonID::KeyDown;
            case SDLK_LEFT:      return EButtonID::KeyLeft;
            case SDLK_RIGHT:     return EButtonID::KeyRight;
            case SDLK_DELETE:    return EButtonID::KeyDelete;
            case SDLK_INSERT:    return EButtonID::KeyInsert;
            case SDLK_HOME:      return EButtonID::KeyHome;
            case SDLK_END:       return EButtonID::KeyEnd;
            default:             return EButtonID::Unknown;
        }
    }

    EButtonID ToMouseButton( Uint8 a_Button )
    {
        switch ( a_Button )
        {
            case SDL_BUTTON_LEFT:   return EButtonID::MouseLeft;
            case SDL_BUTTON_RIGHT:  return EButtonID::MouseRight;
            case SDL_BUTTON_MIDDLE: return EButtonID::MouseMiddle;
            case SDL_BUTTON_X1:     return EButtonID::Mouse3;
            case SDL_BUTTON_X2:     return EButtonID::Mouse4;
            default:                return EButtonID::Unknown;
        }
    }

    EModifier ToModifiers( SDL_Keymod a_Mods )
    {
        EModifier result = EModifier::None;
        if ( a_Mods & KMOD_LSHIFT ) result |= EModifier::LShift;
        if ( a_Mods & KMOD_RSHIFT ) result |= EModifier::RShift;
        if ( a_Mods & KMOD_LCTRL )  result |= EModifier::LCtrl;
        if ( a_Mods & KMOD_RCTRL )  result |= EModifier::RCtrl;
        if ( a_Mods & KMOD_LALT )   result |= EModifier::LAlt;
        if ( a_Mods & KMOD_RALT )   result |= EModifier::RAlt;
        if ( a_Mods & KMOD_LGUI )   result |= EModifier::LSuper;
        if ( a_Mods & KMOD_RGUI )   result |= EModifier::RSuper;
        return result;
    }

    // -------------------------------------------------------------------------
    // Scaling
    //
    // Layout and input work in Units; drawing works in drawable pixels (Unit x GetPixelsPerUnit).
    // -------------------------------------------------------------------------

    /** @brief Drawable pixels per SDL window coordinate (devicePixelRatio in the browser, else 1). */
    f32 GetPixelScale( SDL_Window* a_Window )
    {
        int windowWidth, windowHeight, drawableWidth, drawableHeight;
        SDL_GetWindowSize( a_Window, &windowWidth, &windowHeight );
        SDL_GL_GetDrawableSize( a_Window, &drawableWidth, &drawableHeight );
        return windowWidth > 0 ? static_cast<f32>( drawableWidth ) / windowWidth : 1.f;
    }

    /** @brief Drawable pixels per Unit. */
    f32 GetDPIScale( SDL_Window* a_Window )
    {
#ifdef __EMSCRIPTEN__
        return GetPixelScale( a_Window ); // The canvas is already sized at devicePixelRatio.
#else
        f32 dpi = 96.f;
        if ( SDL_GetDisplayDPI( SDL_GetWindowDisplayIndex( a_Window ), nullptr, &dpi, nullptr ) != 0 )
            dpi = 96.f;
        return dpi / 96.f; // 96 DPI is 1:1.
#endif
    }

    /** @brief Drawable pixels per Unit: the DPI scale, lowered if the layout would be smaller than the minimum size. */
    f32 GetPixelsPerUnit( SDL_Window* a_Window )
    {
        int width, height;
        SDL_GL_GetDrawableSize( a_Window, &width, &height );
        return std::min( { GetDPIScale( a_Window ), width / c_MinLayoutWidth, height / c_MinLayoutHeight } );
    }
}

Application::Application() = default;

Application::~Application() = default;

bool Application::Run( ExampleFactory a_MakeExample )
{
    if ( !Initialize() )
    {
        std::cerr << "RatUI: failed to start: " << SDL_GetError() << "\n";
#ifdef __EMSCRIPTEN__
        EM_ASM( if ( Module.onStartupFailed ) Module.onStartupFailed(); ); // Shows a message on the page (Shell.html).
#endif
        Shutdown();
        return false;
    }

    m_Example   = a_MakeExample( *m_TextMetrics );
    // Arrows, Enter/Space and Escape drive keyboard navigation. The Scene offers keys to a focused
    // text field first and only navigates with the ones it leaves unhandled.
    m_Example->GetScene().GetContext().NavMap.BindDefaultDesktop();
    m_LastTicks = SDL_GetTicks64();

#ifdef __EMSCRIPTEN__
    // The browser owns the loop and calls Frame() once per display refresh, so this never returns.
    emscripten_set_main_loop_arg( []( void* a_App ) { static_cast<Application*>( a_App )->Frame(); }, this, 0, true );
#else
    while ( m_Running )
        Frame();

    Shutdown();
#endif
    return true;
}

bool Application::Initialize()
{
    if ( SDL_Init( SDL_INIT_VIDEO | SDL_INIT_EVENTS ) != 0 )
        return false;

#ifdef __EMSCRIPTEN__
    // OpenGL ES 3.0, which is WebGL2 in the browser.
    SDL_GL_SetAttribute( SDL_GL_CONTEXT_MAJOR_VERSION, 3 );
    SDL_GL_SetAttribute( SDL_GL_CONTEXT_MINOR_VERSION, 0 );
    SDL_GL_SetAttribute( SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES );
#else
    SDL_GL_SetAttribute( SDL_GL_CONTEXT_MAJOR_VERSION, 3 );
    SDL_GL_SetAttribute( SDL_GL_CONTEXT_MINOR_VERSION, 3 );
    SDL_GL_SetAttribute( SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE );
#endif
    SDL_GL_SetAttribute( SDL_GL_DOUBLEBUFFER, 1 );

    Uint32 windowFlags = SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE;
#ifdef __EMSCRIPTEN__
    windowFlags |= SDL_WINDOW_ALLOW_HIGHDPI; // Gives the canvas a devicePixelRatio-sized backbuffer.
#endif

    m_Window = SDL_CreateWindow( c_WindowTitle, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, c_WindowWidth, c_WindowHeight, windowFlags );
    if ( !m_Window )
        return false;
    SDL_SetWindowMinimumSize( m_Window, c_MinWindowWidth, c_MinWindowHeight );

    m_GLContext = SDL_GL_CreateContext( m_Window );
    if ( !m_GLContext )
        return false;

    SDL_GL_SetSwapInterval( 1 ); // VSync
    SDL_StartTextInput();        // Deliver SDL_TEXTINPUT for text fields.

#ifndef __EMSCRIPTEN__
    if ( glewInit() != GLEW_OK )
    {
        SDL_SetError( "glewInit failed" );
        return false;
    }
#endif

    m_Renderer = MakeUnique<OpenGL::OpenGLRenderer>();
    if ( !m_Renderer->IsValid() )
    {
        SDL_SetError( "OpenGL renderer shaders failed to compile" );
        return false;
    }

    // Resources/ sits next to the executable (in the browser, at /Resources), so the working directory doesn't matter.
    std::string fontDir = "Resources/Fonts/";
    if ( char* basePath = SDL_GetBasePath() )
    {
        fontDir = basePath + fontDir;
        SDL_free( basePath );
    }

    m_FontCache = MakeUnique<FreeType::FontCache>();
    m_FontCache->RegisterFontHandle( Fonts::Roboto,    ReadFile( fontDir + "Roboto-Medium.ttf" ) );
    m_FontCache->RegisterFontHandle( Fonts::Minecraft, ReadFile( fontDir + "Minecraft.ttf" ) );
    if ( !m_FontCache->GetOrLoadFont( Fonts::Roboto ) || !m_FontCache->GetOrLoadFont( Fonts::Minecraft ) )
    {
        SDL_SetError( "could not load the fonts in %s", fontDir.c_str() );
        return false;
    }

    m_TextMetrics = MakeUnique<FreeType::TextMetrics>( *m_FontCache );
    m_Atlas       = MakeUnique<GlyphAtlas>( *m_Renderer, *m_TextMetrics );
    m_DrawList    = MakeUnique<DrawList>( *m_Atlas );
    return true;
}

void Application::Shutdown()
{
    // Everything holding GPU resources goes before the GL context.
    m_Example.reset();
    m_DrawList.reset();
    m_Atlas.reset();
    m_TextMetrics.reset();
    m_FontCache.reset();
    m_Renderer.reset();

    if ( m_GLContext )
        SDL_GL_DeleteContext( m_GLContext );
    if ( m_Window )
        SDL_DestroyWindow( m_Window );

    m_GLContext = nullptr;
    m_Window    = nullptr;
    SDL_Quit();
}

void Application::Frame()
{
    ProcessEvents();

    const u64 ticks        = SDL_GetTicks64();
    const f32 deltaSeconds = std::min( ( ticks - m_LastTicks ) / 1000.f, 0.1f ); // A stall (breakpoint, suspended app) would arrive as one huge step.
    m_LastTicks = ticks;

    int width, height;
    SDL_GL_GetDrawableSize( m_Window, &width, &height );
    const f32 pixelsPerUnit = GetPixelsPerUnit( m_Window );

    // Update and lay out in Units...
    Scene& scene = m_Example->GetScene();
    m_Example->Update( deltaSeconds );
    scene.Tick( deltaSeconds );
    scene.UpdateLayout( { Unit{ width / pixelsPerUnit }, Unit{ height / pixelsPerUnit } } );

    // Tell the platform where text is being typed, so it can place the IME's candidate window (in window coordinates).
    if ( const Optional<Rect<Unit>> caret = scene.GetTextInputRect() )
    {
        int windowWidth, windowHeight;
        SDL_GetWindowSize( m_Window, &windowWidth, &windowHeight );
        const f32      scale = pixelsPerUnit * static_cast<f32>( windowWidth ) / static_cast<f32>( std::max( width, 1 ) );
        const SDL_Rect rect{ static_cast<int>( caret->Origin[0].ToFloat() * scale ), static_cast<int>( caret->Origin[1].ToFloat() * scale ),
                             static_cast<int>( caret->Size[0].ToFloat() * scale ),   static_cast<int>( caret->Size[1].ToFloat() * scale ) };
        SDL_SetTextInputRect( &rect );
    }

    // ...then draw in pixels.
    glViewport( 0, 0, width, height );
    m_Renderer->SetViewport( width, height );

    const Vec4f clear = ToColorF32( Colors::Surface900 );
    glClearColor( clear[0], clear[1], clear[2], clear[3] );
    glClear( GL_COLOR_BUFFER_BIT );

    m_DrawList->SetDPIScale( pixelsPerUnit );
    m_DrawList->Clear();
    m_DrawList->SetDebugEnabled( m_DebugDraw );
    scene.Render( *m_DrawList );
    m_DrawList->Flush( *m_Renderer );

    SDL_GL_SwapWindow( m_Window );
}

void Application::ProcessEvents()
{
    Scene& scene = m_Example->GetScene();

    // SDL reports window coordinates; RatUI input is in Units.
    const f32  windowToUnits = GetPixelScale( m_Window ) / GetPixelsPerUnit( m_Window );
    const auto toUnits       = [windowToUnits]( Sint32 a_X, Sint32 a_Y ) { return Vec2<Unit>{ Unit{ a_X * windowToUnits }, Unit{ a_Y * windowToUnits } }; };

    SDL_Event event;
    while ( SDL_PollEvent( &event ) )
    {
        const EModifier modifiers = ToModifiers( SDL_GetModState() );

        switch ( event.type )
        {
            case SDL_QUIT:
                m_Running = false;
                break;

            case SDL_KEYDOWN:
            case SDL_KEYUP:
            {
                // F1 toggles the debug overlay; it is not passed on to the scene.
                if ( event.key.keysym.sym == SDLK_F1 )
                {
                    if ( event.type == SDL_KEYDOWN && !event.key.repeat )
                        m_DebugDraw = !m_DebugDraw;
                    break;
                }

                const bool pressed = event.type == SDL_KEYDOWN;
                // Use the modifiers at the time of the key event, not at poll time.
                scene.DispatchInputEvent( { .Device  = EDeviceID::Keyboard,
                                            .Payload = ButtonEvent{ .Button    = ToButton( event.key.keysym.sym ),
                                                                    .Modifiers = ToModifiers( static_cast<SDL_Keymod>( event.key.keysym.mod ) ),
                                                                    .Pressed   = pressed,
                                                                    .Released  = !pressed,
                                                                    .Repeat    = event.key.repeat != 0 } } );
                break;
            }

            case SDL_WINDOWEVENT:
                // Keys and buttons held when the window loses focus are released in another window.
                if ( event.window.event == SDL_WINDOWEVENT_FOCUS_LOST )
                {
                    scene.ReleaseAllKeys();
                    scene.ReleaseAllPointers();
                }
                else if ( event.window.event == SDL_WINDOWEVENT_LEAVE )
                {
                    scene.ClearHover();
                }
                break;

            case SDL_TEXTINPUT:
                scene.DispatchInputEvent( { .Device = EDeviceID::Keyboard, .Payload = TextInputEvent{ event.text.text } } );
                break;

            case SDL_MOUSEBUTTONDOWN:
            case SDL_MOUSEBUTTONUP:
            {
                const bool pressed = event.type == SDL_MOUSEBUTTONDOWN;
                scene.DispatchInputEvent( { .Device = EDeviceID::Mouse,
                                            .Payload = ButtonEvent{ .Button          = ToMouseButton( event.button.button ),
                                                                    .Modifiers       = modifiers,
                                                                    .Pressed         = pressed,
                                                                    .Released        = !pressed,
                                                                    .Pointer         = PointerID{ 0 },
                                                                    .PointerPosition = toUnits( event.button.x, event.button.y ) } } );
                break;
            }

            case SDL_MOUSEMOTION:
                scene.DispatchInputEvent( { .Device = EDeviceID::Mouse,
                                            .Payload = PointerEvent{ .Position  = toUnits( event.motion.x, event.motion.y ),
                                                                     .Delta     = toUnits( event.motion.xrel, event.motion.yrel ),
                                                                     .Type      = EPointerType::Mouse,
                                                                     .Modifiers = modifiers } } );
                break;

            case SDL_MOUSEWHEEL:
            {
                // The wheel scrolls what is under the mouse, so the event carries where it is.
                int mouseX = 0, mouseY = 0;
                SDL_GetMouseState( &mouseX, &mouseY );
                scene.DispatchInputEvent( { .Device = EDeviceID::Mouse,
                                            .Payload = PointerEvent{ .Position    = toUnits( mouseX, mouseY ),
                                                                     .Type        = EPointerType::Mouse,
                                                                     .Modifiers   = modifiers,
                                                                     .ScrollDelta = Vec2<Unit>{ Unit{ (f32)event.wheel.x }, Unit{ (f32)event.wheel.y } } } } );
                break;
            }

            default:
                break;
        }
    }
}

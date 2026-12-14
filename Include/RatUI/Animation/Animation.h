#pragma once
#include "../Core.h"
#include "Easing.h"
#include "Interpolate.h"

namespace RatUI
{
    /**
     * @brief Defines how an animation should behave when it reaches its end.
     */
    enum class EPlaybackMode : u8
    {
        Once,        ///< Play once and stop, holding the final value.
        Repeat,      ///< Restart from the beginning on completion for a specified number of times, then stop.
        Loop,        ///< Restart from the beginning on completion.
        PingPong,    ///< Reverse direction on each completion.
    };

    /**
     * @brief Represents the current state of an animation clip.
     */
    enum class EAnimationState : u8
    {
        Idle,   
        Playing,
        Paused, 
        Finished,
    };

    /**
     * @brief
     */
    template<typename T>
    class AnimationTrack
    {
    public:
        using ValueType  = T;
        using SetterType = Callback<void( const T& )>;

        AnimationTrack( T a_From, T a_To, SetterType a_Setter )
            : m_From  ( std::move(a_From)   )
            , m_To    ( std::move(a_To)     )
            , m_Setter( std::move(a_Setter) )
        {}

        void Apply( f32 a_Time )
        {
            Invoke( m_Setter, Lerp( m_From, m_To, a_Time ) );
        }

        void ApplyFrom() { Invoke( m_Setter, m_From ); }
        void ApplyTo()   { Invoke( m_Setter, m_To );   }

    private:
        T          m_From;
        T          m_To;
        SetterType m_Setter;
    };

    /**
     * @brief
     */
    class AnimationClip
    {
    public:
        using TrackVariant = Variant<
            AnimationTrack<f32>,
            AnimationTrack<Unit>,
            AnimationTrack<Pixel>,
            AnimationTrack<FontUnit>,
            AnimationTrack<Radians>,
            AnimationTrack<Degrees>,
            AnimationTrack<Vec2f>,
            AnimationTrack<Color>,
            AnimationTrack<CornerRadius>,
            AnimationTrack<RenderTransform>
        >;

        f32           Duration    { 0.3f };
        f32           Delay       { 0.f  };
        Easing        EasingFn    { EaseOutQuad{} };
        EPlaybackMode PlaybackMode{ EPlaybackMode::Once };

        Signal<void()> OnStart;
        Signal<void()> OnComplete;
        Signal<void()> OnLoop;     ///< Emitted each time a loop or ping-pong cycle completes.

        /** @brief The normalized progress of the animation, from 0 to 1. */
        f32 GetProgress() const { return m_Progress; }

        /** @brief The total elapsed time of the animation since it started. */
        f32 GetElapsed() const { return m_Elapsed; }

        /** @brief For Repeat mode, returns how many repeats are left before the animation finishes. */
        u32 GetRemainingRepeats() const { return m_RepeatCount; }

        bool IsIdle()     const { return m_State == EAnimationState::Idle;     }
        bool IsPlaying()  const { return m_State == EAnimationState::Playing; }
        bool IsPaused()   const { return m_State == EAnimationState::Paused;  }
        bool IsFinished() const { return m_State == EAnimationState::Finished; }

        /**
         * @brief
         */
        AnimationClip& Play( u32 a_RepeatCount = 1 )
        {
            m_RepeatCount = a_RepeatCount;
            if ( IsPlaying() )
                return *this; // Already playing, do nothing.

            m_State = EAnimationState::Playing;
            m_Elapsed = 0.f;
            m_Progress = 0.f;
            m_Forward = true;

            for ( TrackVariant& track : m_Tracks )
            {
                Visit( track, [&]( auto& a_Track ) { a_Track.ApplyFrom(); } );
            }

            Emit( OnStart );

            return *this;
        }

        void Pause()
        {
            if ( IsPlaying() )
                m_State = EAnimationState::Paused;
        }

        void Resume()
        {
            if ( IsPaused() )
                m_State = EAnimationState::Playing;
        }

        void Stop()
        {
            if ( IsPlaying() || IsPaused() )
            {
                m_State = EAnimationState::Finished;
                m_Elapsed = Duration; // Jump to end
                m_Progress = 1.f;

                for ( TrackVariant& track : m_Tracks )
                {
                    Visit( track, [&]( auto& a_Track ) { a_Track.ApplyTo(); } );
                }

                Emit( OnComplete );
            }
        }

        /**
         * @brief Updates the animation state.
         * @param a_DeltaSeconds The time elapsed since the last update.
         * @return true while still playing, false if the animation has finished.
         */
        void Tick( f32 a_DeltaSeconds )
        {
            if ( !IsPlaying() )
                return;

            m_Elapsed += a_DeltaSeconds;

            // Calculate normalized time [0, 1]
            const f32 normTime = Math::Clamp( m_Elapsed / Duration, 0.f, 1.f );

            // Handle ping-pong timing
            const f32 time = (PlaybackMode == EPlaybackMode::PingPong && !m_Forward)
                             ? 1.f - normTime
                             : normTime;

            const f32 easedTime = EasingFn( time );
            for ( TrackVariant& track : m_Tracks )
            {
                Visit( track, [&]( auto& a_Track ) { a_Track.Apply( easedTime ); } );
            }

            m_Progress = time;

            // Handle completion and looping logic
            if ( m_Elapsed >= Duration )
            {
                switch ( PlaybackMode )
                {
                    case EPlaybackMode::Once:
                        m_State = EAnimationState::Finished;
                        Emit( OnComplete );
                        break;

                    case EPlaybackMode::Loop:
                        m_Elapsed = 0.f;
                        Emit( OnLoop );
                        break;

                    case EPlaybackMode::PingPong:
                        m_Elapsed = 0.f;
                        m_Forward = !m_Forward;
                        Emit( OnLoop );
                        break;

                    case EPlaybackMode::Repeat:
                        RATUI_ASSERT( m_RepeatCount > 0, "Repeat mode should have a positive repeat count." );
                        m_Elapsed = 0.f;
                        --m_RepeatCount;
                        if ( m_RepeatCount > 0 )
                        {
                            Emit( OnLoop );
                        }
                        else
                        {
                            m_State = EAnimationState::Finished;
                            Emit( OnComplete );
                        }
                        break;
                }
            }
        }

        // ---------------------------------------------------
        // Builder Methods
        // ---------------------------------------------------

        AnimationClip& WithDuration( f32 a_Duration ) & { Duration = a_Duration; return *this; }
        AnimationClip& WithDelay( f32 a_Delay ) & { Delay = a_Delay; return *this; }
        AnimationClip& WithEasing( Easing a_Easing ) & { EasingFn = std::move( a_Easing ); return *this; }
        AnimationClip& WithPlaybackMode( EPlaybackMode a_Mode ) & { PlaybackMode = a_Mode; return *this; }
        AnimationClip& WithOnStart( Callback<void()> a_Callback ) & { if ( IsBound( a_Callback ) ) Connect( OnStart, std::move( a_Callback ) ); return *this; }
        AnimationClip& WithOnComplete( Callback<void()> a_Callback ) & { if ( IsBound( a_Callback ) ) Connect( OnComplete, std::move( a_Callback ) ); return *this; }
        AnimationClip& WithOnLoop( Callback<void()> a_Callback ) & { if ( IsBound( a_Callback ) ) Connect( OnLoop, std::move( a_Callback ) ); return *this; }

        template<typename T>
        AnimationClip& WithEasing( T a_EasingFunc ) & { EasingFn = Easing{ std::move( a_EasingFunc ) }; return *this; }

        template<typename T>
        AnimationClip& AddTrack( T a_From, T a_To, typename AnimationTrack<T>::SetterType a_Setter ) &
        {
            RATUI_USER_ASSERT( IsBound( a_Setter ), "AnimationTrack setter cannot be null." );
            EmplaceBack( m_Tracks, AnimationTrack<T>{ std::move(a_From), std::move(a_To), std::move(a_Setter) } );
            return *this;
        }

        // The same on a temporary, returning a new clip, so one (which can't be copied) can be built in one expression:
        // AddClip( id, AnimationClip{}.WithDuration( 1.f ).AddTrack( ... ) ).

        AnimationClip WithDuration( f32 a_Duration ) && { return std::move( WithDuration( a_Duration ) ); }
        AnimationClip WithDelay( f32 a_Delay ) && { return std::move( WithDelay( a_Delay ) ); }
        AnimationClip WithEasing( Easing a_Easing ) && { return std::move( WithEasing( std::move( a_Easing ) ) ); }
        AnimationClip WithPlaybackMode( EPlaybackMode a_Mode ) && { return std::move( WithPlaybackMode( a_Mode ) ); }
        AnimationClip WithOnStart( Callback<void()> a_Callback ) && { return std::move( WithOnStart( std::move( a_Callback ) ) ); }
        AnimationClip WithOnComplete( Callback<void()> a_Callback ) && { return std::move( WithOnComplete( std::move( a_Callback ) ) ); }
        AnimationClip WithOnLoop( Callback<void()> a_Callback ) && { return std::move( WithOnLoop( std::move( a_Callback ) ) ); }

        template<typename T>
        AnimationClip WithEasing( T a_EasingFunc ) && { return std::move( WithEasing( std::move( a_EasingFunc ) ) ); }

        template<typename T>
        AnimationClip AddTrack( T a_From, T a_To, typename AnimationTrack<T>::SetterType a_Setter ) &&
        {
            return std::move( AddTrack<T>( std::move( a_From ), std::move( a_To ), std::move( a_Setter ) ) );
        }

    protected:
        Array<TrackVariant> m_Tracks;

        f32 m_Elapsed{ 0.f };
        f32 m_Progress{ 0.f };
        u32 m_RepeatCount{ 0 }; ///< Used only for Repeat mode to track remaining repeats.
        bool m_Forward{ true };
        EAnimationState m_State{ EAnimationState::Idle };
    };

    class AnimationPlayer
    {
    public:

        /** @brief Not from a clip's callback while the player ticks. */
        AnimationPlayer& AddClip( StringID a_ID, AnimationClip a_Clip )
        {
            RATUI_USER_ASSERT( !m_Ticking, "AddClip from a clip's callback: the player is iterating its clips." );
            Emplace( m_Clips, a_ID, std::move(a_Clip) );
            return *this;
        }

        AnimationClip* TryGetClip( StringID a_ID )
        {
            return FindValue( m_Clips, a_ID );
        }

        /** @brief Not from a clip's callback while the player ticks: Stop the clip there instead. */
        void RemoveClip( StringID a_ID )
        {
            RATUI_USER_ASSERT( !m_Ticking, "RemoveClip from a clip's callback: the player is iterating its clips." );
            Erase( m_Clips, a_ID );
        }

        void Play( StringID a_ID, u32 a_RepeatCount = 1 )
        {
            if ( AnimationClip* clip = TryGetClip( a_ID ) )
            {
                clip->Play( a_RepeatCount );
            }
        }

        void Pause( StringID a_ID )
        {
            if ( AnimationClip* clip = TryGetClip( a_ID ) )
            {
                clip->Pause();
            }
        }

        void Stop( StringID a_ID )
        {
            if ( AnimationClip* clip = TryGetClip( a_ID ) )
            {
                clip->Stop();
            }
        }

        /** @brief Advances every playing clip. */
        void Tick(f32 a_DeltaSeconds)
        {
            m_Ticking = true;
            for ( auto& [_, clip] : m_Clips )
            {
                clip.Tick( a_DeltaSeconds );
            }
            m_Ticking = false;
        }

    protected:
        HashMap<StringID, AnimationClip, StringIDHash, std::equal_to<StringID>> 
        m_Clips;
        bool m_Ticking{ false }; ///< Clips can't be added or removed meanwhile.
    };

} // namespace RatUI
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

    /** @brief A value a clip moves from a start to an end, handed to a setter as it changes. */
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

    /** @brief A set of tracks eased over a duration. Played through an AnimationPlayer. */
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
        f32           Delay       { 0.f  }; ///< Seconds the clip holds its start values after Play, before it advances. OnStart is emitted at Play, before the delay. Not repeated for each loop.
        Easing        EasingFn    { EaseOutQuad{} };
        EPlaybackMode PlaybackMode{ EPlaybackMode::Once };

        /**
         * @brief Holds the clip still while its widget, or anything it is inside, is Hidden or Collapsed; it continues from
         * where it was when shown. Scrolled out of view counts as shown.
         */
        bool PauseWhileHidden{ false };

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

        // ---------------------------------------------------
        // Builder Methods
        // ---------------------------------------------------

        AnimationClip& WithDuration( f32 a_Duration ) & { Duration = a_Duration; return *this; }
        AnimationClip& WithDelay( f32 a_Delay ) & { Delay = a_Delay; return *this; }
        AnimationClip& WithEasing( Easing a_Easing ) & { EasingFn = std::move( a_Easing ); return *this; }
        AnimationClip& WithPlaybackMode( EPlaybackMode a_Mode ) & { PlaybackMode = a_Mode; return *this; }
        AnimationClip& WithPauseWhileHidden( bool a_Pause = true ) & { PauseWhileHidden = a_Pause; return *this; }
        AnimationClip& WithOnStart( Callback<void()> a_Callback ) & { if ( IsBound( a_Callback ) ) Connect( OnStart, std::move( a_Callback ) ); return *this; }
        AnimationClip& WithOnComplete( Callback<void()> a_Callback ) & { if ( IsBound( a_Callback ) ) Connect( OnComplete, std::move( a_Callback ) ); return *this; }
        AnimationClip& WithOnLoop( Callback<void()> a_Callback ) & { if ( IsBound( a_Callback ) ) Connect( OnLoop, std::move( a_Callback ) ); return *this; }

        template<typename T>
        AnimationClip& WithEasing( T a_EasingFunc ) & { EasingFn = Easing{ std::move( a_EasingFunc ) }; return *this; }

        /**
         * @brief Adds a value for the clip to move from a_From to a_To. The setter writes the value: it may stop or pause
         * its clip, but must not remove or replace it, or destroy the widget. A clip a setter stops while it is starting
         * completes without OnStart.
         */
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
        AnimationClip WithPauseWhileHidden( bool a_Pause = true ) && { return std::move( WithPauseWhileHidden( a_Pause ) ); }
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
        friend class AnimationPlayer; // A clip is played through its player (for a widget's clips, IWidget::PlayAnimation).

        /** @param a_RepeatCount How many times to play. Used only in Repeat mode; 0 counts as 1. */
        AnimationClip& Play( u32 a_RepeatCount = 1 )
        {
            if ( IsPlaying() )
                return *this; // Already playing, do nothing.

            const u32 run = ++m_Run;
            m_Due = false;
            m_RepeatCount = std::max( a_RepeatCount, u32{ 1 } );
            m_DelayLeft = Delay;
            m_State = EAnimationState::Playing;
            m_Elapsed = 0.f;
            m_Progress = 0.f;
            m_Forward = true;

            for ( TrackVariant& track : m_Tracks )
            {
                Visit( track, [&]( auto& a_Track ) { a_Track.ApplyFrom(); } );

                // The setter stopped or restarted the clip, which dealt with every track.
                if ( m_Run != run )
                    return *this;
            }

            Emit( OnStart );

            return *this;
        }

        /** @brief Plays the clip from its start, even if it is playing. Its OnComplete is not called for the run it cuts short. */
        AnimationClip& Restart( u32 a_RepeatCount = 1 )
        {
            m_State = EAnimationState::Idle;
            return Play( a_RepeatCount );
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
                const u32 run = ++m_Run;
                m_State = EAnimationState::Finished;
                m_Elapsed = Duration; // Jump to end
                m_Progress = 1.f;

                for ( TrackVariant& track : m_Tracks )
                {
                    Visit( track, [&]( auto& a_Track ) { a_Track.ApplyTo(); } );

                    // The setter played the clip again.
                    if ( m_Run != run )
                        return;
                }

                Emit( OnComplete );
            }
        }

        void Tick( f32 a_DeltaSeconds )
        {
            if ( !IsPlaying() )
                return;

            // What is left of the tick once the delay has passed goes to the clip.
            if ( m_DelayLeft > 0.f )
            {
                m_DelayLeft -= a_DeltaSeconds;
                if ( m_DelayLeft > 0.f )
                    return;

                a_DeltaSeconds = -m_DelayLeft;
                m_DelayLeft    = 0.f;
            }

            m_Elapsed += a_DeltaSeconds;

            // Calculate normalized time [0, 1]
            const f32 normTime = Duration > 0.f ? Math::Clamp( m_Elapsed / Duration, 0.f, 1.f ) : 1.f;

            // Handle ping-pong timing
            const f32 time = (PlaybackMode == EPlaybackMode::PingPong && !m_Forward)
                             ? 1.f - normTime
                             : normTime;

            m_Progress = time;

            const f32 easedTime = EasingFn( time );
            const u32 run       = m_Run;
            for ( TrackVariant& track : m_Tracks )
            {
                Visit( track, [&]( auto& a_Track ) { a_Track.Apply( easedTime ); } );

                // The setter stopped, restarted or paused the clip.
                if ( m_Run != run || !IsPlaying() )
                    return;
            }

            // Handle completion and looping logic. A loop carries what the tick ran past its end, up to one cycle.
            if ( m_Elapsed >= Duration )
            {
                switch ( PlaybackMode )
                {
                    case EPlaybackMode::Once:
                        m_State = EAnimationState::Finished;
                        Emit( OnComplete );
                        break;

                    case EPlaybackMode::Loop:
                        m_Elapsed = std::min( m_Elapsed - Duration, Duration );
                        Emit( OnLoop );
                        break;

                    case EPlaybackMode::PingPong:
                        m_Elapsed = std::min( m_Elapsed - Duration, Duration );
                        m_Forward = !m_Forward;
                        Emit( OnLoop );
                        break;

                    case EPlaybackMode::Repeat:
                        RATUI_ASSERT( m_RepeatCount > 0, "Repeat mode should have a positive repeat count." );
                        m_Elapsed = std::min( m_Elapsed - Duration, Duration );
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

        Array<TrackVariant> m_Tracks;

        f32 m_Elapsed{ 0.f };
        f32 m_DelayLeft{ 0.f };
        f32 m_Progress{ 0.f };
        u32 m_Run{ 0 };         ///< Changes with each Play and Stop, so a loop over the tracks can tell that a setter called one.
        u32 m_RepeatCount{ 0 }; ///< Used only for Repeat mode to track remaining repeats.
        bool m_Forward{ true };
        bool m_Due{ false };    ///< Was playing when the player's Tick began, and hasn't been played since.
        EAnimationState m_State{ EAnimationState::Idle };
    };

    /** @brief Holds clips by ID and plays them. Clips tick in the order they were added. */
    class AnimationPlayer
    {
    public:

        /**
         * @brief Adds a clip under a_ID, replacing any clip already there (it keeps that clip's place in the order).
         * May be called at any time, including from a clip's callback or a track's setter; a clip added during Tick first
         * advances on the next Tick. But don't replace a clip from its own setter, or from a callback that setter sets off
         * (e.g. by stopping the clip).
         * Pointers from TryGetClip are valid until the clip is removed; replacing it keeps its address.
         */
        AnimationPlayer& AddClip( StringID a_ID, AnimationClip a_Clip )
        {
            if ( AnimationClip* clip = TryGetClip( a_ID ) )
                *clip = std::move( a_Clip );
            else
                PushBack( m_Clips, Entry{ a_ID, MakeUnique<AnimationClip>( std::move( a_Clip ) ) } );
            return *this;
        }

        /** @brief The clip under a_ID, or null. Valid until the clip is removed; replacing it keeps its address. */
        AnimationClip* TryGetClip( StringID a_ID )
        {
            for ( Entry& entry : m_Clips )
            {
                if ( entry.ID == a_ID )
                    return entry.Clip.get();
            }
            return nullptr;
        }

        /** @brief Removes the clip under a_ID. Not from a clip's callback: Stop the clip there instead. */
        void RemoveClip( StringID a_ID )
        {
            RATUI_USER_ASSERT( !m_Ticking, "RemoveClip from a clip's callback: the player is iterating its clips." );
            Erase( m_Clips, std::remove_if( Begin( m_Clips ), End( m_Clips ), [a_ID]( const Entry& a_Entry ) { return a_Entry.ID == a_ID; } ),
                          End( m_Clips ) );
        }

        /** @brief Plays the clip from its start, unless it is playing. Played from another clip's callback during Tick, it first advances on the next Tick. */
        void Play( StringID a_ID, u32 a_RepeatCount = 1 )
        {
            if ( AnimationClip* clip = TryGetClip( a_ID ) )
            {
                clip->Play( a_RepeatCount );
            }
        }

        /** @brief Plays the clip from its start, even if it is playing. Its OnComplete is not called for the run it cuts short. */
        void Restart( StringID a_ID, u32 a_RepeatCount = 1 )
        {
            if ( AnimationClip* clip = TryGetClip( a_ID ) )
            {
                clip->Restart( a_RepeatCount );
            }
        }

        void Pause( StringID a_ID )
        {
            if ( AnimationClip* clip = TryGetClip( a_ID ) )
            {
                clip->Pause();
            }
        }

        void Resume( StringID a_ID )
        {
            if ( AnimationClip* clip = TryGetClip( a_ID ) )
            {
                clip->Resume();
            }
        }

        void Stop( StringID a_ID )
        {
            if ( AnimationClip* clip = TryGetClip( a_ID ) )
            {
                clip->Stop();
            }
        }

        /** @brief Whether any clip is playing. */
        bool IsPlaying() const
        {
            for ( const auto& [_, clip] : m_Clips )
            {
                if ( clip->IsPlaying() )
                    return true;
            }
            return false;
        }

        /** @brief Advances the playing clips, except those with PauseWhileHidden if a_Hidden. */
        void Tick( f32 a_DeltaSeconds, bool a_Hidden = false )
        {
            m_Ticking = true;

            // A clip that another one's callback starts waits for the next Tick, whichever was added first.
            for ( auto& [_, clip] : m_Clips )
                clip->m_Due = clip->IsPlaying();

            // By index: a callback may add clips, which can reallocate the array.
            for ( size i = 0; i < Size( m_Clips ); ++i )
            {
                AnimationClip& clip = *RawAt( m_Clips, i ).Clip;
                if ( clip.m_Due && ( !a_Hidden || !clip.PauseWhileHidden ) )
                    clip.Tick( a_DeltaSeconds );
            }
            m_Ticking = false;
        }

    protected:
        struct Entry
        {
            StringID              ID;
            Unique<AnimationClip> Clip; ///< On the heap, so adding a clip never moves another, which may be running.
        };

        Array<Entry> m_Clips; ///< Searched linearly: a widget has only a few clips.
        bool m_Ticking{ false }; ///< Clips can't be removed meanwhile.
    };

} // namespace RatUI
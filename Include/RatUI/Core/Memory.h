#pragma once
#include <type_traits>

/**
 * @file Memory.h
 * @brief This file contains memory management utilities for RatUI, including smart pointer definitions and helper functions.
 * It is included by Core.h and should not be included directly by user code.
 */

#if defined(__has_include)
    #if __has_include("RatUIMemoryImpl.h")
        #include "RatUIMemoryImpl.h"
    #elif __has_include(<RatUIMemoryImpl.h>)
        #include <RatUIMemoryImpl.h>
    #endif
#endif

#ifndef RATUI_UNIQUE_PTR_IMPL
    #include <memory>
    #define RATUI_UNIQUE_PTR_IMPL std::unique_ptr

    namespace RatUI
    {
        template<typename T, typename... Args>
        constexpr auto MakeUnique( Args&&... a_Args )
        {
            return std::make_unique<T>( std::forward<Args>( a_Args )... );
        }
    }

#endif // Default to std::unique_ptr if no custom unique pointer implementation is provided.

#ifndef RATUI_SHARED_PTR_IMPL
    #include <memory>
    #define RATUI_SHARED_PTR_IMPL std::shared_ptr

    namespace RatUI
    {
        template<typename T, typename... Args>
        constexpr auto MakeShared( Args&&... a_Args )
        {
            return std::make_shared<T>( std::forward<Args>( a_Args )... );
        }
    }

#endif // Default to std::shared_ptr if no custom shared pointer implementation is provided.

namespace RatUI
{
    /** 
     * @brief Unique is a smart pointer that owns and manages another object through a pointer and disposes of that object when the Unique goes out of scope.
     * It is implemented using std::unique_ptr by default, but can be customized by defining RATUI_UNIQUE_PTR_IMPL before including this header.
     * @tparam T The type of the object being managed.
     */
    template<typename T>
    using Unique = RATUI_UNIQUE_PTR_IMPL<T>;

    /** 
     * @brief Shared is a smart pointer that retains shared ownership of an object through a pointer. 
     * Multiple Shared instances can own the same object, and the object is destroyed when the last Shared owning it is destroyed or reset.
     * It is implemented using std::shared_ptr by default, but can be customized by defining RATUI_SHARED_PTR_IMPL before including this header.
     * @tparam T The type of the object being managed.
     */
    template<typename T>
    using Shared = RATUI_SHARED_PTR_IMPL<T>;

    // TODO
    template<typename T>
    using Weak = std::weak_ptr<T>;

    /**
     * @brief Scratch memory for short-lived arrays, e.g. during one layout. Allocations are freed together, by rolling
     * back to a Mark or by Reset. It grows when it runs out and keeps what it grew to.
     */
    class ScratchArena
    {
    public:
        /** @brief A point to roll back to. */
        struct Mark
        {
            u32 Block{ 0 };
            u32 Offset{ 0 };
        };

        ScratchArena() = default;
        ScratchArena( const ScratchArena& ) = delete;
        ScratchArena& operator=( const ScratchArena& ) = delete;

        /** @brief An array that stays where it is, whatever is allocated after it, until it is rolled back past or Reset. */
        template<typename T>
            requires ( std::is_trivially_destructible_v<T> )
        Span<T> Allocate( u32 a_Count )
        {
            RATUI_ASSERT( a_Count <= Limits<u32>::max() / sizeof( T ), "Too many elements for one allocation." );
            Span<byte> mem = Allocate( static_cast<u32>( sizeof( T ) ) * a_Count, alignof( T ) );
            return Span<T>( reinterpret_cast<T*>( Data( mem ) ), a_Count );
        }

        RATUI_NODISCARD Mark GetMark() const noexcept { return m_Top; }

        /** @brief Frees everything allocated since a_Mark. */
        void Rollback( Mark a_Mark ) noexcept
        {
            RATUI_ASSERT( a_Mark.Block < m_Top.Block || ( a_Mark.Block == m_Top.Block && a_Mark.Offset <= m_Top.Offset ),
                          "Rollback to a mark past the top, or from before a Reset." );
            m_Top = a_Mark;
        }

        /** @brief Frees everything. What had grown over several blocks becomes one block of their size. */
        void Reset();

        /** @brief The bytes it holds, used or not. */
        RATUI_NODISCARD u32 Capacity() const;

    private:
        Span<byte> Allocate( u32 a_Size, u32 a_Alignment );

        struct Block
        {
            Unique<byte[]> Data; // Never moves, so what it handed out stays valid.
            u32            Size{ 0 };
        };

        Array<Block> m_Blocks;
        Mark         m_Top{}; // Where the next allocation starts.
    };

    /** @brief Rolls a ScratchArena back to where it was when this was made. */
    struct ScopedMark
    {
        ScratchArena&      Scratch;
        ScratchArena::Mark Saved;

        explicit ScopedMark( ScratchArena& a_Scratch )
            : Scratch( a_Scratch ), Saved( a_Scratch.GetMark() )
        {}

        ~ScopedMark() { Scratch.Rollback( Saved ); }

        ScopedMark( const ScopedMark& ) = delete;
        ScopedMark& operator=( const ScopedMark& ) = delete;
    };

} // namespace RatUI
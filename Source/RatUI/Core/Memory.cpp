#include <RatUI/Core.h>
#include <algorithm>

namespace RatUI
{
    Span<byte> ScratchArena::Allocate( u32 a_Size, u32 a_Alignment )
    {
        RATUI_ASSERT( a_Alignment > 0 && ( a_Alignment & ( a_Alignment - 1 ) ) == 0, "Alignment must be a power of two." );
        RATUI_ASSERT( a_Size <= Limits<u32>::max() - a_Alignment, "Allocation too large." );

        constexpr u32 c_MinBlockSize = 4096;

        // From the current block, else the next one with room, else a new one.
        for ( ;; ++m_Top.Block, m_Top.Offset = 0 )
        {
            if ( m_Top.Block == Size( m_Blocks ) )
            {
                // At least the capacity so far, so the arena doubles as it grows.
                const u32 blockSize = std::max( { a_Size + a_Alignment, c_MinBlockSize, Capacity() } );
                PushBack( m_Blocks, Block{ Unique<byte[]>( new byte[blockSize] ), blockSize } ); // Uninitialised: never read before written.
            }

            Block&     block = m_Blocks[m_Top.Block];
            const uptr base  = reinterpret_cast<uptr>( block.Data.get() );
            const uptr start = ( ( base + m_Top.Offset + a_Alignment - 1 ) & ~static_cast<uptr>( a_Alignment - 1 ) ) - base;

            if ( start + a_Size <= block.Size )
            {
                m_Top.Offset = static_cast<u32>( start ) + a_Size;
                return Span<byte>( block.Data.get() + start, a_Size );
            }
        }
    }

    void ScratchArena::Reset()
    {
        m_Top = {};
        if ( Size( m_Blocks ) <= 1 )
            return;

        const u32 capacity = Capacity();
        Resize( m_Blocks, 1 );
        m_Blocks[0] = {}; // Freed first, so the old and new memory aren't held at once.
        m_Blocks[0] = Block{ Unique<byte[]>( new byte[capacity] ), capacity };
    }

    u32 ScratchArena::Capacity() const
    {
        size capacity = 0;
        for ( const Block& block : m_Blocks )
            capacity += block.Size;
        RATUI_ASSERT( capacity <= Limits<u32>::max(), "Scratch memory grew past 4 GiB." );
        return static_cast<u32>( capacity );
    }
} // namespace RatUI

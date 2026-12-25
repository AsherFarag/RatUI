#pragma once
#include "../Core.h"
#include "Texture.h"

namespace RatUI
{

    struct SolidBrush
    {
        Color Fill{ Colors::White };

        SolidBrush& WithFill( Color a_Fill ) { Fill = a_Fill; return *this; }
    };

    struct TextureBrush
    {
        TextureHandle Texture{};
        Color         Tint{ Colors::White };

        TextureBrush& WithTexture( TextureHandle a_Texture ) { Texture = std::move( a_Texture ); return *this; }
        TextureBrush& WithTint( Color a_Tint ) { Tint = a_Tint; return *this; }
    };

    struct NineSliceBrush
    {
        TextureView Texture{}; ///< A texture, or a region of one. Slice is measured from the region's edges.
        Color       Tint{ Colors::White };
        NineSlice   Slice{};

        NineSliceBrush& WithTexture( TextureHandle a_Texture ) { return WithTexture( TextureView{ .Handle = std::move( a_Texture ) } ); }
        NineSliceBrush& WithTexture( TextureView a_Texture ) { Texture = std::move( a_Texture ); return *this; }
        NineSliceBrush& WithTint( Color a_Tint ) { Tint = a_Tint; return *this; }
        NineSliceBrush& WithSlice( NineSlice a_Slice ) { Slice = a_Slice; return *this; }
    };

    /**
     * @brief Brush is a type that encapsulates the information needed to fill shapes with color, gradients, or textures.
     */
	using Brush = Variant<
        SolidBrush, 
        TextureBrush, 
        NineSliceBrush
    >;
}
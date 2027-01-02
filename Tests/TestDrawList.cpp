/**
 * @file TestDrawList.cpp
 * @brief DrawList clips and transforms, and the texture coordinates nine-slice brushes are drawn with.
 */

#include "TestCommon.h"

#include <cstring>
#include <memory>
#include <set>

namespace
{
    /** @brief Has one 64 x 32 texture, and keeps the vertices it is given. */
    class RecordingRenderer : public Null::NullRenderer
    {
    public:
        Array<SDFVertex> Vertices;

        void Execute( const DrawBatcher& a_Batcher ) override
        {
            const Span<const byte> bytes = a_Batcher.GetVertices();
            Vertices.resize( bytes.size() / sizeof( SDFVertex ) );
            std::memcpy( Vertices.data(), bytes.data(), bytes.size() );
        }

        Optional<TextureInfo> QueryTextureInfo( const TextureHandle& ) const override { return TextureInfo{ .Size = { 64, 32 } }; }
    };

    /** @brief The horizontal texture coordinates, in texels, @p a_Brush splits a 100 x 100 rect at. */
    std::set<f32> TexelColumns( const NineSliceBrush& a_Brush )
    {
        RecordingRenderer     renderer;
        Null::NullTextMetrics metrics;
        GlyphAtlas            atlas{ renderer, metrics };
        DrawList              drawer{ atlas };

        drawer.AddBrushRect( { { 0_u, 0_u }, { 100_u, 100_u } }, a_Brush );
        drawer.Flush( renderer );

        std::set<f32> columns;
        for ( const SDFVertex& vertex : renderer.Vertices )
            columns.insert( vertex.UV[0] * 64.f );
        return columns;
    }
}

TEST_CASE( "DrawList: a nine-slice brush draws the whole texture, or the region it is given", "[DrawList]" )
{
    const TextureHandle texture = std::make_shared<int>( 0 );
    const NineSlice     slice{ .Left = 4, .Top = 4, .Right = 8, .Bottom = 4 };

    REQUIRE( TexelColumns( NineSliceBrush{}.WithTexture( texture ).WithSlice( slice ) ) == std::set<f32>{ 0.f, 4.f, 56.f, 64.f } );

    const TextureView region{ .Handle = texture, .Region = { { 16, 0 }, { 32, 32 } } };
    REQUIRE( TexelColumns( NineSliceBrush{}.WithTexture( region ).WithSlice( slice ) ) == std::set<f32>{ 16.f, 20.f, 40.f, 48.f } );
}

TEST_CASE( "DrawList: a clip pushed under a transform moves with it", "[DrawList]" )
{
    Null::NullRenderer    renderer;
    Null::NullTextMetrics metrics;
    GlyphAtlas            atlas{ renderer, metrics };
    DrawList              drawer{ atlas };

    drawer.PushClipRect( { { 0_u, 0_u }, { 200_u, 100_u } } );
    drawer.PushTransform( Mat3<Unit>::from_columns( Vec3<Unit>{ 1_u, 0_u, 0_u }, Vec3<Unit>{ 0_u, 1_u, 0_u }, Vec3<Unit>{ 0_u, -90_u, 1_u } ) );

    // Content y 100..130 is drawn at 10..40.
    drawer.PushClipRect( { { 0_u, 100_u }, { 100_u, 30_u } } );
    const Rect<Unit> clip = *drawer.GetCurrentClip();
    REQUIRE( clip.Top().ToFloat() == Catch::Approx( 10.f ) );
    REQUIRE( clip.Height().ToFloat() == Catch::Approx( 30.f ) );

    drawer.PopClipRect();
    drawer.PopTransform();
    drawer.PopClipRect();
}

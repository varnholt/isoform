#ifndef UVPACK_H
#define UVPACK_H

#include <cstdint>
#include <glm/vec2.hpp>
#include <optional>
#include <vector>

/// \brief settings of the chart packer.
struct UvPackOptions
{
   int resolution = 1024;  //!< the square texture the charts are packed into, pixels
   int padding = 4;        //!< pixels kept free around each chart, so baked colours can bleed over its edges
};

/// \brief the rectangle round a chart's texels in the texture, in pixels, its padding included. Charts nest, so the
/// rectangles of two charts may overlap while their texels do not.
struct UvPackedRect
{
   glm::ivec2 min{0};
   glm::ivec2 max{0};  //!< exclusive
};

/// \brief what the packer did.
struct UvPacking
{
   float texels_per_mm = 0.0f;       //!< one scale for every chart, so they all get the same texel density
   std::vector<UvPackedRect> rects;  //!< per chart; empty for charts that were not packed
   double fill = 0.0;                //!< the share of the texture the charts' triangles cover
};

/// \brief a chart that is left out of the packing (its coordinates are set some other way).
constexpr std::uint32_t unpacked_chart = UINT32_MAX;

/// \brief packs charts into the unit square without overlap: every chart is turned to its smallest bounding rectangle
/// and rastered into a mask of the texels it touches, grown by the padding; the masks are placed largest first at the
/// lowest free spot of the texture, each in the best of four quarter turns, so small charts fill the gaps and holes of
/// large ones. Besides largest first, a fixed set of shuffled orders is tried at each scale (side by side on the
/// processor's cores); the scale is the largest one at which all charts fit in one of the orders, found by bisection;
/// no texel is claimed twice.
///
/// uvs come in millimetres of the surface (any rigid placement per chart) and leave in 0..1; vertex_chart gives each
/// vertex's chart, or unpacked_chart. indices are the triangles (three per triangle), used to measure the fill.
/// Returns nothing when no scale fits (more charts than pixels).
std::optional<UvPacking> packCharts(
   std::vector<glm::vec2>& uvs,
   const std::vector<std::uint32_t>& vertex_chart,
   std::uint32_t chart_count,
   const std::vector<std::uint32_t>& indices,
   const UvPackOptions& options
);

#endif  // UVPACK_H

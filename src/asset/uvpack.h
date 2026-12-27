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

/// \brief a chart's place in the texture, in pixels, its padding included.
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

/// \brief packs charts into the unit square without overlap: every chart is turned to its smallest bounding rectangle,
/// the rectangles are placed largest first by MaxRects (best short side fit, turned by 90 degrees where that fits
/// better), and the scale is the largest one at which all of them fit, found by bisection.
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

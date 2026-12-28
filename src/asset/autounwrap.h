#ifndef AUTOUNWRAP_H
#define AUTOUNWRAP_H

#include <expected>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "asset/uvpack.h"
#include "asset/uvunwrap.h"
#include "core/mesh.h"
#include "gpu/surfacesampler.h"

/// \brief settings of Auto Unwrap.
struct AutoUnwrapOptions
{
   UvPackOptions pack;
   bool share_mirrored = false;  //!< a part mirrored across X = 0 (left and right arm) uses the same texels as its twin
};

/// \brief where the mesh lies in its shapes' surface coordinates (SurfaceSampler::sampleCoordinates).
struct AutoUnwrapSurface
{
   std::vector<SurfaceCoordinateSample> centres;  //!< one per triangle, at its centre
   std::vector<SurfaceCoordinateSample> corners;  //!< three per triangle, a little inside each corner
   std::map<int, std::string> object_names;       //!< names the charts in the report
   std::set<int> hand_placed_seams;               //!< objects whose seams the artist placed: they stay where they are
};

/// \brief how far inside its triangle a corner's sample lies, as a share of the way to the centre.
constexpr float auto_unwrap_corner_inset = 0.05f;

/// \brief one chart of the result.
struct AutoUnwrapChart
{
   std::string name;  //!< the object's name, and the part's number for shapes built of several parts
   int object_id = -1;
   int part = -1;  //!< -1: the shape does not say how it is built, the chart was cut by facing direction
   std::size_t triangles = 0;
   double area_mm2 = 0.0;
   float stretch = 1.0f;               //!< area weighted mean of max(s1, 1 / s2) over its triangles; 1 is none
   float worst_stretch = 1.0f;         //!< the value 95 % of its area stays below
   std::size_t flipped_triangles = 0;  //!< triangles that lie mirrored in the texture: their bake shows inside out
   float seam_turn = 0.0f;             //!< how far (turns) its seam was moved round the part from where the shape puts it
   bool shares_mirror = false;         //!< uses its mirrored twin's texels
};

/// \brief the unwrapped mesh with what an artist wants to know about it.
struct AutoUnwrapResult
{
   UvMesh mesh;
   std::vector<AutoUnwrapChart> charts;  //!< in UvMesh::chart order
   std::vector<float> triangle_stretch;  //!< per triangle: log2 of its larger scale change, below 0 stretched
   std::vector<UvPackedRect> rects;      //!< per chart, pixels with padding; empty for charts sharing a twin's
   double fill = 0.0;                    //!< share of the texture the charts cover
   float texels_per_mm = 0.0f;
   std::size_t mirrored_triangles = 0;     //!< lie mirrored in the texture, apart from twins sharing texels on purpose
   std::size_t overlapping_triangles = 0;  //!< share texels with another triangle, apart from twins sharing on purpose
};

/// \brief a chart stretched more than this on average (AutoUnwrapChart::stretch) bakes visibly smeared.
constexpr float auto_unwrap_max_stretch = 3.0f;

/// \brief what would spoil a bake into the layout, for people: mirrored or overlapping triangles and charts stretched
/// more than auto_unwrap_max_stretch. Empty when the layout bakes cleanly.
std::vector<std::string> autoUnwrapProblems(const AutoUnwrapResult& result);

/// \brief cuts the mesh into one chart per part of the shapes it was made from (Skeleton limbs, body, head, each
/// primitive), opens each chart along its part's seam, turned round the part to where the surface is least seen
/// (back, underside, occluded) unless the artist placed it, relaxes it from the surface coordinates as rigidly as
/// possible and packs all charts with one texel density (packCharts). Shapes that do not say how they are built are cut
/// by the direction they face.
std::expected<AutoUnwrapResult, std::string>
autoUnwrap(const Mesh& mesh, const AutoUnwrapSurface& surface, const AutoUnwrapOptions& options);

/// \brief the points to sample for autoUnwrap: every triangle's centre, then three points just inside its corners.
std::vector<glm::vec3> autoUnwrapSamplePoints(const Mesh& mesh);

#endif  // AUTOUNWRAP_H

#pragma once
#include <expected>
#include <filesystem>
#include <glm/vec2.hpp>
#include <optional>
#include <ostream>
#include <string>
#include <vector>
#include "core/retopology.h"
#include "core/scene.h"
#include "core/uniquenames.h"

// Local-space topology for isolated solids of revolution. Each quadrant
// contributes one side of the square grid that closes a solid end, as an artist would model a button top.
// The profile keeps only the rings the segment count can show: a point closer to its neighbours' line than the
// rings' own chord error adds no ring.
std::expected<PolygonMesh, std::string> revolveMesh(const SceneObject& object, int segments = 48);

// Spins outlines given in (distance from the z axis, height) round the z axis, `segments` quads round (a multiple of
// eight): chains run from the axis out and back to it and close their ends with a quad grid; loops stay clear of the
// axis and close on themselves. Points closer to their neighbours' line than the rings' own chord error add no ring.
// A round hole drilled parallel to the z axis through a flat face of a turned outline (a bolt hole through a flange) or
// into it (a pocket): its middle, radius and the heights it spans.
struct DrilledHole
{
   glm::vec2 centre{0.f};
   float radius = 0;
   float low = 0, high = 0;
};

// The smallest multiple of eight from `segments` to 512 that puts a ring corner at the angle of every hole, so each
// hole can sit in the middle of a block of quads; nothing when there is none.
std::optional<int> segmentsForHoles(const std::vector<DrilledHole>& holes, int segments);

// `holes` are cut into the flat faces they pass: each gets rings round its middle and a block of quads around it whose
// inner corners are replaced by a ring of quads round the hole, joined by a quad wall to the other face or to the
// pocket's floor. Fails when a hole does not sit cleanly inside a flat face, so the caller can mesh the part otherwise.
std::expected<PolygonMesh, std::string> revolveOutline(
   const std::vector<std::vector<glm::vec2>>& chains,
   const std::vector<std::vector<glm::vec2>>& loops,
   int segments,
   const std::vector<DrilledHole>& holes = {}
);

// Local-space geometry shared by profile export and the viewport.
std::expected<PolygonMesh, std::string> profileMesh(const SceneObject& part, int segments = 32);

// The radius in local units that decides how round a profile part looks: the widest ring of a revolved part, the
// corner radius of a rounded panel or box. Nothing for parts without round outlines.
std::optional<float> profileRadius(const SceneObject& part);

// The segment count that makes a ring of this radius out of edges about `quad_size` long: a multiple of eight
// from 8 to 96. Small parts get few segments, large ones look round at the quad size of the rest of the model.
int segmentsForSize(float radius, float quad_size);

// Local-space quads of an extruded rounded rectangle with a rectangular window cut into its top (a screen
// frame): `window` is a plain subtraction beside `panel` in the same group, turned and scaled alike. `edge` splits the
// long sides into quads about that long (0: one quad per side).
std::expected<PolygonMesh, std::string> windowedProfileMesh(const SceneObject& panel, const SceneObject& window, float edge = 0);

// Export explicit parts, preserving their world placement and crease normals.
std::expected<size_t, std::string>
writeRevolvedParts(std::ostream& out, Scene& scene, const std::vector<int>& ids, int segments = 48, const std::string& material_file = {});

// MTL approximates the first enabled material on each selected part.
void writePartMaterials(std::ostream& out, const Scene& scene, const NodeLibrary& library, const std::vector<int>& ids);

// The MTL lines (colour, shine, roughness, metallic) for the object's first enabled material; a group takes the material
// of the first shape below it. Two objects that look the same get the same text.
std::string partMaterialDescription(const Scene& scene, const NodeLibrary& library, int id);

// Writes the parts (scene object id and world-space mesh) as one OBJ file, with an MTL file of the same name beside it
// that holds each part's material. Returns what could not be written.
std::expected<void, std::string> saveObjWithMaterials(
   const std::filesystem::path& path,
   const Scene& scene,
   const NodeLibrary& library,
   std::vector<std::pair<int, PolygonMesh>> parts
);

// Appends a triangle or quad part in place, as an OBJ object with the given name (numbered when it repeats).
// OBJ vertex and normal indices span all parts.
class ObjWriter
{
public:
   bool append(std::ostream& data, PolygonMesh& mesh, const glm::mat4& world, int id, std::string name, bool materials);

private:
   size_t offset = 1, nid = 1;
   UniqueNames names;
};

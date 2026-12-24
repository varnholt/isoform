#ifndef SCULPT_H
#define SCULPT_H

#include <cstdint>
#include <glm/vec3.hpp>
#include <memory>
#include <vector>

#include "core/bounds.h"
#include "core/scene.h"
#include "core/voxelvolume.h"

/// \brief sculpt brushes on voxel volumes, named after the ZBrush brushes they behave like.
///
/// A stroke is a row of dabs along the surface. Each dab changes the distances inside a sphere around its centre and
/// returns a new volume that shares every untouched brick with the old one. All positions are in the volume's own
/// (object) space, in millimetres.
namespace sculpt
{
enum class Brush
{
   Standard,     //!< raises the surface along the stroke's normal
   ClayBuildup,  //!< adds flat layers, like strips of clay
   Inflate,      //!< pushes the surface out along its own normals
   Smooth,       //!< evens out bumps and dents
   Move,         //!< drags a piece of the surface with the mouse
   Flatten,      //!< presses the surface onto a plane
   Pinch,        //!< pulls the surface towards the stroke, sharpening ridges and creases
   DamStandard,  //!< cuts a sharp crease, or raises a sharp ridge inverted
};
constexpr int brush_count = 8;

/// \brief the brush's name as shown in the editor.
const char* brushName(Brush brush);

/// \brief how the brush's effect fades from its centre to its edge.
enum class Falloff
{
   Smooth,  //!< soft bell, the default
   Sharp,   //!< strong in the centre, fading quickly
   Flat,    //!< full strength almost to the edge
   Linear,  //!< a straight cone
};
constexpr int falloff_count = 4;

/// \brief the falloff's name as shown in the editor.
const char* falloffName(Falloff falloff);

/// \brief returns the weight of the falloff at t = distance / radius: 1 in the centre, 0 at and beyond the edge.
float falloffWeight(Falloff falloff, float t);

struct BrushSettings
{
   Brush brush = Brush::Standard;
   float radius_mm = 5.0f;
   float strength = 0.5f;  //!< 0..1
   Falloff falloff = Falloff::Smooth;
   bool invert = false;         //!< subtract instead of add (ZBrush: Alt)
   glm::bvec3 symmetry{false};  //!< mirror each dab across the object's own X, Y, Z planes
};

struct Dab
{
   glm::vec3 center{0.0f};              //!< on the surface
   glm::vec3 normal{0.0f, 0.0f, 1.0f};  //!< outward, unit length
   glm::vec3 move{0.0f};                //!< Move only: how far the grabbed point has been dragged since the stroke started
};

/// \brief parts of the surface the brushes leave alone (ZBrush masking): 0 free, 255 fully protected, per sample of the
/// grid the stroke started on.
struct BrushMask
{
   SparseGrid<std::uint8_t> grid;
   glm::vec3 origin{0.0f};  //!< object-space position of the grid's sample (0, 0, 0)
   float cell_size = 1.0f;

   /// \brief returns how much of a brush's change goes through at a point: 1 where nothing is masked, 0 where fully.
   float freedom(const glm::vec3& point) const;
};

/// \brief returns the mask of a volume's grid, ready for the brushes.
BrushMask brushMask(const SparseGrid<std::uint8_t>& grid, const VoxelVolume& volume);

/// \brief returns the distance between dabs along a stroke.
float dabSpacing(const BrushSettings& settings);

/// \brief returns the factors that mirror a point across the object's planes the symmetry asks for, the identity
/// (1, 1, 1) first.
std::vector<glm::vec3> mirrorFactors(const glm::bvec3& symmetry);

/// \brief places dabs at even steps along the path of a brush that paints (a mask, colour) instead of shaping.
class DabPath
{
public:
   explicit DabPath(float spacing);

   /// \brief moves the brush to a point and returns the dabs placed on the way; the first call places one there.
   std::vector<glm::vec3> moveTo(const glm::vec3& point);

private:
   float _spacing;
   bool _started = false;
   glm::vec3 _last{0.0f};
};

/// \brief applies one dab and its mirrored copies.
/// \param stroke_start the volume when the stroke began: Move always works from it, so dragging back undoes the drag
/// \return the new volume with a new revision; it is grown first when an adding brush reaches the border of the grid
/// \param mask leaves the masked parts as they were
std::shared_ptr<const VoxelVolume> applyDab(
   const VoxelVolume& volume,
   const BrushSettings& settings,
   const Dab& dab,
   const VoxelVolume& stroke_start,
   const BrushMask& mask = {}
);

/// \brief returns a volume whose grid also covers the box from lo to hi (object space), grown by whole bricks; values in
/// the new part continue the field outward. Returns the volume itself when it already covers the box or cannot grow.
std::shared_ptr<const VoxelVolume> grownToCover(const std::shared_ptr<const VoxelVolume>& volume, const glm::vec3& lo, const glm::vec3& hi);

/// \brief returns the volume with the distances from sample first to last (indices, plus passes samples around)
/// brought back towards true distances, as after every dab; each pass reaches one sample farther. Values only shrink
/// and the surface stays where it is.
std::shared_ptr<const VoxelVolume> repairedBox(const VoxelVolume& volume, const glm::ivec3& first, const glm::ivec3& last, int passes);

/// \brief returns the volume with no distance larger than the way to the nearest sample on the other side of the
/// surface. A long Move drag pulls new surface far into space whose distances were measured to the old one; rays
/// stepping by those would jump over the new part. The surface stays where it is.
std::shared_ptr<const VoxelVolume> boundedBySurface(const std::shared_ptr<const VoxelVolume>& volume);

/// \brief the largest number of samples along one axis a grid may grow to.
constexpr int max_grid_samples = 512;

/// \brief returns the surface normal averaged over a part of the brush, so a stroke's direction does not follow
/// every small bump.
glm::vec3 areaNormal(const VoxelVolume& volume, const glm::vec3& point, float radius);

/// \brief returns the point moved onto the surface along the field's gradient (a few steps); unchanged when the field
/// gives no direction there.
glm::vec3 onSurface(const VoxelVolume& volume, const glm::vec3& point);

/// \brief where the samples of a new volume go.
struct GridPlacement
{
   glm::ivec3 size{0};  //!< whole bricks
   glm::vec3 origin{0.0f};
   float cell_size = 1.0f;
};

/// \brief returns a cell size that gives about 200 samples along the longest side of the box, rounded to a plain
/// number (1, 2, 2.5 or 5 times a power of ten).
float defaultCellSize(const Bounds& box);

/// \brief returns a grid around the box with room to sculpt outward; the cell size grows when the grid would get larger
/// than max_grid_samples along an axis.
GridPlacement gridAround(const Bounds& box, float cell_size);

/// \brief returns a scene holding only the object and its subtree, placed in the object's own space (its transform and
/// the modifiers that work in its parent's space left out), ready to be sampled into a volume.
Scene objectSpaceScene(const SceneObject& object, const NodeLibrary& library);

/// \brief returns the sculpt object that replaces the original: same id, name, operation, transform and place in
/// the tree, the modifiers that work in the parent's space, and the original's material (a group takes the material
/// of its first shape).
SceneObject sculptObjectFrom(const SceneObject& original, std::shared_ptr<const VoxelVolume> volume, const NodeLibrary& library);

/// \brief makes a finished stroke part of a sculpt object: before is the volume the stroke started from, after the one
/// it left. The stroke goes into the active layer, and a grid the stroke grew carries the layers, the mask and the
/// painted colour along.
void commitStroke(SceneObject& object, const VoxelVolume& before, std::shared_ptr<const VoxelVolume> after);

/// \brief samples a sculpt object's volume, layers, mask and painted colour again with another cell size.
void resampleObject(SceneObject& object, float cell_size);

/// \brief returns the volume sampled again with another cell size over the same box (more or less detail).
std::shared_ptr<const VoxelVolume> resampled(const VoxelVolume& volume, float cell_size);

/// \brief one brush stroke: dabs at even steps along the path the brush takes over the surface.
class Stroke
{
public:
   /// \param mask the object's mask on the volume's grid; masked parts stay as they are
   Stroke(std::shared_ptr<const VoxelVolume> volume, const BrushSettings& settings, const SparseGrid<std::uint8_t>& mask = {});

   /// \brief moves the brush to a point near the surface, placing dabs every dabSpacing() on the way; the first
   /// call places the first dab. Move grabs the surface at the first point instead.
   void moveTo(const glm::vec3& point);

   /// \brief Move only: drags the grabbed surface by this offset from where it was grabbed.
   void drag(const glm::vec3& offset);

   /// \brief ends the stroke. After a Move drag the distances around the pulled part are brought in line with it (see
   /// boundedBySurface), which takes too long to do on every step of the drag.
   void finish();

   /// \brief returns the volume with the stroke so far.
   const std::shared_ptr<const VoxelVolume>& volume() const;

   /// \brief returns the number of dabs placed so far.
   int dabCount() const;

   /// \brief returns the settings, e.g. to change the radius between strokes.
   const BrushSettings& settings() const;

private:
   void place(const glm::vec3& center);

   std::shared_ptr<const VoxelVolume> _start;
   std::shared_ptr<const VoxelVolume> _volume;
   BrushSettings _settings;
   BrushMask _mask;
   bool _started = false;
   glm::vec3 _last{0.0f};  //!< where the last dab went, or the grabbed point for Move
   glm::vec3 _grab_normal{0.0f, 0.0f, 1.0f};
   int _dabs = 0;
};
}  // namespace sculpt

#endif  // SCULPT_H

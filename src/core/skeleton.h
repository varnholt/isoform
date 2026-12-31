#ifndef SKELETON_H
#define SKELETON_H

#include <glm/mat3x3.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>
#include <utility>
#include <vector>

/// \brief one ball of a Skeleton shape (library/primitives/skeleton.glsl), Isoform's answer to ZBrush's ZSpheres.
///
/// The balls form a tree: every ball but the first names an earlier ball as its parent, and a tapered round link
/// joins it to that parent. Parents always come before their children in the list, so a ball's index is larger than
/// its parent's.
struct SkeletonBall
{
   glm::vec3 position{0.0f};          //!< object space, millimetres
   float radius = 10.0f;              //!< millimetres
   int parent = -1;                   //!< index of the parent ball, -1 for the root
   glm::vec3 rotation_degrees{0.0f};  //!< the pose: turns the ball's children about it, X, then Y, then Z (like a transform)

   bool operator==(const SkeletonBall&) const = default;
};

/// \brief the fewest and the most balls a skeleton holds. The shader keeps room for the most, so adding or removing
/// a ball never recompiles.
constexpr int min_skeleton_balls = 1;
constexpr int max_skeleton_balls = 128;

/// \brief the Skeleton shape on the CPU: the links the shader measures, and the edits the editor makes.
namespace skeleton
{
/// \brief the smallest radius a ball may have, millimetres.
constexpr float min_radius = 0.05f;

/// \brief one piece of the surface: a round cone from a (radius ra) to b (radius rb), or a ball when a == b. bound is
/// a sphere (centre, radius) around it, so the shader can skip links that are farther away than the nearest so far.
struct Link
{
   glm::vec3 a{0.0f};
   float ra = 0.0f;
   glm::vec3 b{0.0f};
   float rb = 0.0f;
   glm::vec4 bound{0.0f};
   int first_child = 0;  //!< the links that hang from the ball at b: first_child, and the child_count - 1 after it
   int child_count = 0;
};

/// \brief returns which balls each link joins (skeleton::links), in the same order: the parent and the child of a
/// link, or the same ball twice for a link that is a single ball.
std::vector<std::pair<int, int>> linkBalls(const std::vector<SkeletonBall>& balls);

/// \brief a ball and the link that leads to it, without what can be worked out from other rows (skeleton::shortLinks).
struct ShortLink
{
   glm::vec3 position{0.0f};
   float radius = 0.0f;
   int from = 0;         //!< the row of the ball the link comes from; its own row for a single ball
   int first_child = 0;  //!< see Link
   int child_count = 0;
};

/// \brief returns links() with every ball written once: row i holds the second ball of link i. A ball that links come
/// from but no link leads to gets a row after those of the links.
std::vector<ShortLink> shortLinks(const std::vector<SkeletonBall>& balls);

/// \brief returns the rotation matrix of Euler angles in degrees, applied X, then Y, then Z (Transform's order).
glm::mat3 rotationMatrix(const glm::vec3& degrees);

/// \brief returns Euler angles in degrees (rotationMatrix's order) for a rotation, choosing among the equal answers
/// the one closest to near, so a joint turned a little at a time never jumps to another way of writing the same turn
/// (which would make keys between them swing the long way).
glm::vec3 eulerDegrees(const glm::mat3& rotation, const glm::vec3& near);

/// \brief returns true when any ball is turned, so posed() moves something.
bool isPosed(const std::vector<SkeletonBall>& balls);

/// \brief returns the balls in their pose. Each ball's rotation turns its children, and everything below them, about
/// the ball; the root stays where it is. Rotations are left in place, so posing twice turns twice.
std::vector<SkeletonBall> posed(const std::vector<SkeletonBall>& balls);

/// \brief returns the turn the pose gives to a ball's children: its own rotation after those of all its parents.
glm::mat3 jointFrame(const std::vector<SkeletonBall>& balls, int index);

/// \brief returns the position (the unposed one, as stored) that puts a ball at posed_position in the pose.
glm::vec3 restPosition(const std::vector<SkeletonBall>& balls, int index, const glm::vec3& posed_position);

/// \brief returns the pieces of the skeleton: the root ball, then a link from every other ball to its parent, the links
/// that hang from one ball next to each other. A link whose child ball holds the parent becomes that child ball; one
/// whose parent holds the child is left out.
std::vector<Link> links(const std::vector<SkeletonBall>& balls);

/// \brief returns iq's round cone distance, as the shader computes it.
float roundCone(const glm::vec3& p, const Link& link);

/// \brief how softly a link's body ends where it touches its balls, as a share of the blend radius.
constexpr float end_cut_softness = 1.0f;

/// \brief what a piece adds to the blend: the body of its link, cut off softly where it touches its end balls, and
/// its second end ball, cut off where its own link and the links that hang from it start. A ball piece has no body.
struct BlendPieces
{
   float body = 1e9f;
   float ball = 1e9f;
};

/// \brief returns the blend pieces of pieces[index] at p, value being its round cone distance there.
BlendPieces blendPieces(const std::vector<Link>& pieces, std::size_t index, const glm::vec3& p, float value, float blend);

/// \brief returns the distance from p to the skeleton's surface, as the shader computes it: iq's polynomial smooth
/// minimum of radius blend (0: a plain union) over every ball and every link's body (blendPieces), started from the
/// nearest link's distance so the result stays continuous, then raised by a quarter blend so a lone link keeps its
/// exact size. Every ball counts once, so a ball where several links meet keeps its radius.
float distance(const std::vector<SkeletonBall>& balls, float blend, const glm::vec3& p);

/// \brief keeps a ball list valid: within the ball count limits (a too short list gets the defaults), radii at least
/// min_radius, and every parent an earlier ball (a wrong parent makes the ball hang from the root, or a root when it
/// is the first).
std::vector<SkeletonBall> clampBalls(std::vector<SkeletonBall> balls, const std::vector<SkeletonBall>& defaults);

/// \brief appends a child of parent at position with radius; returns its index, or -1 when the list is full.
int addChild(std::vector<SkeletonBall>& balls, int parent, const glm::vec3& position, float radius);

/// \brief removes a ball; its children hang from its parent instead. Removing the root makes its first child the new
/// root and hangs the other children from it. Returns false when the index is wrong or the ball is the last one.
bool removeBall(std::vector<SkeletonBall>& balls, int index);

/// \brief returns a ball's radius while its ring is dragged on the screen: the ring moves out (or in) by as many pixels
/// as the mouse moves away from (or towards) the ball's centre, so a ring grabbed at its edge stays under the cursor
/// and a press near the centre still makes a small drag a small change.
/// \param start_radius the radius when the drag began, millimetres
/// \param start_pixels the ball's radius on the screen when the drag began
/// \param press_pixels the press's distance from the ball's centre on the screen
/// \param mouse_pixels the mouse's distance from the ball's centre on the screen now
float draggedRadius(float start_radius, float start_pixels, float press_pixels, float mouse_pixels);

/// \brief returns the ball that mirrors this one across the object's X = 0 plane, the ball itself when it sits on
/// the plane, or -1 when there is none.
int mirrorOf(const std::vector<SkeletonBall>& balls, int index);
}  // namespace skeleton

#endif  // SKELETON_H

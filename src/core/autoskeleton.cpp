#include "core/autoskeleton.h"

#include <algorithm>
#include <cmath>
#include <glm/geometric.hpp>
#include <limits>
#include <numeric>
#include <queue>

#include "core/distancetransform.h"
#include "core/sculpt.h"

namespace
{
constexpr float ridge_gradient = 0.75f;   // the sampled gradient drops below 1 where the nearest surface point jumps: the medial axis
constexpr float min_depth_cells = 0.5f;   // samples closer to the surface than this many cells are never a ball centre
constexpr int max_raw_balls = 1024;       // balls the cover may take before the tree is thinned out
constexpr float neighbour_reach = 1.25f;  // balls farther apart than this times their radii added are no neighbours
constexpr int link_samples = 8;           // points tested along a possible link to see that it stays inside
constexpr float position_slack_cells = 0.5f;
constexpr float blend_share = 0.3f;  // of the median ball radius
constexpr float tolerance_growth = 1.5f;
constexpr int max_thinning_rounds = 12;
// below this many cells from the nearest outside sample, the sampled depth is kept: the distance to whole samples is
// too coarse there to find the middle line of a thin limb
constexpr float measured_depth_cells = 3.0f;
constexpr float surface_offset_cells = 0.5f;  // the surface lies about half a cell before the nearest outside sample

// the volume with the depth of every inside sample measured again, as the distance to the nearest outside sample. The
// sampled distance of a blended shape (smooth unions, the links of a skeleton) is lower than the true one inside: the
// fit then finds false ridges near the surface, hangs tiny balls from them, and a round ear becomes a cone to such a
// ball. The larger of the two depths is kept.
VoxelVolume trueInsideDistances(const VoxelVolume& volume)
{
   const glm::ivec3 size = volume.size;
   std::vector<float> values = volume.distances();
   std::vector<float> squared(values.size());
   for (std::size_t i = 0; i < values.size(); ++i)
   {
      squared[i] = (values[i] >= 0.0f) ? 0.0f : distancetransform::far();
   }
   distancetransform::squaredDistances(squared, size);
   for (std::size_t i = 0; i < values.size(); ++i)
   {
      if ((values[i] < 0.0f) && (squared[i] < distancetransform::far()))
      {
         const float cells = std::sqrt(squared[i]);
         if (cells >= measured_depth_cells)
         {
            values[i] = -std::max(-values[i], (cells - surface_offset_cells) * volume.cell_size);
         }
      }
   }
   return makeVoxelVolume(size, volume.origin, volume.cell_size, values);
}

struct Ball
{
   glm::vec3 centre{0.0f};
   float radius = 0.0f;
};

class Grid
{
public:
   explicit Grid(const VoxelVolume& volume) : _volume(volume), _values(volume.distances())
   {
   }

   int index(int x, int y, int z) const
   {
      return x + _volume.size.x * (y + _volume.size.y * z);
   }
   float at(int x, int y, int z) const
   {
      return _values[static_cast<std::size_t>(index(x, y, z))];
   }
   glm::vec3 position(int x, int y, int z) const
   {
      return _volume.origin + _volume.cell_size * glm::vec3(x, y, z);
   }
   const VoxelVolume& volume() const
   {
      return _volume;
   }

private:
   const VoxelVolume& _volume;
   std::vector<float> _values;
};

struct Candidate
{
   float depth = 0.0f;
   glm::ivec3 cell{0};
};

// medial samples (inside, where the gradient collapses), deepest first
std::vector<Candidate> medialCandidates(const Grid& grid)
{
   const glm::ivec3 size = grid.volume().size;
   const float cell = grid.volume().cell_size;
   std::vector<Candidate> candidates;
   Candidate deepest;
   for (int z = 1; z < size.z - 1; ++z)
   {
      for (int y = 1; y < size.y - 1; ++y)
      {
         for (int x = 1; x < size.x - 1; ++x)
         {
            const float depth = -grid.at(x, y, z);
            if (depth > deepest.depth)
            {
               deepest = {depth, {x, y, z}};
            }
            if (depth < min_depth_cells * cell)
            {
               continue;
            }
            const glm::vec3 gradient{
               grid.at(x + 1, y, z) - grid.at(x - 1, y, z),
               grid.at(x, y + 1, z) - grid.at(x, y - 1, z),
               grid.at(x, y, z + 1) - grid.at(x, y, z - 1)
            };
            if (glm::length(gradient) < ridge_gradient * 2.0f * cell)
            {
               candidates.push_back({depth, {x, y, z}});
            }
         }
      }
   }
   // a shape thinner than the cells still gets its deepest point
   if (candidates.empty() && (deepest.depth > 0.0f))
   {
      candidates.push_back(deepest);
   }
   std::ranges::sort(candidates, [](const Candidate& a, const Candidate& b) { return a.depth > b.depth; });
   return candidates;
}

// balls on the medial axis, deepest first, each placed where no earlier ball covers
std::vector<Ball> coverInside(const Grid& grid, float smallest_share)
{
   const std::vector<Candidate> candidates = medialCandidates(grid);
   std::vector<Ball> balls;
   if (candidates.empty())
   {
      return balls;
   }
   const glm::ivec3 size = grid.volume().size;
   const float cell = grid.volume().cell_size;
   const float smallest = std::max(min_depth_cells * cell, smallest_share * candidates.front().depth);
   std::vector<bool> covered(static_cast<std::size_t>(size.x) * size.y * size.z, false);
   for (const Candidate& candidate : candidates)
   {
      if ((candidate.depth < smallest) || (static_cast<int>(balls.size()) >= max_raw_balls))
      {
         break;
      }
      const glm::ivec3 c = candidate.cell;
      if (covered[static_cast<std::size_t>(grid.index(c.x, c.y, c.z))])
      {
         continue;
      }
      balls.push_back({grid.position(c.x, c.y, c.z), candidate.depth});
      // mark the samples inside the new ball
      const int reach = static_cast<int>(std::ceil(candidate.depth / cell));
      const glm::ivec3 lo = glm::max(c - reach, glm::ivec3(0));
      const glm::ivec3 hi = glm::min(c + reach, size - 1);
      const float reach2 = (candidate.depth / cell) * (candidate.depth / cell);
      for (int z = lo.z; z <= hi.z; ++z)
      {
         for (int y = lo.y; y <= hi.y; ++y)
         {
            for (int x = lo.x; x <= hi.x; ++x)
            {
               const glm::vec3 offset = glm::vec3(x, y, z) - glm::vec3(c);
               if (glm::dot(offset, offset) < reach2)
               {
                  covered[static_cast<std::size_t>(grid.index(x, y, z))] = true;
               }
            }
         }
      }
   }
   return balls;
}

class Components
{
public:
   explicit Components(int count) : _parent(static_cast<std::size_t>(count))
   {
      std::iota(_parent.begin(), _parent.end(), 0);
   }
   int find(int i)
   {
      while (_parent[static_cast<std::size_t>(i)] != i)
      {
         _parent[static_cast<std::size_t>(i)] = _parent[static_cast<std::size_t>(_parent[static_cast<std::size_t>(i)])];
         i = _parent[static_cast<std::size_t>(i)];
      }
      return i;
   }
   bool join(int a, int b)
   {
      a = find(a);
      b = find(b);
      if (a == b)
      {
         return false;
      }
      _parent[static_cast<std::size_t>(a)] = b;
      return true;
   }

private:
   std::vector<int> _parent;
};

struct Edge
{
   float length = 0.0f;
   int a = 0;
   int b = 0;
};

bool staysInside(const VoxelVolume& volume, const Ball& a, const Ball& b)
{
   for (int k = 1; k < link_samples; ++k)
   {
      const float t = static_cast<float>(k) / static_cast<float>(link_samples);
      if (volume.sample(glm::mix(a.centre, b.centre, t)) >= 0.0f)
      {
         return false;
      }
   }
   return true;
}

// the links that join every ball with the most overlap, preferring links that stay inside; returns the neighbours of
// each ball
std::vector<std::vector<int>> spanningTree(const VoxelVolume& volume, const std::vector<Ball>& balls, int& outside_links)
{
   const int count = static_cast<int>(balls.size());
   std::vector<Edge> inside;
   std::vector<Edge> any;
   for (int a = 0; a < count; ++a)
   {
      for (int b = a + 1; b < count; ++b)
      {
         const float length = glm::distance(balls[a].centre, balls[b].centre);
         any.push_back({length - balls[a].radius - balls[b].radius, a, b});
         if ((length <= neighbour_reach * (balls[a].radius + balls[b].radius) + volume.cell_size) &&
             staysInside(volume, balls[a], balls[b]))
         {
            // by overlap, not length: two big balls that overlap a lot are joined directly rather than through small
            // balls that sit in the crease between them
            inside.push_back({length - balls[a].radius - balls[b].radius, a, b});
         }
      }
   }
   const auto shorter = [](const Edge& x, const Edge& y) { return x.length < y.length; };
   std::ranges::sort(inside, shorter);
   std::ranges::sort(any, shorter);
   Components components(count);
   std::vector<std::vector<int>> neighbours(static_cast<std::size_t>(count));
   const auto link = [&](const Edge& edge)
   {
      if (!components.join(edge.a, edge.b))
      {
         return false;
      }
      neighbours[static_cast<std::size_t>(edge.a)].push_back(edge.b);
      neighbours[static_cast<std::size_t>(edge.b)].push_back(edge.a);
      return true;
   };
   for (const Edge& edge : inside)
   {
      link(edge);
   }
   // separate pieces of the inside are joined across the smallest gap
   outside_links = 0;
   for (const Edge& edge : any)
   {
      outside_links += link(edge) ? 1 : 0;
   }
   return neighbours;
}

struct Tree
{
   std::vector<Ball> balls;
   std::vector<int> parent;  // -1 for the root; removed balls keep their slot with removed set
   std::vector<bool> removed;

   std::vector<std::vector<int>> children() const
   {
      std::vector<std::vector<int>> result(balls.size());
      for (std::size_t i = 0; i < balls.size(); ++i)
      {
         if (!removed[i] && (parent[i] >= 0))
         {
            result[static_cast<std::size_t>(parent[i])].push_back(static_cast<int>(i));
         }
      }
      return result;
   }
   int count() const
   {
      return static_cast<int>(std::ranges::count(removed, false));
   }
};

// how far a ball is from the round cone between two others: centre off the axis plus radius off the taper
float misfit(const Ball& ball, const Ball& a, const Ball& b)
{
   const glm::vec3 axis = b.centre - a.centre;
   const float length2 = glm::dot(axis, axis);
   const float t = (length2 > 0.0f) ? std::clamp(glm::dot(ball.centre - a.centre, axis) / length2, 0.0f, 1.0f) : 0.0f;
   return glm::distance(ball.centre, a.centre + t * axis) + std::abs(ball.radius - glm::mix(a.radius, b.radius, t));
}

// how far a tip's ball reaches out of the rest of the skeleton
float pokesOut(const Tree& tree, int tip)
{
   const Ball& ball = tree.balls[static_cast<std::size_t>(tip)];
   float inside = std::numeric_limits<float>::max();
   for (std::size_t i = 0; i < tree.balls.size(); ++i)
   {
      if (tree.removed[i] || (static_cast<int>(i) == tip))
      {
         continue;
      }
      const Ball& a = tree.balls[i];
      const Ball& b = (tree.parent[i] >= 0) ? tree.balls[static_cast<std::size_t>(tree.parent[i])] : a;
      inside = std::min(inside, skeleton::roundCone(ball.centre, {a.centre, a.radius, b.centre, b.radius, glm::vec4(0.0f)}));
   }
   // the centre's distance to that surface plus the radius is how far the ball reaches past it
   return inside + ball.radius;
}

// Douglas-Peucker on a chain of balls: keeps the ones the link between the kept neighbours would miss
void thinChain(Tree& tree, const std::vector<int>& chain, int first, int last, float tolerance, float slack)
{
   if (last - first < 2)
   {
      return;
   }
   const Ball& a = tree.balls[static_cast<std::size_t>(chain[static_cast<std::size_t>(first)])];
   const Ball& b = tree.balls[static_cast<std::size_t>(chain[static_cast<std::size_t>(last)])];
   int worst = -1;
   float worst_excess = 0.0f;
   for (int i = first + 1; i < last; ++i)
   {
      const Ball& ball = tree.balls[static_cast<std::size_t>(chain[static_cast<std::size_t>(i)])];
      const float excess = misfit(ball, a, b) - (tolerance * ball.radius + slack);
      if ((worst < 0) || (excess > worst_excess))
      {
         worst = i;
         worst_excess = excess;
      }
   }
   if (worst_excess > 0.0f)
   {
      thinChain(tree, chain, first, worst, tolerance, slack);
      thinChain(tree, chain, worst, last, tolerance, slack);
      return;
   }
   for (int i = first + 1; i < last; ++i)
   {
      tree.removed[static_cast<std::size_t>(chain[static_cast<std::size_t>(i)])] = true;
   }
   tree.parent[static_cast<std::size_t>(chain[static_cast<std::size_t>(last)])] = chain[static_cast<std::size_t>(first)];
}

// one round of thinning: chains between forks and tips, then tips that hide inside their parent; returns true when
// a ball went
bool thin(Tree& tree, float tolerance, float slack)
{
   const int before = tree.count();
   const auto children = tree.children();
   for (std::size_t start = 0; start < tree.balls.size(); ++start)
   {
      const bool key = !tree.removed[start] && ((tree.parent[start] < 0) || (children[start].size() != 1));
      if (!key)
      {
         continue;
      }
      for (int next : children[start])
      {
         std::vector<int> chain{static_cast<int>(start), next};
         while (children[static_cast<std::size_t>(chain.back())].size() == 1)
         {
            chain.push_back(children[static_cast<std::size_t>(chain.back())].front());
         }
         thinChain(tree, chain, 0, static_cast<int>(chain.size()) - 1, tolerance, slack);
      }
   }
   // tips whose ball barely pokes out of the rest add nothing a pose would need
   const auto after = tree.children();
   for (std::size_t i = 0; i < tree.balls.size(); ++i)
   {
      const int p = tree.parent[i];
      if (tree.removed[i] || (p < 0) || !after[i].empty())
      {
         continue;
      }
      const Ball& ball = tree.balls[i];
      if (pokesOut(tree, static_cast<int>(i)) <= tolerance * ball.radius + slack)
      {
         tree.removed[i] = true;
      }
   }
   return tree.count() < before;
}

// adds a ball where a link is clearly thicker or thinner than the shape around it, such as a neck between a head
// and a body that overlap enough to be joined directly; returns true when a ball was added
bool refineLinks(Tree& tree, const VoxelVolume& volume, float tolerance, float slack, int max_balls)
{
   bool added = false;
   const std::size_t count = tree.balls.size();
   for (std::size_t i = 0; i < count; ++i)
   {
      const int p = tree.parent[i];
      if (tree.removed[i] || (p < 0) || (tree.count() >= max_balls))
      {
         continue;
      }
      const Ball a = tree.balls[static_cast<std::size_t>(p)];
      const Ball b = tree.balls[i];
      Ball worst;
      float worst_excess = 0.0f;
      for (int k = 1; k < link_samples; ++k)
      {
         const float t = static_cast<float>(k) / static_cast<float>(link_samples);
         const glm::vec3 centre = glm::mix(a.centre, b.centre, t);
         const float depth = -volume.sample(centre);
         const float radius = glm::mix(a.radius, b.radius, t);
         const float excess = std::abs(radius - depth) - (tolerance * std::max(depth, 0.0f) + slack);
         if ((depth > 0.0f) && (excess > worst_excess))
         {
            worst = {centre, depth};
            worst_excess = excess;
         }
      }
      if (worst_excess > 0.0f)
      {
         tree.balls.push_back(worst);
         tree.parent.push_back(p);
         tree.removed.push_back(false);
         tree.parent[i] = static_cast<int>(tree.balls.size()) - 1;
         added = true;
      }
   }
   return added;
}

// the balls in tree order: every parent before its children, the root first
std::vector<SkeletonBall> ordered(const Tree& tree, int root)
{
   const auto children = tree.children();
   std::vector<int> new_index(tree.balls.size(), -1);
   std::vector<SkeletonBall> result;
   std::queue<int> pending;
   pending.push(root);
   while (!pending.empty())
   {
      const int i = pending.front();
      pending.pop();
      const int p = tree.parent[static_cast<std::size_t>(i)];
      new_index[static_cast<std::size_t>(i)] = static_cast<int>(result.size());
      result.push_back(
         {tree.balls[static_cast<std::size_t>(i)].centre,
          std::max(tree.balls[static_cast<std::size_t>(i)].radius, skeleton::min_radius),
          (p < 0) ? -1 : new_index[static_cast<std::size_t>(p)]}
      );
      for (int child : children[static_cast<std::size_t>(i)])
      {
         pending.push(child);
      }
   }
   return result;
}
}  // namespace

namespace autoskeleton
{
Result fit(const VoxelVolume& sampled, const Settings& settings)
{
   Result result;
   const VoxelVolume volume = trueInsideDistances(sampled);
   const Grid grid(volume);
   Tree tree;
   tree.balls = coverInside(grid, settings.smallest_share);
   if (tree.balls.empty())
   {
      return result;
   }

   // root at the thickest ball (the first one taken), then hang every ball from its neighbour towards the root
   const auto neighbours = spanningTree(volume, tree.balls, result.disconnected_parts);
   const int root = 0;
   tree.parent.assign(tree.balls.size(), -1);
   tree.removed.assign(tree.balls.size(), false);
   std::vector<bool> seen(tree.balls.size(), false);
   std::queue<int> pending;
   pending.push(root);
   seen[root] = true;
   while (!pending.empty())
   {
      const int i = pending.front();
      pending.pop();
      for (int next : neighbours[static_cast<std::size_t>(i)])
      {
         if (!seen[static_cast<std::size_t>(next)])
         {
            seen[static_cast<std::size_t>(next)] = true;
            tree.parent[static_cast<std::size_t>(next)] = i;
            pending.push(next);
         }
      }
   }

   const float slack = position_slack_cells * volume.cell_size;
   float tolerance = settings.tolerance;
   const int max_balls = std::clamp(settings.max_balls, min_skeleton_balls, max_skeleton_balls);
   for (int round = 0; round < max_thinning_rounds; ++round)
   {
      while (thin(tree, tolerance, slack))
      {
      }
      if (tree.count() <= max_balls)
      {
         break;
      }
      tolerance *= tolerance_growth;
   }
   while (refineLinks(tree, volume, tolerance, slack, max_balls))
   {
   }
   result.balls = ordered(tree, root);
   if (static_cast<int>(result.balls.size()) > max_balls)
   {
      // what thinning could not merge: the last balls in tree order are the outermost tips
      result.balls.resize(static_cast<std::size_t>(max_balls));
   }

   std::vector<float> radii;
   for (const auto& ball : result.balls)
   {
      radii.push_back(ball.radius);
   }
   std::ranges::nth_element(radii, radii.begin() + static_cast<std::ptrdiff_t>(radii.size() / 2));
   result.blend = blend_share * radii[radii.size() / 2];
   result.overlap = overlap(volume, result.balls, result.blend);
   return result;
}

float overlap(const VoxelVolume& volume, const std::vector<SkeletonBall>& balls, float blend, int max_samples)
{
   const Grid grid(volume);
   const glm::ivec3 size = volume.size;
   const double total = static_cast<double>(size.x) * size.y * size.z;
   const int stride = std::max(1, static_cast<int>(std::ceil(std::cbrt(total / std::max(max_samples, 1)))));
   long both = 0;
   long either = 0;
   for (int z = 0; z < size.z; z += stride)
   {
      for (int y = 0; y < size.y; y += stride)
      {
         for (int x = 0; x < size.x; x += stride)
         {
            const bool in_volume = grid.at(x, y, z) < 0.0f;
            const bool in_skeleton = skeleton::distance(balls, blend, grid.position(x, y, z)) < 0.0f;
            both += (in_volume && in_skeleton) ? 1 : 0;
            either += (in_volume || in_skeleton) ? 1 : 0;
         }
      }
   }
   return (either > 0) ? static_cast<float>(both) / static_cast<float>(either) : 0.0f;
}

int insertSkeleton(Scene& scene, const NodeLibrary& library, int source_id, const Result& result)
{
   const NodeType* type = library.find("skeleton");
   const NodeType* add = library.findOperation(BooleanMode::Union, "sharp");
   SceneObject* source = scene.find(source_id);
   SceneObject* parent = scene.parentOf(source_id);
   if ((type == nullptr) || (add == nullptr) || (source == nullptr) || (parent == nullptr) || result.balls.empty())
   {
      return 0;
   }
   // the sculpt conversion already knows what of the original carries over to a replacement in its place
   const SceneObject placed = sculpt::sculptObjectFrom(*source, nullptr, library);
   SceneObject skeleton_object = scene.makeShape(*type, *add);
   skeleton_object.name = source->name + " skeleton";
   skeleton_object.operation = placed.operation;
   skeleton_object.transform = placed.transform;
   skeleton_object.modifiers = placed.modifiers;
   skeleton_object.material = placed.material;
   skeleton_object.shape.balls = result.balls;
   const int blend = type->parameterIndex("blend");
   if ((blend >= 0) && (blend < static_cast<int>(skeleton_object.shape.values.size())))
   {
      skeleton_object.shape.values[static_cast<std::size_t>(blend)].x = result.blend;
   }
   source->visible = false;
   int index = 0;
   while (parent->children[static_cast<std::size_t>(index)].id != source_id)
   {
      ++index;
   }
   return scene.insert(std::move(skeleton_object), parent->id, index + 1);
}
}  // namespace autoskeleton

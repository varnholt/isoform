#include "core/seamcounts.h"

#include <glm/geometric.hpp>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <limits>
#include <numbers>
#include <numeric>
#include <queue>
#include <utility>

namespace seamproto
{
namespace
{
constexpr int quartersOfFullTurn = 4;

/// \brief picks counts from the seam lengths alone. The two ends of a tube get the same one, also along a chain of tubes.
std::vector<int> countsByLength(const PartSurface& surface, const SeamNetwork& network, float targetEdge)
{
   std::vector<std::size_t> group(network.seams.size());
   std::iota(group.begin(), group.end(), std::size_t{0});
   for (const auto& region : network.regions)
   {
      if (isTube(network, region))
      {
         const std::size_t kept = group[region.outlines[0].front().seam];
         const std::size_t merged = group[region.outlines[1].front().seam];
         std::ranges::replace(group, merged, kept);
      }
   }

   std::vector<float> lengths;
   std::vector<float> lengthSum(group.size(), 0.0f);
   std::vector<int> members(group.size(), 0);
   for (std::size_t s = 0; s < group.size(); ++s)
   {
      lengths.push_back(seamLength(surface, network.seams[s]));
      lengthSum[group[s]] += lengths[s];
      ++members[group[s]];
   }
   std::vector<int> counts;
   for (std::size_t s = 0; s < group.size(); ++s)
   {
      const float averageLength = lengthSum[group[s]] / static_cast<float>(members[group[s]]);
      counts.push_back(evenSeamCount(surface, network.seams[s], targetEdge * lengths[s] / averageLength));
   }
   return counts;
}

/// \brief makes the opposite sides of all right-angled outlines add up to the same counts.
///
/// Every such outline has one balance along each of its two axes. A seam lies in at most two balances, one on each side of
/// it. So changing one seam mends one balance and moves the error on to the next, until it meets an opposite error or a
/// region that takes any count. The cheapest such chain is applied until nothing is left to mend.
class CountBalancer
{
public:
   CountBalancer(
      const SeamNetwork& network,
      const std::vector<std::vector<OutlineTurns>>& turnsByRegion,
      std::vector<float> wanted,
      std::vector<int> counts
   )
       : _wanted(std::move(wanted)), _counts(std::move(counts)), _entries(network.seams.size())
   {
      for (std::size_t r = 0; r < network.regions.size(); ++r)
      {
         for (std::size_t o = 0; o < turnsByRegion[r].size(); ++o)
         {
            if (!turnsByRegion[r][o].empty())
            {
               addBalances(network.regions[r].outlines[o], turnsByRegion[r][o]);
            }
         }
      }
      _errors.resize(_seamsByBalance.size(), 0);
      for (std::size_t s = 0; s < _entries.size(); ++s)
      {
         for (const auto& entry : _entries[s])
         {
            _seamsByBalance[entry.balance].push_back(s);
            _errors[entry.balance] += entry.sign * _counts[s];
         }
      }
   }

   std::vector<int> balance()
   {
      for (std::size_t b = 0; b < _errors.size(); ++b)
      {
         while ((_errors[b] != 0) && mendAlongChain(b, evenStep))
         {
         }
      }
      while (improveOnce())
      {
      }
      return _counts;
   }

private:
   static constexpr int evenStep = 2;

   struct Entry
   {
      std::size_t balance = 0;
      int sign = 1;  //!< which of the two opposite sides the seam is on
   };

   void addBalances(const std::vector<SeamUse>& outline, const OutlineTurns& turns)
   {
      int direction = 0;
      for (std::size_t k = 0; k < turns.size(); ++k)
      {
         direction = (direction + turns[k] + quartersOfFullTurn) % quartersOfFullTurn;
         const std::size_t balance = _seamsByBalance.size() + static_cast<std::size_t>(direction % 2);
         _entries[outline[k].seam].push_back({balance, direction < 2 ? 1 : -1});
      }
      _seamsByBalance.resize(_seamsByBalance.size() + 2);
   }

   /// \brief a balance whose error has to go up or down by one step.
   struct Need
   {
      std::size_t balance = 0;
      int sign = 1;
   };

   struct Link
   {
      std::size_t previous = 0;
      std::size_t seam = 0;
      int change = 0;
   };

   static std::size_t indexOf(Need need)
   {
      return 2 * need.balance + (need.sign > 0 ? 1 : 0);
   }

   static Need needAt(std::size_t index)
   {
      return {index / 2, index % 2 == 1 ? 1 : -1};
   }

   /// \brief whether a seam may have an odd count: between two balances, the outlines on both sides stay even anyway.
   bool mayBeOdd(std::size_t seam) const
   {
      return _entries[seam].size() == 2;
   }

   /// \brief how far a seam would be from its wanted count after a change, squared on a logarithmic scale.
   double costOf(std::size_t seam, int change) const
   {
      const int changed = _counts[seam] + change;
      const int fewest = mayBeOdd(seam) ? 1 : evenStep;
      const bool isAllowed = (changed >= fewest) && (mayBeOdd(seam) || (change % evenStep == 0));
      const double off = std::log(static_cast<double>(std::max(changed, 1)) / static_cast<double>(_wanted[seam]));
      return isAllowed ? off * off : std::numeric_limits<double>::infinity();
   }

   double totalCost() const
   {
      double total = 0.0;
      for (std::size_t s = 0; s < _counts.size(); ++s)
      {
         total += costOf(s, 0);
      }
      return total;
   }

   /// \brief moves one seam between two balances closer to its wanted count and lets a chain of others make up for it.
   /// Says whether a change made the counts better as a whole.
   bool improveOnce()
   {
      constexpr double clearGain = 1.0e-6;

      const double costBefore = totalCost();
      const auto countsBefore = _counts;
      const auto errorsBefore = _errors;
      for (std::size_t s = 0; s < _counts.size(); ++s)
      {
         const int change = static_cast<float>(_counts[s]) < _wanted[s] ? 1 : -1;
         if (_entries[s].empty() || !(costOf(s, change) < costOf(s, 0)))
         {
            continue;
         }
         apply(s, change);
         const bool isMended = mendAlongChain(_entries[s].front().balance, 1);
         if (isMended && (_errors == errorsBefore) && (totalCost() < costBefore - clearGain))
         {
            return true;
         }
         _counts = countsBefore;
         _errors = errorsBefore;
      }
      return false;
   }

   void apply(std::size_t seam, int change)
   {
      _counts[seam] += change;
      for (const auto& entry : _entries[seam])
      {
         _errors[entry.balance] += entry.sign * change;
      }
   }

   /// \brief takes one step off the error of a balance by the cheapest chain of seams, and says whether there was one.
   bool mendAlongChain(std::size_t balance, int step)
   {
      constexpr double unreached = std::numeric_limits<double>::infinity();

      const std::size_t start = indexOf({balance, _errors[balance] > 0 ? -1 : 1});
      std::vector<double> costs(2 * _errors.size(), unreached);
      std::vector<Link> links(costs.size());
      using Open = std::pair<double, std::size_t>;
      std::priority_queue<Open, std::vector<Open>, std::greater<>> open;
      costs[start] = 0.0;
      open.emplace(0.0, start);

      double cheapest = unreached;
      Link last;
      while (!open.empty() && (open.top().first < cheapest))
      {
         const auto [cost, index] = open.top();
         open.pop();
         if (cost > costs[index])
         {
            continue;
         }
         const Need need = needAt(index);
         if ((index != start) && (_errors[need.balance] * need.sign < 0))
         {
            // The chain has reached an error that it mends by ending here.
            cheapest = cost;
            last = links[index];
            break;
         }
         for (const std::size_t seam : _seamsByBalance[need.balance])
         {
            const auto& entries = _entries[seam];
            const std::size_t here = entries[0].balance == need.balance ? 0 : 1;
            const int change = step * need.sign * entries[here].sign;
            const double nextCost = cost + costOf(seam, change);
            if (nextCost == unreached)
            {
               continue;
            }
            if (entries.size() == 1)
            {
               if (nextCost < cheapest)
               {
                  cheapest = nextCost;
                  last = {index, seam, change};
               }
               continue;
            }
            // The other side of the seam is moved as well, and has to be moved back by the next seam.
            const Entry& other = entries[1 - here];
            const std::size_t next = indexOf({other.balance, other.sign * change > 0 ? -1 : 1});
            const bool endsAtError = _errors[other.balance] * other.sign * change < 0;
            if (endsAtError && (other.balance != need.balance))
            {
               if (nextCost < cheapest)
               {
                  cheapest = nextCost;
                  last = {index, seam, change};
               }
            }
            else if (nextCost < costs[next])
            {
               costs[next] = nextCost;
               links[next] = {index, seam, change};
               open.emplace(nextCost, next);
            }
         }
      }
      if (cheapest == unreached)
      {
         return false;
      }

      const int before = errorSum();
      const auto countsBefore = _counts;
      const auto errorsBefore = _errors;
      apply(last.seam, last.change);
      for (std::size_t index = last.previous; index != start; index = links[index].previous)
      {
         apply(links[index].seam, links[index].change);
      }
      // A chain that crosses itself may mend nothing. Taking it back keeps this from going round in circles.
      if (errorSum() >= before)
      {
         _counts = countsBefore;
         _errors = errorsBefore;
         return false;
      }
      return true;
   }

   int errorSum() const
   {
      return std::accumulate(_errors.begin(), _errors.end(), 0, [](int sum, int error) { return sum + std::abs(error); });
   }

   std::vector<float> _wanted;  //!< the counts that would give exactly the target edge length
   std::vector<int> _counts;
   std::vector<std::vector<Entry>> _entries;  //!< the balances each seam is part of
   std::vector<std::vector<std::size_t>> _seamsByBalance;
   std::vector<int> _errors;  //!< by how much one side of each balance has more edges than the other
};
}  // namespace

bool isTube(const SeamNetwork& network, const Region& region)
{
   const auto isOneClosedSeam = [&](const auto& outline) { return (outline.size() == 1) && network.seams[outline.front().seam].isClosed; };
   return (region.outlines.size() == 2) && region.hasNoHandle && std::ranges::all_of(region.outlines, isOneClosedSeam);
}

std::vector<OutlineTurns> cornerTurns(const SeamNetwork& network, const Region& region, const RegionMesh& mesh)
{
   std::vector<double> angles(mesh.positions.size(), 0.0);
   for (const auto& triangle : mesh.triangles)
   {
      for (std::size_t i = 0; i < 3; ++i)
      {
         const glm::vec3 a = mesh.positions[triangle[(i + 1) % 3]] - mesh.positions[triangle[i]];
         const glm::vec3 b = mesh.positions[triangle[(i + 2) % 3]] - mesh.positions[triangle[i]];
         angles[triangle[i]] += std::atan2(glm::length(glm::cross(a, b)), glm::dot(a, b));
      }
   }

   std::vector<OutlineTurns> result;
   for (std::size_t o = 0; o < region.outlines.size(); ++o)
   {
      OutlineTurns turns;
      std::size_t start = 0;
      for (const auto& use : region.outlines[o])
      {
         const double quarters = angles[mesh.outlines[o][start]] / (0.5 * std::numbers::pi);
         turns.push_back(2 - static_cast<int>(std::lround(quarters)));
         const auto& seam = network.seams[use.seam];
         start += seam.vertices.size() - (seam.isClosed ? 0 : 1);
      }
      const bool hasRightAngles = std::ranges::all_of(turns, [](int turn) { return std::abs(turn) <= 1; });
      const bool goesRoundOnce = std::abs(std::accumulate(turns.begin(), turns.end(), 0)) == quartersOfFullTurn;
      result.push_back(hasRightAngles && goesRoundOnce ? turns : OutlineTurns{});
   }
   return result;
}

bool isAroundLattice(const OutlineTurns& turns)
{
   return std::accumulate(turns.begin(), turns.end(), 0) == quartersOfFullTurn;
}

std::vector<int> chooseSeamCounts(
   const PartSurface& surface,
   const SeamNetwork& network,
   const std::vector<std::vector<OutlineTurns>>& turnsByRegion,
   float targetEdge
)
{
   std::vector<float> wanted;
   for (const auto& seam : network.seams)
   {
      wanted.push_back(seamLength(surface, seam) / targetEdge);
   }
   return CountBalancer(network, turnsByRegion, std::move(wanted), countsByLength(surface, network, targetEdge)).balance();
}
}  // namespace seamproto

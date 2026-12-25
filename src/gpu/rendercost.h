#ifndef RENDERCOST_H
#define RENDERCOST_H

#include <string>
#include <vector>

#include "core/scene.h"
#include "gpu/viewportrenderer.h"

/// \brief how much of a view's drawing one part took.
struct PartCost
{
   int id = 0;
   std::string name;
   float share = 0.0f;       //!< of all part computations in the view, 0..1
   float time_share = 0.0f;  //!< of the GPU time all parts took, 0..1; measured, so it varies a little between runs
};

namespace rendercost
{
/// \brief returns scene code that counts its work for the render cost heat map (COST_VIEW), from plain scene code.
std::string costViewCode(const std::string& code);

/// \brief turns the counts of a frame (ViewportRenderer::readCostPerPart) into shares per part, most expensive first.
/// Parts never computed are left out. Without a GPU clock (OpenGL 4.1, browsers) every time share is 0.
std::vector<PartCost> partCosts(const Scene& scene, const std::vector<PartComputations>& counts);

/// \brief sums the cost per part by the scene's top-level objects, most expensive first.
std::vector<PartCost> sumByTopPart(const Scene& scene, const std::vector<PartCost>& parts);
}  // namespace rendercost

#endif  // RENDERCOST_H

#pragma once
#include <expected>
#include <string>

#include "core/seamnetwork.h"
#include "core/seamproto.h"

namespace seamproto
{
/// \brief lays out quads for the parts of any closed surface, with one edge count per seam that both sides use.
///
/// Each region between the seams has to be a disc, a tube between two closed seams, or a right-angled face with holes. For
/// anything else the result says
/// what is not supported.
std::expected<Layout, std::string> layOutParts(const PartSurface& surface, float creaseAngle, float targetEdge);
}  // namespace seamproto

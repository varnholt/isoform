#ifndef FIRSTSTEPS_H
#define FIRSTSTEPS_H

#include <array>

#include "core/nodelibrary.h"
#include "core/scene.h"

/// \brief the lessons of the editor's First steps guide and how it notices that one was done.
namespace firststeps
{
enum class Step
{
   AddBox,
   Resize,
   CutHole,
   Move,
   Material,
   Light,
   Export,
};

constexpr std::array steps{Step::AddBox, Step::Resize, Step::CutHole, Step::Move, Step::Material, Step::Light, Step::Export};

/// \brief returns true when the scene changed the way the step asks for since it began.
///
/// Any shape, size or light counts, not only the one the text suggests. Export changes no scene, so it is never true.
bool isDone(Step step, const Scene& before, const Scene& now, const NodeLibrary& library);
}  // namespace firststeps

#endif  // FIRSTSTEPS_H

#ifndef DEFAULTSCENE_H
#define DEFAULTSCENE_H

#include "core/nodelibrary.h"
#include "core/scene.h"

/// \brief returns the scene shown on first start: a small model that shows booleans, blends and the modifier stack.
/// Node types missing from the library are skipped.
Scene makeDefaultScene(const NodeLibrary& library);

#endif  // DEFAULTSCENE_H

#ifndef UVLAYOUTIMAGE_H
#define UVLAYOUTIMAGE_H

#include "asset/autounwrap.h"
#include "asset/mapbake.h"

/// \brief draws the charts of an Auto Unwrap as they lie in the texture, \p size pixels square, each triangle coloured
/// by its stretch like the viewport's surface checker: green is true to size, red stretched, blue squeezed; chart
/// outlines are drawn dark.
BakedImage drawUvLayout(const AutoUnwrapResult& result, int size);

#endif  // UVLAYOUTIMAGE_H

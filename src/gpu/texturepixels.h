#ifndef TEXTUREPIXELS_H
#define TEXTUREPIXELS_H

#include <vector>

/// \brief returns a texture's level 0 as RGBA bytes, rows from the bottom up as OpenGL stores them. Needs a current
/// OpenGL context and waits until the GPU has drawn the texture.
std::vector<unsigned char> readTextureRgba(unsigned int texture, int width, int height);

#endif  // TEXTUREPIXELS_H

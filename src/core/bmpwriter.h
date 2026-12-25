#ifndef BMPWRITER_H
#define BMPWRITER_H

#include <filesystem>
#include <vector>

/// \brief writes pixels to a 24-bit BMP file; returns false when the file could not be written.
/// The pixels are RGB (channels 3) or RGBA (channels 4; alpha is dropped), rows from the bottom up as OpenGL returns
/// them, which is also the order BMP stores them in.
bool writeBmp(const std::filesystem::path& path, int width, int height, const std::vector<unsigned char>& pixels, int channels);

#endif  // BMPWRITER_H

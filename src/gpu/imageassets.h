#ifndef IMAGEASSETS_H
#define IMAGEASSETS_H

#include <filesystem>
#include <string>
#include <vector>

struct ImageSize
{
   int width = 0;
   int height = 0;
};

struct ImagePixels
{
   int width = 0;
   int height = 0;
   std::vector<unsigned char> rgba;
};

/// \brief reads image dimensions without decoding its pixels.
bool imageSize(const std::filesystem::path& path, ImageSize& size, std::string& error);

/// \brief loads an image as bottom-up RGBA8 pixels for OpenGL texture upload.
bool loadImagePixels(const std::filesystem::path& path, ImagePixels& image, std::string& error);

#endif  // IMAGEASSETS_H

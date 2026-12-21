#pragma once
#include <string>
#include <vector>

struct ImagePixels
{
   int width = 0, height = 0;
   std::vector<unsigned char> rgba;
};

ImagePixels decodePixels(const std::string& bytes);

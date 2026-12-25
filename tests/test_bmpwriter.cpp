#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <vector>

#include "check.h"
#include "core/bmpwriter.h"

namespace
{
std::vector<unsigned char> fileBytes(const std::filesystem::path& path)
{
   std::ifstream file(path, std::ios::binary);
   return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}
}  // namespace

// snapshots hand over RGB, the GPU checks RGBA: both must give the same file, with padded blue-green-red rows
TEST_CASE(bmpFromRgbAndRgbaIsTheSame)
{
   const std::vector<unsigned char> rgb = {10, 20, 30, 40, 50, 60};
   const std::vector<unsigned char> rgba = {10, 20, 30, 255, 40, 50, 60, 255};
   const auto folder = std::filesystem::temp_directory_path();
   CHECK(writeBmp(folder / "isoform_test_rgb.bmp", 2, 1, rgb, 3));
   CHECK(writeBmp(folder / "isoform_test_rgba.bmp", 2, 1, rgba, 4));
   const auto from_rgb = fileBytes(folder / "isoform_test_rgb.bmp");
   const auto from_rgba = fileBytes(folder / "isoform_test_rgba.bmp");
   std::filesystem::remove(folder / "isoform_test_rgb.bmp");
   std::filesystem::remove(folder / "isoform_test_rgba.bmp");

   CHECK(from_rgb == from_rgba);
   const std::vector<unsigned char> row = {30, 20, 10, 60, 50, 40, 0, 0};  // 6 bytes of pixels, padded to 8
   CHECK(from_rgb.size() == 54 + row.size());
   CHECK((from_rgb.size() == 62) && std::equal(row.begin(), row.end(), from_rgb.begin() + 54));
}

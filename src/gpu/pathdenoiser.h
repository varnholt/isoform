#ifndef PATHDENOISER_H
#define PATHDENOISER_H

#include <array>
#include <functional>
#include <glm/vec2.hpp>
#include <string>

#include "gpu/shaderprogram.h"

/// \brief removes the grain of a high quality picture (shaders/pathfilter.glsl).
///
/// It keeps the light paths in two halves, with how much they vary in each pixel, and averages every pixel with those
/// around it that show the same thing within that noise. With more passes there is less noise to remove, so the result
/// closes in on the unfiltered picture.
///
/// Draw every pass of light into passFramebuffer() and call addPass(); then draw the passes of PATH_FEATURES (see
/// pathtrace.glsl) into featureFramebuffer(), all but the first with adding blending; then call filter(). All of it draws a fullscreen
/// triangle with the vertex array that is bound. Needs a current OpenGL context.
class PathDenoiser
{
public:
   static constexpr int least_passes = 8;     //!< fewer do not show how much a pixel varies
   static constexpr int feature_passes = 16;  //!< enough for smooth edges in the features

   PathDenoiser() = default;
   ~PathDenoiser();
   PathDenoiser(const PathDenoiser&) = delete;
   PathDenoiser& operator=(const PathDenoiser&) = delete;

   /// \brief builds the programs and empty textures for a picture of this size.
   bool initialize(const glm::ivec2& size, std::string& error);

   /// \brief returns the framebuffer that takes one pass of light, as pathtrace.glsl writes it, without blending.
   unsigned int passFramebuffer() const;

   /// \brief adds the light just drawn to its half. Changes the bound framebuffer, program and blending.
   void addPass(int pass);

   /// \brief returns the framebuffer the features are added up in; the first pass has to replace what it holds.
   unsigned int featureFramebuffer() const;

   /// \brief filters the picture and returns the texture with its linear light (alpha 1); it belongs to this object.
   /// Changes the bound framebuffer, program, blending and the first texture units.
   /// \param draw draws a fullscreen triangle in pieces short enough for the graphics driver
   unsigned int filter(float exposure, const std::function<void()>& draw);

private:
   static constexpr std::size_t half_count = 2;
   static constexpr std::size_t feature_count = 3;

   /// \brief the sums over one half of the passes
   struct Half
   {
      unsigned int sum = 0;
      unsigned int squares = 0;
      unsigned int framebuffer = 0;
   };

   unsigned int createTexture();
   unsigned int createFramebuffer(const unsigned int* textures, int count);

   glm::ivec2 _size{0};
   ShaderProgram _accumulate;
   ShaderProgram _prepare;
   ShaderProgram _filter;
   unsigned int _pass_light = 0;
   unsigned int _pass_framebuffer = 0;
   std::array<Half, half_count> _halves;
   std::array<unsigned int, feature_count> _features{};
   unsigned int _feature_framebuffer = 0;
   std::array<unsigned int, half_count> _compared{};
   unsigned int _compared_framebuffer = 0;
   unsigned int _result = 0;
   unsigned int _result_framebuffer = 0;
};

#endif  // PATHDENOISER_H

#ifndef REFINEMENTMASK_H
#define REFINEMENTMASK_H

#include <glm/vec2.hpp>
#include <string>

#include "gpu/shaderprogram.h"

/// \brief the pixels of a still view that more smoothing samples can change. After the first sample, mark() keeps
/// the pixels whose colour or object differs from a neighbour's; after a few more, narrow() drops those whose samples
/// all came out alike, and later those that look through glass. Later samples are shaded only there, so a view
/// converges in a fraction of the time. Holds a stencil image of the scene image's size and a copy of the first sample;
/// one per view.
///
/// What is left after narrow() is mostly edges: thin lines of pixels spread over the image. The GPU shades pixels in
/// groups that take as long as their costliest member, so shading them in place still cost a good part of a full
/// image. narrow() therefore also lists them, and the remaining samples are shaded for the list, side by side in an
/// image of their own (listedFramebuffer), then put back in place by resolve(). Before narrow() too many pixels are
/// marked for that to pay: they are shaded in place, between begin() and end().
class RefinementMask
{
public:
   /// \brief after this many samples narrow() drops the pixels whose samples all came out alike
   static constexpr int settling_samples = 4;
   /// \brief after this many samples narrow() drops the pixels that look through glass
   static constexpr int glass_samples = 8;
   /// \brief the shader storage binding of the list, as the viewport shader reads it
   static constexpr unsigned int list_binding = 2;

   /// \brief the programs every mask of a renderer shares
   struct Programs
   {
      ShaderProgram mark;     //!< finds the pixels to refine
      ShaderProgram list;     //!< lists the marked pixels
      ShaderProgram resolve;  //!< puts a listed sample back in place
   };

   /// \brief builds the shared programs.
   static bool buildPrograms(Programs& programs, std::string& error);

   /// \brief gives the mask the scene image's size and attaches its stencil to the scene framebuffer.
   void resize(unsigned int scene_framebuffer, const glm::ivec2& size);

   /// \brief marks the pixels to refine, from the first sample's colour and pick images, and keeps a copy of the
   /// colour. Binds its own framebuffer.
   void mark(const Programs& programs, unsigned int scene_color, unsigned int scene_pick);

   /// \brief after settling_samples samples, unmarks the pixels whose average is still their first sample (and their
   /// neighbours'); after glass_samples, the pixels that look through glass; then lists the rest. Otherwise does
   /// nothing. Binds its own framebuffer when it draws.
   /// \param samples how many samples the scene colour averages
   void narrow(const Programs& programs, unsigned int scene_color, int samples);

   /// \brief returns copies of the first sample's colour and pick images, made by mark().
   unsigned int firstColor() const;
   unsigned int firstPick() const;

   /// \brief returns true once narrow() listed the marked pixels; until mark() starts again.
   bool isListed() const;

   /// \brief limits drawing into the scene framebuffer to the marked pixels and blends into the running average as
   /// sample number `sample`, until end().
   static void begin(int sample);
   static void end();

   /// \brief returns the framebuffer a later sample is shaded into for the listed pixels: the fragment at place i of
   /// the image, row by row, shades the pixel at place i of the list (bound at list_binding by bindList).
   unsigned int listedFramebuffer() const;

   /// \brief binds the list for the viewport shader.
   void bindList() const;

   /// \brief blends the sample shaded into listedFramebuffer into the scene colour, as sample number `sample` of the
   /// running average. Leaves the scene framebuffer bound.
   void resolve(const Programs& programs, unsigned int scene_framebuffer, int sample);

   void release();

private:
   void drawPass(const ShaderProgram& program, int stage, unsigned int stencil_operation);
   void listMarked(const Programs& programs);

   unsigned int _stencil = 0;
   unsigned int _first_color = 0;  //!< the first sample, for narrow() and the renderer
   unsigned int _first_pick = 0;
   unsigned int _framebuffer = 0;  //!< only the stencil, so the pass can read the scene images
   unsigned int _list = 0;         //!< the marked pixels: a count, then one entry per pixel
   unsigned int _index = 0;        //!< per pixel: its place in the list, where it is marked
   unsigned int _listed_color = 0;
   unsigned int _listed_framebuffer = 0;
   bool _listed = false;
   glm::ivec2 _size{0};
};

#endif  // REFINEMENTMASK_H

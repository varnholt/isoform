#ifndef REFINEMENTMASK_H
#define REFINEMENTMASK_H

#include <glm/vec2.hpp>
#include <string>

class ShaderProgram;

/// \brief the pixels of a still view that more smoothing samples can change. After the first sample, mark() keeps
/// the pixels whose colour or object differs from a neighbour's; after a few more, narrow() drops those whose samples
/// all came out alike, and later those that look through glass. Later samples are drawn only there (see begin), so a view converges in a
/// fraction of the time. Holds a stencil image of the scene image's size and a copy of the first sample; one per view.
class RefinementMask
{
public:
   /// \brief after this many samples narrow() drops the pixels whose samples all came out alike
   static constexpr int settling_samples = 4;
   /// \brief after this many samples narrow() drops the pixels that look through glass
   static constexpr int glass_samples = 8;

   /// \brief builds the program that finds the pixels to refine, shared by every mask of a renderer.
   static bool buildProgram(ShaderProgram& program, std::string& error);

   /// \brief gives the mask the scene image's size and attaches its stencil to the scene framebuffer.
   void resize(unsigned int scene_framebuffer, const glm::ivec2& size);

   /// \brief marks the pixels to refine, from the first sample's colour and pick images, and keeps a copy of the
   /// colour. Binds its own framebuffer.
   void mark(const ShaderProgram& program, unsigned int scene_color, unsigned int scene_pick);

   /// \brief after settling_samples samples, unmarks the pixels whose average is still their first sample (and their
   /// neighbours'); after glass_samples, the pixels that look through glass; otherwise does nothing. Binds its own
   /// framebuffer when it draws.
   /// \param samples how many samples the scene colour averages
   void narrow(const ShaderProgram& program, unsigned int scene_color, int samples);

   /// \brief returns copies of the first sample's colour and pick images, made by mark().
   unsigned int firstColor() const;
   unsigned int firstPick() const;

   /// \brief limits drawing into the scene framebuffer to the marked pixels, until end().
   static void begin();
   static void end();

   void release();

private:
   void drawPass(const ShaderProgram& program, int stage, unsigned int stencil_operation);

   unsigned int _stencil = 0;
   unsigned int _first_color = 0;  //!< the first sample, for narrow() and the renderer
   unsigned int _first_pick = 0;
   unsigned int _framebuffer = 0;  //!< only the stencil, so the pass can read the scene images
   glm::ivec2 _size{0};
};

#endif  // REFINEMENTMASK_H

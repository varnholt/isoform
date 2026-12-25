#ifndef DISTANCEBAKE_H
#define DISTANCEBAKE_H

#include <cstddef>
#include <string>

#include "core/bounds.h"
#include "core/shadergenerator.h"

/// \brief a stored copy of a scene's distance field on the GPU, so rays can read it at a fixed cost instead of
/// computing every part of the scene at every step.
///
/// A coarse grid covers the scene's box. Each coarse cell near a surface gets a brick: 9^3 samples in a 3D texture
/// atlas, read with the hardware's trilinear filter. The other cells store a bound on the distance inside them. The
/// viewport shader reads it through bakeddistance.glsl and computes the scene itself only near a surface.
/// Needs a current OpenGL 4.5 context with the functions loaded; destroy it before the context.
class DistanceBake
{
public:
   /// \brief what a bake took, for the command line and tests
   struct Statistics
   {
      float sample_spacing_mm = 0.0f;  //!< between neighbouring samples of a brick
      std::size_t bricks = 0;
      std::size_t coarse_cells = 0;
      float seconds = 0.0f;
   };

   DistanceBake();
   ~DistanceBake();
   DistanceBake(const DistanceBake&) = delete;
   DistanceBake& operator=(const DistanceBake&) = delete;

   /// \brief creates the GL objects. Until a bake succeeds, bind() tells shaders not to use the store.
   bool initialize(std::string& error);

   /// \brief samples the scene's distance field inside box (where every surface lies). Waits for the GPU.
   /// \param wait false: when the program for this scene code is still compiling in the background, returns false
   /// with an empty error at once; call again later
   /// \return false with a message when the scene code does not compile for the bake
   /// \param endless the scene goes on outside the box, so rays compute it there
   bool bake(const GeneratedScene& scene, const Bounds& box, bool wait, std::string& error, bool endless = false);

   /// \brief forgets the stored field; shaders compute the scene everywhere again.
   void clear();

   /// \brief returns true when a bake is stored.
   bool isFilled() const;

   /// \brief returns the numbers of the last bake.
   const Statistics& statistics() const;

   /// \brief binds the store for the viewport shader (uniform block 4, texture units 13 to 15).
   void bind() const;

private:
   struct Impl;
   Impl* _impl = nullptr;
};

#endif  // DISTANCEBAKE_H

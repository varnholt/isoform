#ifndef NAVIGATIONRESOLUTION_H
#define NAVIGATIONRESOLUTION_H

/// \brief picks the resolution the viewport draws at while the camera moves: as sharp as the GPU can draw within a
/// frame budget, from a quarter of the viewport's width up to all of it. A small scene orbits at full resolution, a
/// heavy one at less, so the view keeps moving smoothly. The scale moves in a few steps, and up only with some margin,
/// so the picture does not keep switching between two resolutions.
class NavigationResolution
{
public:
   /// \brief takes how long the GPU took for an image drawn while navigating.
   void measured(float milliseconds, int pixels);

   /// \brief returns the scale (of each side) to draw a viewport of this many pixels at, and keeps it for next time.
   float choose(int viewport_pixels);

private:
   float _milliseconds_per_pixel = 0.0f;  //!< 0 until measured
   int _step = -1;                        //!< index into the steps; -1 until chosen
};

#endif  // NAVIGATIONRESOLUTION_H

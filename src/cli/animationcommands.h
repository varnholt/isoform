#ifndef ANIMATIONCOMMANDS_H
#define ANIMATIONCOMMANDS_H

#include <glm/vec3.hpp>
#include <optional>
#include <string>
#include <vector>

#include "core/bounds.h"

class NodeLibrary;
class Scene;

/// \brief what `isoform_cli key` changes in a scene's animation.
struct KeyRequest
{
   int part = 0;                   //!< object id; 0 when only the duration or looping changes
   std::string target;             //!< see AnimationTrack::target
   std::vector<std::string> keys;  //!< "time:x" or "time:x,y,z", seconds and the value's units
   std::string interpolation;      //!< linear, smooth or step; empty keeps the track's
   std::optional<float> duration;  //!< seconds
   std::optional<bool> loop;
   std::optional<float> time_of_day;  //!< seconds since midnight at the start, for what follows the clock
   bool clear = false;                //!< removes the part's keys before adding new ones (all its tracks, or the target's)
};

/// \brief applies a key request to a scene.
/// \return an empty text, or what is wrong (then the scene may be partly changed)
std::string applyKeyRequest(Scene& scene, const NodeLibrary& library, const KeyRequest& request);

/// \brief where the camera of a command line Shadertoy export looks from.
struct ShadertoyCamera
{
   std::optional<glm::vec3> target;  //!< millimetres; nothing frames the scene's search box; without any value the scene's picture camera
   std::optional<float> distance;    //!< millimetres
   std::optional<float> yaw_degrees;
   std::optional<float> pitch_degrees;
};

enum class ShadertoyForm
{
   Quick,      //!< one Image tab with the quick shading
   PathTraced  //!< Buffer A in the given file, the Image tab beside it (see imageTabPath)
};

/// \brief writes a Shadertoy image tab for the scene; an animated scene plays with iTime.
/// \param bounds measured object boxes (see exportShadertoy), or nothing
/// \param scene_box the measured box around the scene, which the camera frames; without it the camera frames the box the
/// surface is searched in
/// \return an empty text, or what went wrong
std::string writeShadertoy(
   const Scene& scene,
   const NodeLibrary& library,
   const ShadertoyCamera& camera,
   const std::string& path,
   const ObjectBoundsMap* bounds = nullptr,
   const std::optional<Bounds>& scene_box = std::nullopt,
   ShadertoyForm form = ShadertoyForm::Quick
);

/// \brief reads a time of day ("10:08", "10:08:20.5", or "now" for this computer's clock) as seconds since midnight.
std::optional<float> timeOfDay(const std::string& text);

/// \brief reads a list of numbers separated by commas ("1.5,0,-2"), or nothing.
std::optional<std::vector<float>> numberList(const std::string& text);

#endif  // ANIMATIONCOMMANDS_H

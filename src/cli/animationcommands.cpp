#include "cli/animationcommands.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <glm/geometric.hpp>

#include "core/animation.h"
#include "core/colortext.h"
#include "core/samplingregion.h"
#include "core/scene.h"
#include "core/shadertoyexport.h"

namespace
{
// a camera this many times the search box's half diagonal away sees all of it
constexpr float framing_distance_factor = 1.2f;
// the measured box is tight, and the picture is wider than high: the camera stays further away from it
constexpr float measured_framing_distance_factor = 2.4f;
constexpr float min_framing_distance_mm = 50.0f;
}  // namespace

std::optional<std::vector<float>> numberList(const std::string& text)
{
   std::vector<float> numbers;
   std::size_t start = 0;
   while (start <= text.size())
   {
      const auto end = std::min(text.find(',', start), text.size());
      const auto part = text.substr(start, end - start);
      char* rest = nullptr;
      const float value = std::strtof(part.c_str(), &rest);
      if (part.empty() || (rest != part.c_str() + part.size()))
      {
         return std::nullopt;
      }
      numbers.push_back(value);
      start = end + 1;
   }
   return numbers;
}

std::optional<float> timeOfDay(const std::string& text)
{
   if (text == "now")
   {
      return static_cast<float>(geartrain::secondsSinceMidnight());
   }
   int hours = 0;
   int minutes = 0;
   float seconds = 0.0f;
   const int read = std::sscanf(text.c_str(), "%d:%d:%f", &hours, &minutes, &seconds);
   if ((read < 2) || (hours < 0) || (hours > 23) || (minutes < 0) || (minutes > 59) || !(seconds >= 0.0f) || (seconds >= 60.0f))
   {
      return std::nullopt;
   }
   return 3600.0f * static_cast<float>(hours) + 60.0f * static_cast<float>(minutes) + seconds;
}

std::string applyKeyRequest(Scene& scene, const NodeLibrary& library, const KeyRequest& request)
{
   Animation& animation = scene.animation;
   if (request.duration)
   {
      if (!(*request.duration >= Animation::min_duration))
      {
         return "the duration must be at least 0.1 s";
      }
      animation.duration = *request.duration;
   }
   animation.time_of_day = request.time_of_day.value_or(animation.time_of_day);
   if (request.loop)
   {
      animation.loop = *request.loop;
   }
   std::optional<Interpolation> interpolation;
   if (!request.interpolation.empty())
   {
      interpolation = interpolationFromName(request.interpolation);
      if (!interpolation)
      {
         return "unknown interpolation \"" + request.interpolation + "\" (linear, smooth, step)";
      }
   }
   if (request.part == 0)
   {
      return (request.keys.empty() && !request.clear) ? std::string() : "keys need --part";
   }
   if (request.clear && request.target.empty())
   {
      animation::removeKeys(animation, request.part, std::nullopt);
   }
   if (request.target.empty())
   {
      return request.keys.empty() ? std::string() : "keys need --target";
   }
   if (const auto problem = animation::checkTarget(scene, library, request.part, request.target); !problem.empty())
   {
      return problem;
   }
   if (request.clear)
   {
      std::erase_if(
         animation.tracks,
         [&](const AnimationTrack& track) { return (track.object_id == request.part) && (track.target == request.target); }
      );
   }

   int components = 3;
   SceneObject* object = scene.find(request.part);
   animation::targetValue(*object, request.target, library, &components);
   for (const auto& text : request.keys)
   {
      const auto colon = text.find(':');
      const auto time = (colon == std::string::npos) ? std::nullopt : numberList(text.substr(0, colon));
      auto value = (colon == std::string::npos) ? std::nullopt : numberList(text.substr(colon + 1));
      if (!value && (colon != std::string::npos) && (components == 3))
      {
         // a colour key may be written as in a colour picker: "1:#ff8800", "1:srgb:255,136,0" or "1:linear:0.6,0.2,0"
         if (const auto color = colortext::parseColor(text.substr(colon + 1)))
         {
            value = std::vector<float>{color->r, color->g, color->b};
         }
      }
      if (!time || (time->size() != 1) || ((*time)[0] < 0.0f) || !value ||
          ((value->size() != 1) && (value->size() != static_cast<std::size_t>(components))))
      {
         return "a key is time:value with " + std::to_string(components) +
                " number(s), e.g. 1.5:" + ((components == 1) ? std::string("20") : std::string("0,10,20 (a colour also 1.5:#ff8800)")) +
                "; got \"" + text + "\"";
      }
      glm::vec3 key(0.0f);
      for (int i = 0; i < components; ++i)
      {
         key[i] = (value->size() == 1) ? (*value)[0] : (*value)[static_cast<std::size_t>(i)];
      }
      animation::setKey(animation, request.part, request.target, (*time)[0], key, interpolation.value_or(Interpolation::Smooth));
   }
   if (interpolation)
   {
      for (AnimationTrack& track : animation.tracks)
      {
         if ((track.object_id == request.part) && (track.target == request.target))
         {
            track.interpolation = *interpolation;
         }
      }
   }
   return {};
}

std::string writeShadertoy(
   const Scene& scene,
   const NodeLibrary& library,
   const ShadertoyCamera& camera,
   const std::string& path,
   const ObjectBoundsMap* bounds,
   const std::optional<Bounds>& scene_box,
   ShadertoyForm form
)
{
   const Bounds search = scene_box.value_or(surfaceSearchBox(scene));
   const glm::vec3 centre = 0.5f * (search.min + search.max);
   const float radius = 0.5f * glm::length(search.max - search.min);
   ShadertoyOptions options;
   options.camera_target = camera.target.value_or(centre);
   const float factor = scene_box ? measured_framing_distance_factor : framing_distance_factor;
   options.camera_distance = camera.distance.value_or(std::max(factor * radius, min_framing_distance_mm));
   options.camera_yaw_degrees = camera.yaw_degrees.value_or(options.camera_yaw_degrees);
   options.camera_pitch_degrees = camera.pitch_degrees.value_or(options.camera_pitch_degrees);
   const bool camera_given = camera.target || camera.distance || camera.yaw_degrees || camera.pitch_degrees;
   if (const auto saved = cameraAt(scene.animation.camera, 0.0f); saved && !camera_given)
   {
      lookThrough(options, *saved);
   }
   std::string code;
   if (form == ShadertoyForm::PathTraced)
   {
      const auto tabs = exportPathTracedShadertoy(scene, library, options, bounds);
      if (!tabs)
      {
         return "a scene with water cannot be path traced on Shadertoy; leave out --path-trace";
      }
      const auto image_path = imageTabPath(path);
      std::ofstream image(image_path, std::ios::binary);
      image << tabs->image;
      image.close();
      if (!image)
      {
         return "could not write " + image_path.string();
      }
      code = tabs->buffer_a;
   }
   else
   {
      code = exportShadertoy(scene, library, options, bounds);
   }
   std::ofstream file(path, std::ios::binary);
   file << code;
   file.close();
   return file ? std::string() : ("could not write " + path);
}

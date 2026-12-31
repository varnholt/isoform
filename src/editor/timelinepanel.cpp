#include "editor/timelinepanel.h"

#include <IconsFontAwesome6.h>
#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <optional>
#include <string>

#include "core/animation.h"
#include "editor/editorcontext.h"
#include "editor/editorextensions.h"
#include "editor/theme.h"
#include "editor/widgets.h"

namespace
{
constexpr float frames_per_second = 30.0f;  // scrubbing lands on whole frames, so keys sit on a tidy grid
constexpr float bar_height = 26.0f;
constexpr float key_size = 5.0f;
constexpr float time_field_width = 64.0f;
constexpr float duration_field_width = 90.0f;
constexpr float interpolation_width = 110.0f;
constexpr float label_spacing_pixels = 60.0f;  // tick labels at least this far apart
constexpr float status_min_width = 120.0f;     // a status line narrower than this goes to the next row
constexpr float min_bar_width = 60.0f;

/// \brief what the timeline keeps between frames.
class Timeline
{
public:
   void draw(EditorContext& context)
   {
      Document& document = context.document;
      Scene& scene = document.scene();
      Animation& animation = scene.animation;
      bool show = followDocument(document);
      _playing = _playing && context.animation_playing;  // closing the Timeline stops it
      show = advance(animation) || show;

      // The first row is about the whole animation, the second about the selected object's keys. Length and Loop
      // join the first row while the time bar keeps a usable width there, and move to the second otherwise.
      drawTransport(animation, show);
      ImGui::SameLine();
      const float spacing = ImGui::GetStyle().ItemSpacing.x;
      const float time_field_reserve = theme::px(time_field_width) + spacing;
      const float duration_reserve = durationWidth() + spacing;
      const bool duration_on_first_row =
         (ImGui::GetContentRegionAvail().x - time_field_reserve - duration_reserve) >= theme::px(min_bar_width);
      show = drawBar(context, animation, time_field_reserve + (duration_on_first_row ? duration_reserve : 0.0f)) || show;
      ImGui::SameLine();
      show = drawTimeField(animation) || show;
      if (duration_on_first_row)
      {
         show = drawDuration(context, animation) || show;
      }

      const int id = document.primary();
      SceneObject* object = (id > 0) ? scene.find(id) : nullptr;
      if (object == nullptr)
      {
         _baseline.reset();
      }
      else if (!_baseline || (_baseline->id != id))
      {
         takeBaseline(*object);
      }

      ImGui::BeginDisabled(object == nullptr);
      constexpr const char* set_key_label = ICON_FA_KEY "  Set key";
      constexpr const char* delete_key_label = ICON_FA_ERASER "  Delete key";
      if (ImGui::Button(set_key_label))
      {
         setKeys(context, *object);
      }
      widgets::tooltip(
         "Key the selected object at this time: its moved, turned or scaled transform, every value you changed since the\n"
         "time last moved (shape, modifiers, a Skeleton's joint turns), and everything of it that is animated already.\n"
         "With nothing changed and nothing animated yet it keys position, rotation and scale.\n"
         "Gears and hands turn with their driver: key the Turn of the first wheel of the train."
      );
      widgets::sameLineIfFits(widgets::buttonWidth(delete_key_label));
      const bool on_key = (object != nullptr) && hasKeyAt(animation, object->id, sceneTime(animation));
      ImGui::BeginDisabled(!on_key);
      if (ImGui::Button(delete_key_label))
      {
         animation::removeKeys(animation, object->id, sceneTime(animation));
         document.touch();
         show = true;
      }
      ImGui::EndDisabled();
      widgets::tooltip("Remove the selected object's keys at this time");
      widgets::sameLineIfFits(theme::px(interpolation_width));
      show = drawInterpolation(context, animation, object) || show;
      ImGui::EndDisabled();

      if (!duration_on_first_row)
      {
         show = drawDuration(context, animation) || show;
      }
      widgets::sameLineIfFits(theme::px(status_min_width));
      drawStatus(scene, object);

      widgets::growDockedWindowToFitContents();

      context.animation_playing = _playing;
      if (show)
      {
         showTime(context);
      }
   }

private:
   /// \brief starts over after New and Open, and shows the time again after undo and redo.
   bool followDocument(const Document& document)
   {
      bool changed = false;
      if (document.generation() != _generation)
      {
         _generation = document.generation();
         _time = 0.0f;
         _playing = false;
         changed = true;
      }
      if (document.historyRevision() != _history)
      {
         _history = document.historyRevision();
         changed = true;
      }
      return changed;
   }

   /// \brief moves the time on while playing.
   bool advance(const Animation& animation)
   {
      const double now = ImGui::GetTime();
      const float step = static_cast<float>(now - _last_tick);
      _last_tick = now;
      if (!_playing)
      {
         return false;
      }
      const float duration = std::max(animation.duration, Animation::min_duration);
      _time += step;
      if (_time >= duration)
      {
         if (animation.loop)
         {
            _time = std::fmod(_time, duration);
         }
         else
         {
            _time = duration;
            _playing = false;
         }
      }
      return true;
   }

   float sceneTime(const Animation& animation) const
   {
      return std::clamp(_time, 0.0f, std::max(animation.duration, Animation::min_duration));
   }

   /// \brief sets every animated value to the shown time, without an undo step.
   void showTime(EditorContext& context)
   {
      Document& document = context.document;
      if (!document.scene().animation.tracks.empty())
      {
         const float time = sceneTime(document.scene().animation);
         document.showWithoutUndo(
            [&](Scene& scene)
            {
               animation::apply(scene, context.library, time);
               if (context.live_clock)
               {
                  geartrain::showTime(scene, context.library, geartrain::secondsSinceMidnight());
               }
            }
         );
         context.animated_revision = document.revision();
      }
      if (SceneObject* object = document.scene().find(document.primary()))
      {
         takeBaseline(*object);
      }
   }

   void takeBaseline(const SceneObject& object)
   {
      _baseline = object;
      _baseline->children.clear();
   }

   void drawTransport(const Animation& animation, bool& show)
   {
      if (ImGui::Button(ICON_FA_BACKWARD_STEP))
      {
         _time = 0.0f;
         _playing = false;
         show = true;
      }
      widgets::tooltip("Go to the start");
      ImGui::SameLine();
      if (ImGui::Button(_playing ? ICON_FA_PAUSE : ICON_FA_PLAY))
      {
         _playing = !_playing;
         if (_playing && !animation.loop && (_time >= animation.duration))
         {
            _time = 0.0f;
         }
         _last_tick = ImGui::GetTime();
         show = true;
      }
      widgets::tooltip(_playing ? "Pause" : "Play the animation");
      ImGui::SameLine();
      if (ImGui::Button(ICON_FA_FORWARD_STEP))
      {
         _time = animation.duration;
         _playing = false;
         show = true;
      }
      widgets::tooltip("Go to the end");
   }

   /// \brief the time bar: seconds, every key of the scene as a faint tick, the selected object's keys as diamonds and
   /// the current time as a line. Click or drag to scrub. It fills the row except for the reserved width on its right.
   bool drawBar(EditorContext& context, const Animation& animation, float reserved)
   {
      const float width = std::max(ImGui::GetContentRegionAvail().x - reserved, theme::px(min_bar_width));
      const ImVec2 origin = ImGui::GetCursorScreenPos();
      const ImVec2 size{width, theme::px(bar_height)};
      ImGui::InvisibleButton("##time_bar", size);
      const float duration = std::max(animation.duration, Animation::min_duration);
      const auto x_of = [&](float time) { return origin.x + width * std::clamp(time / duration, 0.0f, 1.0f); };

      bool changed = false;
      if (ImGui::IsItemActive())
      {
         const float fraction = std::clamp((ImGui::GetIO().MousePos.x - origin.x) / width, 0.0f, 1.0f);
         const float time = std::round(fraction * duration * frames_per_second) / frames_per_second;
         if ((time != _time) || _playing)
         {
            _time = std::min(time, duration);
            _playing = false;
            changed = true;
         }
      }
      widgets::tooltip("Click or drag to move to another time");

      ImDrawList& draw = *ImGui::GetWindowDrawList();
      const ImVec2 end{origin.x + size.x, origin.y + size.y};
      draw.AddRectFilled(origin, end, theme::color(theme::colors().field_background), theme::px(3.0f));
      const float label_step = tickStep(duration, width);
      for (float tick = 0.0f; tick <= duration + 1e-4f; tick += label_step)
      {
         const float x = x_of(tick);
         draw.AddLine({x, end.y - theme::px(6.0f)}, {x, end.y}, theme::color(theme::colors().text_faint));
         char label[16];
         std::snprintf(label, sizeof(label), "%g", std::round(tick * 100.0f) / 100.0f);
         // the label of the last tick would stick out of the bar's end, under the time field, so it ends at the end
         const float label_x = std::min(x + theme::px(2.0f), end.x - ImGui::CalcTextSize(label).x - theme::px(2.0f));
         draw.AddText({label_x, origin.y + theme::px(1.0f)}, theme::color(theme::colors().text_faint), label);
      }
      const int selected = context.document.primary();
      for (const AnimationTrack& track : animation.tracks)
      {
         if (track.object_id == selected)
         {
            continue;
         }
         for (const AnimationKey& key : track.keys)
         {
            const float x = x_of(key.time);
            draw.AddLine({x, end.y - theme::px(10.0f)}, {x, end.y - theme::px(3.0f)}, theme::color(theme::colors().text_dim, 0.6f));
         }
      }
      const float centre_y = origin.y + size.y * 0.62f;
      for (const float time : animation::keyTimes(animation, selected))
      {
         const float x = x_of(time);
         const float r = theme::px(key_size);
         draw.AddQuadFilled(
            {x, centre_y - r}, {x + r, centre_y}, {x, centre_y + r}, {x - r, centre_y}, theme::color(theme::colors().warning)
         );
      }
      const float now = x_of(_time);
      draw.AddLine({now, origin.y}, {now, end.y}, theme::color(theme::colors().accent_hovered), theme::px(2.0f));
      return changed;
   }

   /// \brief seconds between labelled ticks, so labels do not crowd the bar.
   static float tickStep(float duration, float width)
   {
      for (const float step : {0.1f, 0.25f, 0.5f, 1.0f, 2.0f, 5.0f, 10.0f, 30.0f, 60.0f})
      {
         if (width * step / duration >= theme::px(label_spacing_pixels))
         {
            return step;
         }
      }
      return duration;
   }

   bool drawTimeField(const Animation& animation)
   {
      ImGui::SetNextItemWidth(theme::px(time_field_width));
      widgets::NumberSpec spec;
      spec.format = "%.2f s";
      spec.speed = 0.01f;
      spec.step = 1.0f / frames_per_second;
      spec.min_value = 0.0f;
      spec.max_value = std::max(animation.duration, Animation::min_duration);
      float time = _time;
      if (widgets::numberValue("##time", &time, 1, spec))
      {
         _time = time;
         _playing = false;
         return true;
      }
      widgets::tooltip("The time shown, in seconds");
      return false;
   }

   static bool hasKeyAt(const Animation& animation, int object_id, float time)
   {
      const auto times = animation::keyTimes(animation, object_id);
      return std::any_of(times.begin(), times.end(), [&](float key) { return std::abs(key - time) < animation::same_time; });
   }

   /// \brief keys what Set key promises: tracked values, changed values, or the whole transform.
   void setKeys(EditorContext& context, SceneObject& object)
   {
      Animation& animation = context.document.scene().animation;
      const float time = sceneTime(animation);
      SceneObject before = _baseline ? *_baseline : object;
      std::vector<std::pair<std::string, glm::vec3>> keys;
      std::vector<std::pair<std::string, glm::vec3>> starts;  // a new track starts with the value before the change
      const bool driven = (object.drive.kind != DriveKind::None);
      const bool has_driver = isPlacedByDriver(object.drive);
      const auto comes_from_driver = [&](const std::string& target)
      { return (driven && (target == "turn")) || (has_driver && ((target == "position") || (target == "rotation"))); };
      for (const auto& target : animation::targetsOf(object, context.library))
      {
         if (comes_from_driver(target))
         {
            continue;
         }
         const auto now = animation::targetValue(object, target, context.library);
         const auto was = animation::targetValue(before, target, context.library);
         if (!now)
         {
            continue;
         }
         const bool tracked = animation::findTrack(animation, object.id, target) != nullptr;
         const bool changed = was && (*was != *now);
         if (tracked || changed)
         {
            keys.emplace_back(target, *now);
            if (!tracked && was)
            {
               starts.emplace_back(target, *was);
            }
         }
      }
      if (keys.empty() && has_driver)
      {
         return;  // the status line says which wheel to key instead
      }
      if (keys.empty())
      {
         for (const auto* target : {"position", "rotation", "scale"})
         {
            keys.emplace_back(target, *animation::targetValue(object, target, context.library));
         }
      }
      // like 3ds Max's first key away from frame 0: the value before the change stays at the start
      if (time >= animation::same_time)
      {
         for (const auto& [target, value] : starts)
         {
            animation::setKey(animation, object.id, target, 0.0f, value, Interpolation::Smooth);
         }
      }
      for (const auto& [target, value] : keys)
      {
         animation::setKey(animation, object.id, target, time, value, Interpolation::Smooth);
      }
      context.document.touch();
      takeBaseline(object);
   }

   bool drawInterpolation(EditorContext& context, Animation& animation, const SceneObject* object)
   {
      AnimationTrack* first = nullptr;
      if (object != nullptr)
      {
         for (AnimationTrack& track : animation.tracks)
         {
            if (track.object_id == object->id)
            {
               first = &track;
               break;
            }
         }
      }
      ImGui::BeginDisabled(first == nullptr);
      ImGui::SetNextItemWidth(theme::px(interpolation_width));
      const Interpolation current = (first != nullptr) ? first->interpolation : Interpolation::Smooth;
      bool changed = false;
      if (ImGui::BeginCombo("##interpolation", interpolationName(current)))
      {
         for (const auto interpolation : {Interpolation::Smooth, Interpolation::Linear, Interpolation::Step})
         {
            if (ImGui::Selectable(interpolationName(interpolation), interpolation == current))
            {
               for (AnimationTrack& track : animation.tracks)
               {
                  if (track.object_id == object->id)
                  {
                     track.interpolation = interpolation;
                  }
               }
               context.document.touch();
               changed = true;
            }
         }
         ImGui::EndCombo();
      }
      ImGui::EndDisabled();
      widgets::tooltip("How the selected object moves between its keys: smooth eases in and out, linear keeps an even speed, step jumps");
      return changed;
   }

   static float lengthWidth()
   {
      return ImGui::CalcTextSize("Length").x + ImGui::GetStyle().ItemSpacing.x + theme::px(duration_field_width);
   }

   static float loopWidth()
   {
      return ImGui::GetFrameHeight() + ImGui::GetStyle().ItemInnerSpacing.x + ImGui::CalcTextSize("Loop").x;
   }

   /// \brief returns the width of Length, its field and Loop on one line.
   static float durationWidth()
   {
      return lengthWidth() + ImGui::GetStyle().ItemSpacing.x + loopWidth();
   }

   bool drawDuration(EditorContext& context, Animation& animation)
   {
      widgets::sameLineIfFits(lengthWidth());
      ImGui::AlignTextToFramePadding();
      ImGui::TextUnformatted("Length");
      ImGui::SameLine();
      ImGui::SetNextItemWidth(theme::px(duration_field_width));
      widgets::NumberSpec spec;
      spec.format = "%.2f s";
      spec.speed = 0.02f;
      spec.step = 0.5f;
      spec.min_value = Animation::min_duration;
      bool changed = widgets::numberValue("##duration", &animation.duration, 1, spec);
      widgets::tooltip("Length of the animation in seconds; the Shadertoy export plays the same length");
      widgets::sameLineIfFits(loopWidth());
      if (ImGui::Checkbox("Loop", &animation.loop))
      {
         changed = true;
      }
      widgets::tooltip("Start again at the end, in the editor and in the Shadertoy export");
      if (changed)
      {
         context.document.touch();
      }
      return changed;
   }

   static void drawStatus(const Scene& scene, const SceneObject* object)
   {
      const Animation& animation = scene.animation;
      if (object == nullptr)
      {
         widgets::fittedText(
            animation.tracks.empty() ? "Select an object, change it and press Set key to animate it." : "Select an object to key it."
         );
         return;
      }
      if (const SceneObject* driver = scene.find(object->drive.driver_id); hasDriver(object->drive) && (driver != nullptr))
      {
         widgets::fittedText(object->name + " is turned by " + driver->name + ": key the Turn of the first wheel.");
         return;
      }
      const auto times = animation::keyTimes(animation, object->id);
      if (times.empty())
      {
         widgets::fittedText(object->name + " has no keys.");
         return;
      }
      widgets::fittedText(object->name + ": " + std::to_string(times.size()) + ((times.size() == 1) ? " key time" : " key times"));
   }

   float _time = 0.0f;  //!< seconds from the start
   bool _playing = false;
   double _last_tick = 0.0;
   int _generation = -1;
   int _history = -1;
   std::optional<SceneObject> _baseline;  //!< the selected object as the time last showed it, without children
};
}  // namespace

namespace timelinepanel
{
void addTimelinePanel(EditorExtensions& extensions)
{
   auto timeline = std::make_shared<Timeline>();
   PanelExtension panel;
   panel.title = ICON_FA_CLOCK "  Timeline###timeline";
   panel.slot = DockSlot::Bottom;
   panel.draw = [timeline](EditorContext& context) { timeline->draw(context); };
   extensions.addPanel(std::move(panel));
}
}  // namespace timelinepanel

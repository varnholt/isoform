#include "editor/shadertoydialog.h"

#include <IconsFontAwesome6.h>
#include <imgui.h>

#include <cfloat>
#include <cmath>
#include <fstream>

#include "editor/filedialog.h"
#include "editor/theme.h"
#include "editor/widgets.h"

namespace
{
const char* const window_name = ICON_FA_CODE "  Shadertoy";
// narrow enough to sit beside the model at the right edge, where the Properties panel is
constexpr float dialog_width = 560.0f;
constexpr float dialog_height = 640.0f;
// Shadertoy's yaw 0 looks from -Y like a front view; the editor's yaw 0 looks from +X.
constexpr float shadertoy_yaw_offset_degrees = 90.0f;
constexpr float angle_speed = 0.5f;
constexpr int max_antialiasing = 4;
constexpr float code_rows = 14.0f;

bool allBoxesMeasured(const EditorContext& context)
{
   return context.scene_bounds && context.scene_bounds->isComplete();
}
}  // namespace

void ShadertoyDialog::open(const OrbitCamera& camera, const Scene& scene)
{
   _view = camera;
   useView();
   if (const auto saved = cameraAt(scene.animation.camera, 0.0f))
   {
      lookThrough(_options, *saved);
   }
   _open = true;
   _request_focus = true;
   _code_revision = -1;
   _status.clear();
}

void ShadertoyDialog::useView()
{
   _options.camera_target = _view.target;
   _options.camera_distance = _view.distance;
   _options.camera_yaw_degrees = _view.yaw_degrees + shadertoy_yaw_offset_degrees;
   _options.camera_pitch_degrees = _view.pitch_degrees;
   _options.view_degrees = ShadertoyOptions::default_view_degrees;
}

void ShadertoyDialog::regenerate(const EditorContext& context)
{
   const auto* bounds = context.scene_bounds ? &context.scene_bounds->objectBounds() : nullptr;
   const auto& scene = context.document.scene();
   const auto tabs = _path_traced ? exportPathTracedShadertoy(scene, context.library, _options, bounds) : std::nullopt;
   _code = tabs ? tabs->buffer_a : exportShadertoy(scene, context.library, _options, bounds);
   _image_code = tabs ? tabs->image : std::string();
   _code_revision = context.document.revision();
   _code_has_all_boxes = allBoxesMeasured(context);
}

void ShadertoyDialog::draw(EditorContext& context, float top)
{
   if (!_open)
   {
      return;
   }
   // A plain window at the right edge, not a dimming modal in the middle: the model stays in view behind it (#165).
   const ImGuiViewport* main = ImGui::GetMainViewport();
   ImGui::SetNextWindowPos({main->WorkPos.x + main->WorkSize.x, main->WorkPos.y + top}, ImGuiCond_Appearing, {1.0f, 0.0f});
   ImGui::SetNextWindowSize({theme::px(dialog_width), theme::px(dialog_height)}, ImGuiCond_Appearing);
   if (_request_focus)
   {
      ImGui::SetNextWindowFocus();
      _request_focus = false;
   }
   const bool visible = ImGui::Begin(window_name, &_open, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoDocking);
   if (!visible || !_open)
   {
      ImGui::End();
      return;
   }
   // the measured boxes let the code skip far parts and keep Twist and Taper from darkening the floor
   bool changed = (_code_revision != context.document.revision()) || (!_code_has_all_boxes && allBoxesMeasured(context));

   widgets::sectionHeading("Camera");
   if (const auto saved = cameraAt(context.document.scene().animation.camera, 0.0f); saved)
   {
      if (ImGui::Button("Picture camera"))
      {
         lookThrough(_options, *saved);
         changed = true;
      }
      widgets::tooltip("Looks through the camera saved in the scene for its pictures; the export starts with it");
      ImGui::SameLine();
      if (ImGui::Button("Current view"))
      {
         useView();
         changed = true;
      }
      widgets::tooltip("Looks from where the viewport looked when this window opened");
   }
   changed = widgets::lengthField("Target", &_options.camera_target.x, 3, context.settings.display_unit, -FLT_MAX, FLT_MAX) || changed;
   changed = widgets::lengthField("Distance", &_options.camera_distance, 1, context.settings.display_unit, 1.0f, FLT_MAX) || changed;
   widgets::rowLabel("Yaw / pitch");
   widgets::NumberSpec angles;
   angles.format = "%.1f\xc2\xb0";
   angles.speed = angle_speed;
   angles.step = stepSize(ParameterUnit::Angle, -FLT_MAX, FLT_MAX, 0.0f, widgets::stepSnap());
   changed = widgets::numberValue("##angles", &_options.camera_yaw_degrees, 2, angles) || changed;
   widgets::tooltip("Which way the camera looks: round the scene, and down from above");
   widgets::rowLabel("Mouse orbits");
   changed = ImGui::Checkbox("##orbit", &_options.orbit_with_mouse) || changed;
   widgets::tooltip("Dragging in the Shadertoy view turns the camera");
   widgets::rowLabel("Auto rotate");
   changed = ImGui::Checkbox("##rotate", &_options.auto_rotate) || changed;

   widgets::sectionHeading("Rendering");
   widgets::rowLabel("Antialiasing");
   widgets::NumberSpec samples;
   samples.format = "%.0f per side";
   samples.step = 1.0f;
   samples.min_value = 1.0f;
   samples.max_value = static_cast<float>(max_antialiasing);
   samples.slider = true;
   float antialiasing = static_cast<float>(_options.antialiasing);
   if (widgets::numberValue("##aa", &antialiasing, 1, samples))
   {
      _options.antialiasing = static_cast<int>(std::lround(antialiasing));
      changed = true;
   }
   widgets::tooltip("Samples per pixel side; 2 means 4 samples per pixel and costs four times the time");
   widgets::rowLabel("Ground shadow");
   changed = ImGui::Checkbox("##ground", &_options.ground_shadow) || changed;
   widgets::tooltip("A floor at Z = 0 that catches shadows");

   ImGui::BeginDisabled(context.document.scene().picture.water.enabled);
   widgets::rowLabel("Path traced");
   changed = ImGui::Checkbox("##path_traced", &_path_traced) || changed;
   widgets::tooltip(
      "Follows light like high quality pictures: the picture gets cleaner while it runs. Needs two tabs, Buffer A and Image. Not for "
      "scenes with water"
   );
   ImGui::EndDisabled();

   if (changed)
   {
      regenerate(context);
   }

   widgets::sectionHeading("Code");
   ImGui::InputTextMultiline(
      "##code", _code.data(), _code.size() + 1, {-FLT_MIN, ImGui::GetTextLineHeight() * code_rows}, ImGuiInputTextFlags_ReadOnly
   );
   if (_image_code.empty())
   {
      if (ImGui::Button(ICON_FA_COPY "  Copy to clipboard"))
      {
         ImGui::SetClipboardText(_code.c_str());
         _status = "Copied. Paste it into a new shader on shadertoy.com, replacing the Image tab.";
      }
   }
   else
   {
      if (ImGui::Button(ICON_FA_COPY "  Copy Buffer A"))
      {
         ImGui::SetClipboardText(_code.c_str());
         _status = "Copied. Add a Buffer A tab on shadertoy.com, paste it there and set its iChannel0 to Buffer A.";
      }
      ImGui::SameLine();
      if (ImGui::Button(ICON_FA_COPY "  Copy Image"))
      {
         ImGui::SetClipboardText(_image_code.c_str());
         _status = "Copied. Paste it into the Image tab and set its iChannel0 to Buffer A.";
      }
   }
   ImGui::SameLine();
   if (ImGui::Button(ICON_FA_FLOPPY_DISK "  Save .glsl..."))
   {
      if (const auto path = askForFileToSave(FileKind::ShaderCode, L"scene.glsl"))
      {
         std::ofstream file(*path, std::ios::binary);
         file << _code;
         bool saved = static_cast<bool>(file);
         if (!_image_code.empty())
         {
            std::ofstream image(imageTabPath(*path), std::ios::binary);
            image << _image_code;
            saved = saved && image;
         }
         _status = saved ? "Saved." : "Could not write the file.";
      }
   }
   ImGui::SameLine();
   if (ImGui::Button("Close"))
   {
      _open = false;
   }
   if (!_status.empty())
   {
      ImGui::TextColored(theme::colors().text_dim, "%s", _status.c_str());
   }
   ImGui::End();
}

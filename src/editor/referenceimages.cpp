#include "editor/referenceimages.h"

#include <imgui.h>
#include <imgui_stdlib.h>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <glm/geometric.hpp>

#include "editor/editorcontext.h"
#include "editor/filedialog.h"
#include "editor/orbitcamera.h"
#include "gpu/gl.h"

#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_BMP
#define STBI_MAX_DIMENSIONS 8192
#define STBI_NO_STDIO
#include <stb_image.h>

namespace
{
using Plane = ImageReference::Plane;
constexpr ViewPreset views[] = {ViewPreset::Front, ViewPreset::Left, ViewPreset::Top};
constexpr int max_pixels = 16 * 1024 * 1024;

std::string pathText(const std::filesystem::path& path)
{
   const auto text = path.u8string();
   return {text.begin(), text.end()};
}
}  // namespace

ReferenceImages::~ReferenceImages()
{
   for (const auto& t : _textures)
   {
      glDeleteTextures(1, &t.id);
   }
}

const ReferenceImages::Texture& ReferenceImages::texture(const ImageReference& ref)
{
   for (const auto& t : _textures)
   {
      if (t.bytes == ref.bytes)
      {
         return t;
      }
   }
   auto& t = _textures.emplace_back();
   t.bytes = ref.bytes;
   if (!ref.bytes || ref.bytes->size() > ImageReference::max_bytes)
   {
      return t;
   }
   const auto* data = reinterpret_cast<const stbi_uc*>(ref.bytes->data());
   const auto length = static_cast<int>(ref.bytes->size());
   int w = 0, h = 0, channels = 0;
   if (!stbi_info_from_memory(data, length, &w, &h, &channels) || w <= 0 || h <= 0 || w > max_pixels / h)
   {
      return t;
   }
   auto* pixels = stbi_load_from_memory(data, length, &w, &h, &channels, 4);
   if (!pixels)
   {
      return t;
   }
   t.aspect = static_cast<float>(w) / h;
   glCreateTextures(GL_TEXTURE_2D, 1, &t.id);
   glTextureStorage2D(t.id, 1, GL_RGBA8, w, h);
   glTextureSubImage2D(t.id, 0, 0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
   glTextureParameteri(t.id, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
   glTextureParameteri(t.id, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
   glTextureParameteri(t.id, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
   glTextureParameteri(t.id, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
   stbi_image_free(pixels);
   return t;
}

void ReferenceImages::controls(EditorContext& context, OrbitCamera& camera, float viewport_aspect)
{
   auto& doc = context.document;
   auto& refs = doc.scene().references;
   if (_generation != doc.generation())
   {
      _generation = doc.generation();
      _selected = 0;
      _error.clear();
   }
   std::erase_if(
      _textures,
      [&](const Texture& t)
      {
         for (const auto& ref : refs)
         {
            if (ref.bytes == t.bytes)
            {
               return false;
            }
         }
         glDeleteTextures(1, &t.id);
         return true;
      }
   );
   if (!context.show_references)
   {
      return;
   }
   ImGui::SetNextWindowSize({410, 420}, ImGuiCond_FirstUseEver);
   if (!ImGui::Begin("Image references", &context.show_references))
   {
      ImGui::End();
      return;
   }
   bool add = false;
#ifdef _WIN32
   if (ImGui::Button("Browse..."))
   {
      if (auto file = askForFileToOpen(FileKind::Image))
      {
         _path = pathText(*file);
         add = true;
      }
   }
   ImGui::SameLine();
#endif
   ImGui::SetNextItemWidth(-ImGui::GetFrameHeight() * 2.5f);
   add |= ImGui::InputTextWithHint("##path", "PNG, JPEG or BMP path", &_path, ImGuiInputTextFlags_EnterReturnsTrue);
   ImGui::SameLine();
   if (ImGui::Button("Add") || add)
   {
      const auto path = std::filesystem::path(std::u8string(_path.begin(), _path.end()));
      std::ifstream file(path, std::ios::binary | std::ios::ate);
      const std::streamoff size = file.tellg();
      _error = "Cannot open image. Choose a file up to 16 MiB.";
      if (size > 0 && size <= static_cast<std::streamoff>(ImageReference::max_bytes))
      {
         auto bytes = std::make_shared<std::string>(static_cast<std::size_t>(size), '\0');
         file.seekg(0);
         ImageReference ref;
         ref.name = pathText(path.filename());
         ref.bytes = bytes;
         ref.center = camera.target;
         if (camera.preset == ViewPreset::Top)
         {
            ref.plane = Plane::Top;
         }
         if (camera.preset == ViewPreset::Left)
         {
            ref.plane = Plane::Left;
         }
         _error = "Choose a valid PNG, JPEG or BMP up to 16 megapixels and 8192 pixels per side.";
         if (file.read(bytes->data(), size) && texture(ref).id)
         {
            _selected = static_cast<int>(refs.size());
            refs.push_back(std::move(ref));
            doc.touch();
            _path.clear();
            _error.clear();
         }
      }
   }
   if (!_error.empty())
   {
      ImGui::TextWrapped("%s", _error.c_str());
   }
   if (!refs.empty())
   {
      _selected = std::clamp(_selected, 0, static_cast<int>(refs.size()) - 1);
      if (ImGui::BeginCombo("Image", refs[_selected].name.c_str()))
      {
         for (int i = 0; i < static_cast<int>(refs.size()); ++i)
         {
            ImGui::PushID(i);
            if (ImGui::Selectable(refs[i].name.c_str(), i == _selected))
            {
               _selected = i;
            }
            ImGui::PopID();
         }
         ImGui::EndCombo();
      }
      auto& ref = refs[_selected];
      bool changed = ImGui::Checkbox("Visible", &ref.visible);
      int plane = static_cast<int>(ref.plane);
      if (ImGui::Combo("Plane", &plane, "Front (XZ)\0Left (YZ)\0Top (XY)\0"))
      {
         ref.plane = static_cast<Plane>(plane);
         changed = true;
      }
      changed |= ImGui::DragFloat3("Center (mm)", &ref.center.x, 0.1f);
      changed |= ImGui::DragFloat("Width (mm)", &ref.width_mm, 0.1f, 0.001f, 1000000.0f, "%.3f", ImGuiSliderFlags_AlwaysClamp);
      changed |= ImGui::SliderFloat("Opacity", &ref.opacity, 0, 1, "%.2f", ImGuiSliderFlags_AlwaysClamp);
      if (!texture(ref).id)
      {
         ImGui::TextWrapped("Cannot decode this embedded image.");
      }
      if (ImGui::Button("Frame image"))
      {
         camera.setPreset(views[plane]);
         camera.frame(ref.center, 0.5f * ref.width_mm / std::min(viewport_aspect, texture(ref).aspect));
      }
      ImGui::SameLine();
      if (ImGui::Button("Remove image"))
      {
         refs.erase(refs.begin() + _selected);
         changed = true;
      }
      if (changed)
      {
         doc.touch();
      }
   }
   ImGui::TextWrapped(
      "Set the known width of the whole image. Height follows its aspect ratio. Guides are embedded in the scene and excluded from exports."
   );
   ImGui::End();
}

void ReferenceImages::draw(const Scene& scene, const OrbitCamera& camera, glm::vec2 origin, glm::vec2 size)
{
   if (scene.references.empty())
   {
      return;
   }
   const auto view = camera.viewportCamera(size.x / size.y);
   const auto transform = view.projection * view.view;
   auto* draw = ImGui::GetWindowDrawList();
   draw->PushClipRect({origin.x, origin.y}, {origin.x + size.x, origin.y + size.y}, true);
   for (const auto& ref : scene.references)
   {
      if (!ref.visible || ref.opacity <= 0)
      {
         continue;
      }
      const glm::vec3 right = ref.plane == Plane::Left ? glm::vec3(0, -1, 0) : glm::vec3(1, 0, 0);
      const glm::vec3 up = ref.plane == Plane::Top ? glm::vec3(0, 1, 0) : glm::vec3(0, 0, 1);
      if (std::abs(glm::dot(camera.forward(), glm::cross(right, up))) < 0.0001f)
      {
         continue;
      }
      const auto& t = texture(ref);
      if (!t.id)
      {
         continue;
      }
      const auto tint = IM_COL32(255, 255, 255, static_cast<int>(ref.opacity * 255 + 0.5f));
      // ImGui interpolates UVs affinely. Subdivide only in perspective views.
      const int steps = view.orthographic ? 1 : 24;
      const auto project = [&](float x, float y)
      {
         const glm::vec3 p = ref.center + ref.width_mm * ((x - 0.5f) * right + (0.5f - y) * up / t.aspect);
         return transform * glm::vec4(p, 1);
      };
      const auto screen = [&](glm::vec4 p)
      { return ImVec2(origin.x + size.x * (0.5f + 0.5f * p.x / p.w), origin.y + size.y * (0.5f - 0.5f * p.y / p.w)); };
      for (int y = 0; y < steps; ++y)
      {
         for (int x = 0; x < steps; ++x)
         {
            const float u = float(x) / steps, v = float(y) / steps, r = float(x + 1) / steps, b = float(y + 1) / steps;
            const auto a = project(u, v), c = project(r, v), d = project(r, b), e = project(u, b);
            if (std::min({a.w, c.w, d.w, e.w}) <= 0.001f)
            {
               continue;
            }
            draw->AddImageQuad(t.id, screen(a), screen(c), screen(d), screen(e), {u, v}, {r, v}, {r, b}, {u, b}, tint);
         }
      }
   }
   draw->PopClipRect();
}

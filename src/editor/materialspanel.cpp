#include "editor/materialspanel.h"

#include <imgui.h>

#include <algorithm>
#include <cfloat>
#include <cstdint>
#include <vector>

#include "core/nodefile.h"
#include "editor/guidemarks.h"
#include "editor/scenecommands.h"
#include "editor/theme.h"
#include "editor/widgets.h"

namespace
{
// Balls render at a fixed size and are scaled to the tile, so a resized panel never renders them again.
constexpr int preview_pixels = 128;
constexpr float hover_outline_alpha = 0.6f;
constexpr float ball_inset = 4.0f;

std::string libraryKey(const std::vector<const NodeType*>& materials)
{
   std::string key;
   for (const NodeType* material : materials)
   {
      key += nodefile::write(*material);
   }
   return key;
}

std::string tooltipFor(const NodeType& material)
{
   return material.name +
          "\n\nClick: give it to the selected shapes\nDrag onto a shape in the viewport or in the Scene list: give it to that "
          "shape (a group: every shape in it)\nHold Shift: add it as a layer on the edges instead of replacing the base";
}

ImTextureID textureId(unsigned int texture)
{
   return static_cast<ImTextureID>(static_cast<std::intptr_t>(texture));
}
}  // namespace

bool acceptMaterialDrop(EditorContext& context, int object_id, bool draw_rect)
{
   const ImGuiPayload* dragged = ImGui::GetDragDropPayload();
   if ((dragged == nullptr) || !dragged->IsDataType(material_payload))
   {
      return false;
   }
   const NodeType* material = context.library.find(static_cast<const char*>(dragged->Data));
   if ((material == nullptr) || (object_id <= 0) || (context.document.scene().find(object_id) == nullptr))
   {
      context.hint = "Drop on a shape to give it this material";
      return true;
   }
   const bool on_edges = ImGui::GetIO().KeyShift;
   const ImGuiDragDropFlags flags = ImGuiDragDropFlags_AcceptBeforeDelivery | (draw_rect ? 0 : ImGuiDragDropFlags_AcceptNoDrawDefaultRect);
   const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(material_payload, flags);
   if ((payload != nullptr) && payload->IsDelivery())
   {
      scenecommands::applyMaterial(context.document, context.library, object_id, *material, on_edges);
   }
   const std::string& name = context.document.scene().find(object_id)->name;
   context.hint = on_edges ? ("Drop: add " + material->name + " on the edges of " + name)
                           : ("Drop: give " + name + " " + material->name + " (Shift: on the edges only)");
   return true;
}

void MaterialsPanel::renderMissingPreview(EditorContext& context)
{
   // One ball per frame: each needs a shader compile, so a long list fills in without stalling the editor.
   for (const NodeType* material : context.library.ofKind(NodeKind::Material))
   {
      if ((_preview.texture(material->id) != 0) || _failed.contains(material->id))
      {
         continue;
      }
      if (_preview.pollPreview(context.library, material->id, preview_pixels) == 0u)
      {
         _failed.insert(material->id);
         context.log.add(LogWindow::Level::Error, "Material preview: " + material->name + " did not render");
      }
      return;
   }
}

bool MaterialsPanel::materialTile(const NodeType& material, float width)
{
   const ImVec2 min = ImGui::GetCursorScreenPos();
   const float text_height = ImGui::GetTextLineHeight();
   const float gap = ImGui::GetStyle().ItemInnerSpacing.y;
   const bool show_name = widgets::tileShowsName(width);
   const ImVec2 size{width, show_name ? width + gap + text_height + gap : width};
   const bool clicked = ImGui::InvisibleButton(material.id.c_str(), size);
   const bool hovered = ImGui::IsItemHovered();
   ImDrawList* draw = ImGui::GetWindowDrawList();
   const ImVec2 max{min.x + size.x, min.y + size.y};
   draw->AddRectFilled(
      min, max, theme::color(hovered ? theme::colors().field_hovered : theme::colors().raised_background), theme::px(widgets::tile_rounding)
   );
   if (hovered)
   {
      draw->AddRect(min, max, theme::color(theme::colors().accent, hover_outline_alpha), theme::px(widgets::tile_rounding));
   }

   const float inset = theme::px(ball_inset);
   const ImVec2 ball_min{min.x + inset, min.y + inset};
   const ImVec2 ball_max{min.x + width - inset, min.y + width - inset};
   if (const unsigned int texture = _preview.texture(material.id); texture != 0)
   {
      // The ball image has its origin at the bottom left, so it is drawn upside down.
      draw->AddImageRounded(textureId(texture), ball_min, ball_max, {0, 1}, {1, 0}, IM_COL32_WHITE, theme::px(widgets::tile_rounding));
   }
   else
   {
      const ImVec2 centre{(ball_min.x + ball_max.x) * 0.5f, (ball_min.y + ball_max.y) * 0.5f};
      draw->AddCircleFilled(centre, (ball_max.x - ball_min.x) * 0.3f, theme::color(theme::colors().field_background));
   }

   if (!show_name)
   {
      return clicked;
   }
   // Long names are shortened to fit the tile; the tooltip has the full name.
   std::string label = material.name;
   const float max_text = width - 2.0f * ImGui::GetStyle().FramePadding.x;
   while ((label.size() > 1) && (ImGui::CalcTextSize(label.c_str()).x > max_text))
   {
      label.pop_back();
   }
   if (label.size() < material.name.size())
   {
      label.back() = '.';
   }
   const float text_width = ImGui::CalcTextSize(label.c_str()).x;
   draw->AddText({min.x + (width - text_width) * 0.5f, min.y + width + gap}, theme::color(theme::colors().text), label.c_str());
   return clicked;
}

void MaterialsPanel::applyToSelection(EditorContext& context, const NodeType& material)
{
   const bool on_edges = ImGui::GetIO().KeyShift;
   for (const int id : scenecommands::topLevelSelection(context.document))
   {
      scenecommands::applyMaterial(context.document, context.library, id, material, on_edges);
   }
}

void MaterialsPanel::prepareThumbnails(EditorContext& context)
{
   if (_thumbnail_frame == ImGui::GetFrameCount())
   {
      return;
   }
   _thumbnail_frame = ImGui::GetFrameCount();
   if (!_initialized)
   {
      _initialized = true;
      std::string error;
      if (!_preview.initialize(error))
      {
         context.log.add(LogWindow::Level::Error, "Material preview: " + error);
      }
   }
   if (_library_revision != context.library.revision())
   {
      _library_revision = context.library.revision();
      if (const std::string key = libraryKey(context.library.ofKind(NodeKind::Material)); key != _library_key)
      {
         _library_key = key;
         _preview.clear();
         _failed.clear();
      }
   }
   renderMissingPreview(context);
}

bool MaterialsPanel::materialOption(const NodeType& material, bool selected) const
{
   const auto pos = ImGui::GetCursorScreenPos();
   const float side = ImGui::GetFrameHeight() * 1.5f;
   const float gap = ImGui::GetStyle().ItemInnerSpacing.x;
   ImGui::PushID(material.id.c_str());
   const bool clicked = ImGui::Selectable("##preset", selected, 0, {0, side});
   auto* draw = ImGui::GetWindowDrawList();
   if (auto texture = _preview.texture(material.id))
   {
      draw->AddImage(textureId(texture), pos, {pos.x + side, pos.y + side}, {0, 1}, {1, 0});
   }
   draw->AddText(
      {pos.x + side + gap, pos.y + (side - ImGui::GetTextLineHeight()) * 0.5f}, ImGui::GetColorU32(ImGuiCol_Text), material.name.c_str()
   );
   ImGui::PopID();
   return clicked;
}

void MaterialsPanel::draw(EditorContext& context)
{
   if (!ImGui::Begin(panel_names::materials, nullptr, widgets::tileWindowFlags()))
   {
      ImGui::End();
      return;
   }
   prepareThumbnails(context);
   const auto materials = context.library.offered(NodeKind::Material);
   const bool has_selection = !context.document.selection().empty();
   ImGui::PushStyleColor(ImGuiCol_Text, theme::colors().text_dim);
   ImGui::TextWrapped("%s", has_selection ? "Click to apply to the selection or drag onto a shape." : "Drag a material onto a shape.");
   ImGui::PopStyleColor();

   if (ImGui::Button(ICON_FA_WAND_MAGIC_SPARKLES "  Make your own...", {-FLT_MIN, 0}))
   {
      context.creator_request = NodeKind::Material;
   }
   guidemarks::item("materials:own");
   widgets::tooltip("Opens the Creator: start from a material that exists and give it your own name, colours and defaults");
   widgets::tileSizeRow(context.settings.tile_size);

   const float spacing = ImGui::GetStyle().ItemSpacing.x;
   const float available = ImGui::GetContentRegionAvail().x;
   const int columns = widgets::tileColumns(available, context.settings.tile_size);
   const float width = (available - spacing * static_cast<float>(columns - 1)) / static_cast<float>(columns);
   int column = 0;
   for (const NodeType* material : materials)
   {
      if (column > 0)
      {
         ImGui::SameLine();
      }
      if (materialTile(*material, width) && has_selection)
      {
         applyToSelection(context, *material);
      }
      if (ImGui::BeginDragDropSource())
      {
         ImGui::SetDragDropPayload(material_payload, material->id.c_str(), material->id.size() + 1);
         if (const unsigned int texture = _preview.texture(material->id); texture != 0)
         {
            const float ball = ImGui::GetFrameHeight() * 2.0f;
            ImGui::Image(textureId(texture), {ball, ball}, {0, 1}, {1, 0});
            ImGui::SameLine();
         }
         ImGui::Text("%s\nShift: on the edges only", material->name.c_str());
         ImGui::EndDragDropSource();
      }
      widgets::tooltip(tooltipFor(*material).c_str());
      column = (column + 1) % columns;
   }
   guidemarks::window("panel:materials");
   ImGui::End();
}

#include "editor/howto.h"

#include <IconsFontAwesome6.h>

#include <algorithm>
#include <glm/geometric.hpp>

#include "core/nodefile.h"
#include "core/scenechange.h"

namespace
{
using howto::Now;
using howto::Start;
using howto::Step;
using howto::Task;
using scenechange::Change;
using Leaves = Step::Leaves;

constexpr float turned_degrees = 2.0f;
constexpr float moved_share = 0.02f;  //!< of the camera's distance

auto changed(Change change)
{
   return [change](const Start& start, const Now& now)
   { return scenechange::happened(change, start.scene, now.context.document.scene(), now.context.library); };
}

auto movedOrResized()
{
   return [](const Start& start, const Now& now) { return changed(Change::Moved)(start, now) || changed(Change::Resized)(start, now); };
}

std::size_t ownMaterials(const NodeLibrary& library)
{
   const auto materials = library.offered(NodeKind::Material);
   return static_cast<std::size_t>(std::ranges::count_if(materials, [](const NodeType* type) { return nodefile::isUserNode(*type); }));
}

bool shapeSelected(const EditorContext& context)
{
   const SceneObject* object = context.document.scene().find(context.document.primary());
   return (object != nullptr) && (object->kind != SceneObject::Kind::Light);
}

bool cameraMovesAlongKeys(const EditorContext& context)
{
   return context.document.scene().animation.camera.size() > 1;
}

Step selectStep(const std::string& title, const std::string& text)
{
   return {
      .title = title,
      .text = text,
      .done = [](const Start&, const Now& now) { return shapeSelected(now.context); },
      .needless = shapeSelected,
   };
}

std::vector<Task> makeTasks()
{
   std::vector<Task> tasks;
   tasks.push_back(
      {.id = "shape",
       .group = "Build",
       .name = "Add a shape",
       .about = "Put a box, a ball or a tube into the scene",
       .icon = ICON_FA_CUBE,
       .keywords = "create new object primitive",
       .steps =
          {
             {.title = "Pick a shape",
              .text = "Click any shape in the Create panel. It lands in the middle of the view.",
              .panels = {panel_names::create},
              .marks = {"section:Shapes", "mode:Add"},
              .done = changed(Change::NewShape)},
             {.title = "Give it its size and place",
              .text = "Drag the arrows in the view to move it. Drag left or right on a number in the Properties panel to change "
                      "its size, or Ctrl+click the number to type one.",
              .panels = {panel_names::modify},
              .marks = {"values"},
              .done = movedOrResized(),
              .leaves = Leaves::WhenAsked},
          }}
   );
   tasks.push_back(
      {.id = "hole",
       .group = "Build",
       .name = "Cut a hole",
       .about = "Take a shape away from another one",
       .icon = ICON_FA_CIRCLE_MINUS,
       .keywords = "subtract drill boolean remove",
       .steps =
          {
             selectStep("Select what gets the hole", "Click the object in the view or in the Scene list."),
             {.title = "Cut a shape out of it",
              .text = "Click Subtract, so new shapes are cut away. Then click Cylinder: it goes right through the selected object.",
              .panels = {panel_names::create},
              .marks = {"section:Shapes", "mode:Subtract", "shape:cylinder"},
              .done = changed(Change::Cut)},
             {.title = "Put the hole where you want it",
              .text = "Drag the arrows in the view to move it. Radius in the Properties panel makes it wider. It stays a shape of its "
                      "own, so you can change it at any time.",
              .panels = {panel_names::modify},
              .marks = {"values"},
              .done = movedOrResized(),
              .leaves = Leaves::WhenAsked},
          }}
   );
   tasks.push_back(
      {.id = "blend",
       .group = "Build",
       .name = "Melt shapes together",
       .about = "Turn the hard line between two shapes into a soft one",
       .icon = ICON_FA_DROPLET,
       .keywords = "blend smooth round fillet join union",
       .steps =
          {
             {.title = "Select the shape to melt in",
              .text = "Two shapes have to touch. In the Scene list, click the lower one of the two.",
              .panels = {panel_names::scene},
              .marks = {"panel:scene"},
              .done = [](const Start&, const Now& now) { return shapeSelected(now.context); },
              .leaves = Leaves::WhenAsked},
             {.title = "Pick how they join",
              .text = "Open Blend in the Properties panel and pick a soft one. The number that appears below it says how wide the "
                      "soft part is.",
              .panels = {panel_names::modify},
              .marks = {"blend"},
              .done = changed(Change::Blended),
              .leaves = Leaves::WhenAsked},
          }}
   );
   tasks.push_back(
      {.id = "material",
       .group = "Give it a look",
       .name = "Put a material on it",
       .about = "Wood, metal, glass and more, ready to use",
       .icon = ICON_FA_PALETTE,
       .keywords = "colour color look apply",
       .steps =
          {
             selectStep("Select the object", "Click it in the view or in the Scene list."),
             {.title = "Click a material",
              .text = "Try as many as you like. The Material page in the Properties panel changes its colour and values.",
              .panels = {panel_names::materials},
              .marks = {"panel:materials"},
              .done = changed(Change::Material),
              .leaves = Leaves::WhenAsked},
          }}
   );
   tasks.push_back(
      {.id = "own_material",
       .group = "Give it a look",
       .name = "Make my own material",
       .about = "Start from one that exists, change it and keep it",
       .icon = ICON_FA_WAND_MAGIC_SPARKLES,
       .keywords = "create new material creator custom",
       .steps =
          {
             {.title = "Open the Creator",
              .text = "Click Make your own in the Materials panel.",
              .panels = {panel_names::materials},
              .marks = {"materials:own"},
              .done = [](const Start&, const Now& now) { return now.context.show_creator; }},
             {.title = "Change it and save it",
              .text = "Pick the material to start from and type a name for yours. Change its colours and values and watch the "
                      "picture. Then press Save as my own.",
              .card_place = Step::CardPlace::TopRight,
              .marks = {"creator:save"},
              .done = [](const Start& start, const Now& now) { return ownMaterials(now.context.library) > start.own_materials; }},
             {.title = "Put it on an object",
              .text = "Your material is in the Materials panel now, under the name you gave it. Click an object, then click the "
                      "material.",
              .panels = {panel_names::materials, panel_names::viewport},
              .marks = {"panel:materials"},
              .done = changed(Change::Material),
              .since_task_began = true},
          }}
   );
   tasks.push_back(
      {.id = "light",
       .group = "Give it a look",
       .name = "Light the scene",
       .about = "Add a lamp, a spot or daylight",
       .icon = ICON_FA_LIGHTBULB,
       .keywords = "lamp sun sky bright dark",
       .steps =
          {
             {.title = "Add a light",
              .text = "Open Lights in the Create panel. Omni is a lamp, Spot is a cone of light, Sky is daylight for everything.",
              .panels = {panel_names::create},
              .marks = {"section:Lights", "light:Omni", "light:Spot", "light:Sky"},
              .done = changed(Change::Light)},
             {.title = "Try where it looks best",
              .text = "Drag the arrows of the light in the view and watch the shadows. Its colour and strength are in the Properties "
                      "panel. A sky is set up there too.",
              .panels = {panel_names::modify},
              .done = changed(Change::Moved),
              .leaves = Leaves::WhenAsked},
          }}
   );
   tasks.push_back(
      {.id = "camera",
       .group = "Show it",
       .name = "Position the camera",
       .about = "Look at it from the side you want, and keep that view",
       .icon = ICON_FA_CAMERA,
       .keywords = "view orbit pan zoom rotate navigate",
       .steps =
          {
             {.title = "Look from another side",
              .text = "Drag the cube in the corner of the view, or click one of its faces. Holding Alt and dragging with the middle "
                      "mouse button does the same.",
              .panels = {panel_names::viewport},
              .marks = {"view:cube"},
              .done =
                 [](const Start& start, const Now& now)
              {
                 return (glm::abs(now.camera.yaw_degrees - start.camera.yaw_degrees) > turned_degrees) ||
                        (glm::abs(now.camera.pitch_degrees - start.camera.pitch_degrees) > turned_degrees);
              },
              .leaves = Leaves::WhenAsked},
             {.title = "Go closer and shift the view",
              .text = "Turn the mouse wheel to go closer or further away. Drag with the middle mouse button to shift the view. Lost it? "
                      "Frame all in the toolbar brings everything back.",
              .marks = {"toolbar:Frame all"},
              .done =
                 [](const Start& start, const Now& now)
              {
                 const float enough = moved_share * start.camera.distance;
                 return (glm::abs(now.camera.distance - start.camera.distance) > enough) ||
                        (glm::distance(now.camera.target, start.camera.target) > enough);
              },
              .leaves = Leaves::WhenAsked},
             {.title = "Keep this view",
              .text = "Open View > Display > Camera guides, then press Use this view. Show it brings you back here at any time, and "
                      "finished pictures are taken from here.",
              .marks = {"camera:use"},
              .done = [](const Start& start, const Now& now)
              { return now.context.document.scene().animation.camera != start.scene.animation.camera; },
              .needless = cameraMovesAlongKeys},
          }}
   );
   const Step export_step{
      .title = "Export it",
      .text = "Open Export in the toolbar and pick STL, the file 3D printing programs read. You can close its window without saving.",
      .marks = {"toolbar:Export"},
      .done = [](const Start&, const Now& now) { return now.export_opened; },
   };
   tasks.push_back(
      {.id = "print",
       .group = "Show it",
       .name = "Print it in 3D",
       .about = "Check the size, then save a file for the printer",
       .icon = ICON_FA_PRINT,
       .keywords = "export stl slicer printer",
       .steps =
          {
             {.title = "Check the size",
              .text = "Select an object and read its size in the Properties panel. Everything is in real millimetres, so it is printed "
                      "exactly that big.",
              .panels = {panel_names::modify},
              .marks = {"values"},
              .done = [](const Start&, const Now& now) { return shapeSelected(now.context); },
              .leaves = Leaves::WhenAsked},
             export_step,
          }}
   );
   tasks.push_back(
      {.id = howto::first_model,
       .group = "New here?",
       .name = "Build a first model",
       .about = "Seven small steps from an empty scene to a finished part. Opens a new scene.",
       .icon = ICON_FA_GRADUATION_CAP,
       .keywords = "first steps tutorial learn beginner tour",
       .steps =
          {
             {.title = "Add a box",
              .text = "Click Box in the Create panel.",
              .panels = {panel_names::create},
              .marks = {"section:Shapes", "shape:box"},
              .done = changed(Change::NewShape)},
             {.title = "Make it longer",
              .text = "With the box selected, drag left or right on Length in the Properties panel, or Ctrl+click it and type 40.",
              .panels = {panel_names::modify},
              .marks = {"values"},
              .done = changed(Change::Resized)},
             {.title = "Cut a hole",
              .text = "Click Subtract, so new shapes are cut away. Then click Cylinder: it goes right through the selected box.",
              .panels = {panel_names::create},
              .marks = {"section:Shapes", "mode:Subtract", "shape:cylinder"},
              .done = changed(Change::Cut)},
             {.title = "Move the hole",
              .text = "The cylinder is selected. Drag its red arrow in the view. The hole follows, because nothing is ever final here.",
              .done = changed(Change::Moved)},
             {.title = "Pick a material",
              .text = "Click the box in the view to select it, then click a material.",
              .panels = {panel_names::materials},
              .marks = {"panel:materials"},
              .done = changed(Change::Material)},
             {.title = "Add a light",
              .text = "Open Lights in the Create panel and click Omni, or Sky for daylight.",
              .panels = {panel_names::create},
              .marks = {"section:Lights", "light:Omni", "light:Sky"},
              .done = changed(Change::Light)},
             export_step,
          }}
   );
   return tasks;
}
}  // namespace

const std::vector<howto::Task>& howto::tasks()
{
   static const std::vector<Task> all = makeTasks();
   return all;
}

const howto::Task* howto::find(std::string_view id)
{
   const auto it = std::ranges::find(tasks(), id, &Task::id);
   return (it != tasks().end()) ? &*it : nullptr;
}

howto::Start howto::startOf(const EditorContext& context, const OrbitCamera& camera)
{
   return {context.document.scene(), camera, ownMaterials(context.library)};
}

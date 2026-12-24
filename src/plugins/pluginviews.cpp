#include "plugins/pluginviews.h"

#include "core/mesh.h"
#include "core/scene.h"

namespace
{
void collect(const SceneObject& group, std::vector<const SceneObject*>& objects)
{
   for (const SceneObject& child : group.children)
   {
      objects.push_back(&child);
      collect(child, objects);
   }
}

int sceneObjectCount(const IsoformScene* scene)
{
   return (scene != nullptr) ? static_cast<int>(scene->objects.size()) : 0;
}

const char* sceneObjectName(const IsoformScene* scene, int index)
{
   if ((scene == nullptr) || (index < 0) || (index >= static_cast<int>(scene->objects.size())))
   {
      return "";
   }
   return scene->objects[index]->name.c_str();
}

int sceneSelectedCount(const IsoformScene* scene)
{
   return (scene != nullptr) ? scene->selected_count : 0;
}

const char* jobPath(const IsoformExportJob* job)
{
   return job->path.c_str();
}

int jobVertexCount(const IsoformExportJob* job)
{
   return static_cast<int>(job->mesh->positions.size());
}

const float* jobPositions(const IsoformExportJob* job)
{
   // glm::vec3 is three tightly packed floats
   return job->mesh->positions.empty() ? nullptr : &job->mesh->positions.front().x;
}

int jobTriangleCount(const IsoformExportJob* job)
{
   return static_cast<int>(job->mesh->triangleCount());
}

const uint32_t* jobIndices(const IsoformExportJob* job)
{
   return job->mesh->indices.empty() ? nullptr : job->mesh->indices.data();
}

void jobError(IsoformExportJob* job, const char* message)
{
   job->error = (message != nullptr) ? message : "";
}
}  // namespace

IsoformScene makePluginScene(const Scene& scene, int selected_count)
{
   IsoformScene view;
   collect(scene.root(), view.objects);
   view.selected_count = selected_count;
   return view;
}

void fillViewFunctions(IsoformHostApi& api)
{
   static_assert(sizeof(glm::vec3) == 3 * sizeof(float), "positions are handed out as packed floats");
   api.scene_object_count = sceneObjectCount;
   api.scene_object_name = sceneObjectName;
   api.scene_selected_count = sceneSelectedCount;
   api.job_path = jobPath;
   api.job_vertex_count = jobVertexCount;
   api.job_positions = jobPositions;
   api.job_triangle_count = jobTriangleCount;
   api.job_indices = jobIndices;
   api.job_error = jobError;
}

/* An example compiled plugin: exports the model's surface points as a PLY point cloud, and adds a
 * small panel that shows what is in the scene. Plain C against isoform_plugin.h only. */
#include <stdio.h>

#include "isoform_plugin.h"

static const IsoformHostApi* host_api = NULL;
static int show_names = 0;

/* writes one "x y z" line per mesh vertex, in millimetres */
static int writePly(void* user_data, IsoformExportJob* job)
{
   (void)user_data;
   const int count = host_api->job_vertex_count(job);
   const float* positions = host_api->job_positions(job);
   FILE* file = fopen(host_api->job_path(job), "wb");
   if (file == NULL)
   {
      host_api->job_error(job, "could not open the file for writing");
      return 0;
   }
   fprintf(file, "ply\nformat ascii 1.0\ncomment made by Isoform, units mm\n");
   fprintf(file, "element vertex %d\nproperty float x\nproperty float y\nproperty float z\nend_header\n", count);
   for (int i = 0; i < count; ++i)
   {
      fprintf(file, "%g %g %g\n", positions[3 * i], positions[3 * i + 1], positions[3 * i + 2]);
   }
   const int written = (fclose(file) == 0);
   if (!written)
   {
      host_api->job_error(job, "could not finish writing the file");
   }
   return written;
}

static void drawSummary(void* user_data, IsoformUi* ui, IsoformScene* scene)
{
   (void)user_data;
   char line[128];
   const int count = host_api->scene_object_count(scene);
   snprintf(line, sizeof(line), "%d objects, %d selected", count, host_api->scene_selected_count(scene));
   host_api->ui_text(ui, line);
   host_api->ui_checkbox(ui, "List names", &show_names);
   for (int i = 0; show_names && (i < count); ++i)
   {
      host_api->ui_text(ui, host_api->scene_object_name(scene, i));
   }
}

ISOFORM_PLUGIN_EXPORT uint32_t isoform_plugin_api_version(void)
{
   return ISOFORM_PLUGIN_API_VERSION;
}

ISOFORM_PLUGIN_EXPORT int isoform_plugin_load(const IsoformHostApi* host)
{
   host_api = host;

   IsoformExporter exporter = {0};
   exporter.id = "ply_points";
   exporter.label = "PLY point cloud";
   exporter.extension = ".ply";
   exporter.write = writePly;
   host->add_exporter(host->host, &exporter);

   IsoformPanel panel = {0};
   panel.title = "Scene summary";
   panel.draw = drawSummary;
   host->add_panel(host->host, &panel);

   host->log(host->host, "PLY point cloud export and Scene summary panel ready");
   return 1;
}

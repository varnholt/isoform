/* The interface between Isoform and a compiled plugin (a .dll, .so or .dylib).
 *
 * Plain C, so a plugin can be written in C, C++, Rust or anything else that can call C, with any
 * compiler. Only C types cross it: numbers, zero-terminated UTF-8 strings and opaque handles.
 * Strings and arrays handed to the plugin are valid only during the call that hands them over.
 *
 * A plugin exports two functions:
 *
 *    ISOFORM_PLUGIN_EXPORT uint32_t isoform_plugin_api_version(void);   return ISOFORM_PLUGIN_API_VERSION
 *    ISOFORM_PLUGIN_EXPORT int isoform_plugin_load(const IsoformHostApi* host);   nonzero: loaded
 *
 * Isoform calls isoform_plugin_load only when isoform_plugin_api_version() returns the version it speaks;
 * any other plugin is listed in the Plugins panel with a message and never called. In isoform_plugin_load
 * the plugin registers what it offers through `host`; it may keep `host` for as long as it is loaded.
 *
 * Rules that keep this stable: functions are only ever added at the end of IsoformHostApi, and
 * `struct_size` tells how much of it the running Isoform has. A changed meaning or a removed function
 * raises ISOFORM_PLUGIN_API_VERSION. All lengths are in millimetres.
 */
#ifndef ISOFORM_PLUGIN_H
#define ISOFORM_PLUGIN_H

#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define ISOFORM_PLUGIN_API_VERSION 1u

#if defined(_WIN32)
#define ISOFORM_PLUGIN_EXPORT __declspec(dllexport)
#else
#define ISOFORM_PLUGIN_EXPORT __attribute__((visibility("default")))
#endif

   /* A read-only view of the open scene. Valid during the callback that hands it over. */
   typedef struct IsoformScene IsoformScene;

   /* One export: the target file and the triangle mesh of the scene. Valid during the export callback. */
   typedef struct IsoformExportJob IsoformExportJob;

   /* Widgets of the panel being drawn. Valid during the panel's draw callback. */
   typedef struct IsoformUi IsoformUi;

   /* An export format; Isoform shows it as "Export > <label>..." and isoform_cli as `export --format <id>`. */
   typedef struct IsoformExporter
   {
      const char* id;        /* short and stable, for scripts: "ply_points" */
      const char* label;     /* what the menu shows: "PLY point cloud" */
      const char* extension; /* the file extension written, with the dot: ".ply" */
      void* user_data;       /* handed back to the callback */
      /* Writes the job's mesh to job_path(); returns nonzero when the file was written. */
      int (*write)(void* user_data, IsoformExportJob* job);
   } IsoformExporter;

   /* A menu command. */
   typedef struct IsoformCommand
   {
      const char* menu_path; /* top-level menu and label: "Tools/Count objects" */
      const char* tooltip;   /* may be null */
      void* user_data;
      void (*run)(void* user_data, IsoformScene* scene);
   } IsoformCommand;

   /* A dockable panel. */
   typedef struct IsoformPanel
   {
      const char* title; /* unique window title */
      void* user_data;
      void (*draw)(void* user_data, IsoformUi* ui, IsoformScene* scene);
   } IsoformPanel;

   typedef struct IsoformHostApi
   {
      uint32_t api_version; /* ISOFORM_PLUGIN_API_VERSION of the running Isoform */
      uint32_t struct_size; /* sizeof(IsoformHostApi) of the running Isoform */
      void* host;           /* the first argument of the registration functions */

      /* --- registration, during isoform_plugin_load; the strings are copied --- */
      void (*log)(void* host, const char* message); /* shown with the plugin in the Plugins panel */
      void (*add_exporter)(void* host, const IsoformExporter* exporter);
      void (*add_command)(void* host, const IsoformCommand* command);
      void (*add_panel)(void* host, const IsoformPanel* panel);

      /* --- the scene: every object below the root, depth first --- */
      int (*scene_object_count)(const IsoformScene* scene);
      const char* (*scene_object_name)(const IsoformScene* scene, int index);
      int (*scene_selected_count)(const IsoformScene* scene);

      /* --- during an export --- */
      const char* (*job_path)(const IsoformExportJob* job); /* the file to write */
      int (*job_vertex_count)(const IsoformExportJob* job);
      const float* (*job_positions)(const IsoformExportJob* job); /* x, y, z per vertex */
      int (*job_triangle_count)(const IsoformExportJob* job);
      const uint32_t* (*job_indices)(const IsoformExportJob* job);   /* three vertex indices per triangle */
      void (*job_error)(IsoformExportJob* job, const char* message); /* why the export failed */

      /* --- while a panel draws --- */
      void (*ui_text)(IsoformUi* ui, const char* text);
      int (*ui_button)(IsoformUi* ui, const char* label);                                           /* nonzero: clicked */
      int (*ui_checkbox)(IsoformUi* ui, const char* label, int* value);                             /* nonzero: changed */
      int (*ui_slider_float)(IsoformUi* ui, const char* label, float* value, float min, float max); /* nonzero: changed */
   } IsoformHostApi;

   typedef uint32_t (*IsoformPluginApiVersionFunction)(void);
   typedef int (*IsoformPluginLoadFunction)(const IsoformHostApi* host);

#ifdef __cplusplus
}
#endif

#endif /* ISOFORM_PLUGIN_H */

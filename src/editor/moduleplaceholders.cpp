// Empty registration functions for the modules that are not part of this build, so the editor links in every
// state of the source tree. The CMake script defines HAVE_<NAME>_MODULE when the real module is built.
#include "editor/editorextensions.h"

#ifndef HAVE_ASSET_MODULE
void registerAssetExtensions(EditorExtensions&)
{
}
#endif

#ifndef HAVE_VOXEL_MODULE
void registerVoxelExtensions(EditorExtensions&)
{
}
#endif

#ifndef HAVE_PLUGIN_MODULE
void registerPluginExtensions(EditorExtensions&)
{
}
#endif

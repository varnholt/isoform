#ifndef PRINTDIALOG_H
#define PRINTDIALOG_H

#include "core/backgroundjob.h"
#include "core/printlayout.h"

struct EditorContext;
class VolumeSampler;

class PrintDialog
{
public:
   void open(EditorContext& context);
   void draw(EditorContext& context, VolumeSampler& sampler);
   bool busy() const;

private:
   void begin(EditorContext& context);
   void step(EditorContext& context, VolumeSampler& sampler);
   void preview();
   printing::Settings _settings;
   std::vector<Scene> _sources;
   std::vector<printing::Part> _parts;
   BackgroundJob<std::vector<printing::Part>> _work;
   std::size_t _next = 0;
   int _revision = -1;
   int _plates = 0;
   int _plate = 0;
   bool _open = false;
   bool _cancel = false;
   std::string _folder;
   std::string _status;
};
#endif

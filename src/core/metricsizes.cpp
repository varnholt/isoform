#include "core/metricsizes.h"

#include <algorithm>
#include <cmath>
#include <locale>
#include <sstream>
#include <utility>

const MetricSize& metricSize(float choice)
{
   const auto last = static_cast<int>(metric_sizes.size()) - 1;
   return metric_sizes[static_cast<size_t>(std::clamp(static_cast<int>(std::lround(choice)), 0, last))];
}

std::string metricSizesGlsl()
{
   constexpr std::array<std::pair<const char*, float MetricSize::*>, 51> columns{{
      {"metricDiameter", &MetricSize::diameter},
      {"metricPitch", &MetricSize::pitch},
      {"metricSocketHead", &MetricSize::socket_head},
      {"metricSocketKey", &MetricSize::socket_key},
      {"metricSocketDepth", &MetricSize::socket_depth},
      {"metricAcrossFlats", &MetricSize::across_flats},
      {"metricHexHeadHeight", &MetricSize::hex_head_height},
      {"metricNutHeight", &MetricSize::nut_height},
      {"metricWasherHole", &MetricSize::washer_hole},
      {"metricWasherDiameter", &MetricSize::washer_diameter},
      {"metricWasherHeight", &MetricSize::washer_height},
      {"metricCountersunkHeight", &MetricSize::countersunk_height},
      {"metricCountersunkKey", &MetricSize::countersunk_key},
      {"metricCountersunkDepth", &MetricSize::countersunk_depth},
      {"metricButtonHead", &MetricSize::button_head},
      {"metricButtonHeight", &MetricSize::button_height},
      {"metricButtonKey", &MetricSize::button_key},
      {"metricButtonDepth", &MetricSize::button_depth},
      {"metricSetKey", &MetricSize::set_key},
      {"metricSetDepth", &MetricSize::set_depth},
      {"metricLockFlats", &MetricSize::lock_flats},
      {"metricLockHeight", &MetricSize::lock_height},
      {"metricFlangeFlats", &MetricSize::flange_flats},
      {"metricFlangeDiameter", &MetricSize::flange_diameter},
      {"metricFlangeEdge", &MetricSize::flange_edge},
      {"metricFlangeHeight", &MetricSize::flange_height},
      {"metricCapDiameter", &MetricSize::cap_diameter},
      {"metricCapHeight", &MetricSize::cap_height},
      {"metricCapDepth", &MetricSize::cap_depth},
      {"metricHoleFine", &MetricSize::hole_fine},
      {"metricHoleMedium", &MetricSize::hole_medium},
      {"metricHoleCoarse", &MetricSize::hole_coarse},
      {"metricCounterbore", &MetricSize::counterbore},
      {"metricPanHead", &MetricSize::pan_head},
      {"metricPanHeight", &MetricSize::pan_height},
      {"metricLobeKey", &MetricSize::lobe_key},
      {"metricLobeDepth", &MetricSize::lobe_depth},
      {"metricThumbHead", &MetricSize::thumb_head},
      {"metricThumbShoulder", &MetricSize::thumb_shoulder},
      {"metricThumbHeight", &MetricSize::thumb_height},
      {"metricThumbGrip", &MetricSize::thumb_grip},
      {"metricSquareHeight", &MetricSize::square_height},
      {"metricSpringHole", &MetricSize::spring_hole},
      {"metricSpringDiameter", &MetricSize::spring_diameter},
      {"metricSpringThickness", &MetricSize::spring_thickness},
      {"metricWingHub", &MetricSize::wing_hub},
      {"metricWingBase", &MetricSize::wing_base},
      {"metricWingSpan", &MetricSize::wing_span},
      {"metricWingHeight", &MetricSize::wing_height},
      {"metricInsertDiameter", &MetricSize::insert_diameter},
      {"metricInsertLength", &MetricSize::insert_length},
   }};
   std::ostringstream code;
   code.imbue(std::locale::classic());
   code << std::showpoint;
   for (const auto& [name, member] : columns)
   {
      code << "float " << name << "(float choice)\n{\n   int i = int(choice + 0.5);\n";
      for (size_t i = 0; i + 1 < metric_sizes.size(); ++i)
      {
         code << "   if (i <= " << i << ") return " << metric_sizes[i].*member << ";\n";
      }
      code << "   return " << metric_sizes.back().*member << ";\n}\n\n";
   }
   return code.str();
}

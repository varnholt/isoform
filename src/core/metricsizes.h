#ifndef METRICSIZES_H
#define METRICSIZES_H

#include <array>
#include <string>

/// \brief the ISO dimensions of one metric screw size and its nut and washer, in mm.
struct MetricSize
{
   const char* name;
   float diameter;
   float pitch;               //!< ISO 261, coarse
   float socket_head;         //!< ISO 4762: head diameter
   float socket_key;          //!< ISO 4762: hexagon socket across flats
   float socket_depth;        //!< ISO 4762: least depth of the socket
   float across_flats;        //!< ISO 4017 and ISO 4032
   float hex_head_height;     //!< ISO 4017
   float nut_height;          //!< ISO 4032
   float washer_hole;         //!< ISO 7089
   float washer_diameter;     //!< ISO 7089
   float washer_height;       //!< ISO 7089
   float countersunk_height;  //!< DIN 7991: a 90 degree head twice the thread diameter wide; M2 and M2.5 are not standardised
   float countersunk_key;     //!< DIN 7991: hexagon socket across flats
   float countersunk_depth;   //!< DIN 7991: depth of the socket
};

/// \brief the sizes in the order of the parts' Size choices.
inline constexpr std::array<MetricSize, 9> metric_sizes{{
   {"M2", 2.f, 0.4f, 3.8f, 1.5f, 1.f, 4.f, 1.4f, 1.6f, 2.2f, 5.f, 0.3f, 1.2f, 1.3f, 0.6f},
   {"M2.5", 2.5f, 0.45f, 4.5f, 2.f, 1.1f, 5.f, 1.7f, 2.f, 2.7f, 6.f, 0.5f, 1.45f, 1.5f, 0.9f},
   {"M3", 3.f, 0.5f, 5.5f, 2.5f, 1.3f, 5.5f, 2.f, 2.4f, 3.2f, 7.f, 0.5f, 1.7f, 2.f, 1.2f},
   {"M4", 4.f, 0.7f, 7.f, 3.f, 2.f, 7.f, 2.8f, 3.2f, 4.3f, 9.f, 0.8f, 2.3f, 2.5f, 1.8f},
   {"M5", 5.f, 0.8f, 8.5f, 4.f, 2.5f, 8.f, 3.5f, 4.7f, 5.3f, 10.f, 1.f, 2.8f, 3.f, 2.3f},
   {"M6", 6.f, 1.f, 10.f, 5.f, 3.f, 10.f, 4.f, 5.2f, 6.4f, 12.f, 1.6f, 3.3f, 4.f, 2.5f},
   {"M8", 8.f, 1.25f, 13.f, 6.f, 4.f, 13.f, 5.3f, 6.8f, 8.4f, 16.f, 1.6f, 4.4f, 5.f, 3.5f},
   {"M10", 10.f, 1.5f, 16.f, 8.f, 5.f, 16.f, 6.4f, 8.4f, 10.5f, 20.f, 2.f, 5.5f, 6.f, 4.4f},
   {"M12", 12.f, 1.75f, 18.f, 10.f, 6.f, 18.f, 7.5f, 10.8f, 13.f, 24.f, 2.5f, 6.5f, 8.f, 4.6f},
}};

/// \brief returns the size for the value of a Size parameter, clamped to the table.
const MetricSize& metricSize(float choice);

/// \brief returns the same table as GLSL functions (metricDiameter, metricPitch, ...) that take the Size value, so the
/// shader and the exported mesh cannot disagree.
std::string metricSizesGlsl();

#endif  // METRICSIZES_H

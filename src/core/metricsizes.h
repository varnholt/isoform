#ifndef METRICSIZES_H
#define METRICSIZES_H

#include <array>
#include <string>

/// \brief the ISO and DIN dimensions of one metric screw size and its nuts and washer, in mm. Sizes a standard leaves out
/// (M2 and M2.5 button heads, lock nuts, flange nuts and cap nuts, and the M3 cap nut) continue the row of the others.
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
   float button_head;         //!< ISO 7380-1: head diameter
   float button_height;       //!< ISO 7380-1
   float button_key;          //!< ISO 7380-1: hexagon socket across flats
   float button_depth;        //!< ISO 7380-1: least depth of the socket
   float set_key;             //!< ISO 4026: hexagon socket across flats
   float set_depth;           //!< ISO 4026: least depth of the socket
   float lock_flats;          //!< DIN 985: M10 and M12 are wider than the plain nut
   float lock_height;         //!< DIN 985: with the collar that holds the plastic ring
   float flange_flats;        //!< DIN 6923
   float flange_diameter;     //!< DIN 6923
   float flange_edge;         //!< DIN 6923: least thickness of the flange at its rim; not standardised below M5
   float flange_height;       //!< DIN 6923: with the flange
   float cap_diameter;        //!< DIN 1587: diameter of the dome; its hexagon is as high as the plain nut
   float cap_height;          //!< DIN 1587: with the dome
   float cap_depth;           //!< DIN 1587: depth of the bore
   float hole_fine;           //!< ISO 273: clearance hole, fine series
   float hole_medium;         //!< ISO 273: clearance hole, medium series
   float hole_coarse;         //!< ISO 273: clearance hole, coarse series
   float counterbore;         //!< DIN 974-1, series 1: pocket for a socket head; M2 and M2.5 continue the row
};

/// \brief the sizes in the order of the parts' Size choices.
inline constexpr std::array<MetricSize, 9> metric_sizes{{
   {"M2", 2.f,  0.4f, 3.8f, 1.5f, 1.f,  4.f, 1.4f, 1.6f, 2.2f, 5.f,  0.3f, 1.2f, 1.3f, 0.6f, 3.5f, 1.3f,
    1.3f, 0.7f, 0.9f, 0.8f, 4.f,  2.8f, 4.f, 5.4f, 0.5f, 2.6f, 3.6f, 4.2f, 2.9f, 2.2f, 2.4f, 2.6f, 4.3f},
   {"M2.5", 2.5f,  0.45f, 4.5f, 2.f, 1.1f, 5.f, 1.7f, 2.f,  2.7f, 6.f,  0.5f, 1.45f, 1.5f, 0.9f, 4.7f, 1.5f,
    1.5f,   0.85f, 1.3f,  1.2f, 5.f, 3.5f, 5.f, 6.7f, 0.6f, 3.3f, 4.5f, 5.2f, 3.6f,  2.7f, 2.9f, 3.1f, 5.f},
   {"M3", 3.f,   0.5f, 5.5f, 2.5f, 1.3f, 5.5f, 2.f, 2.4f, 3.2f, 7.f, 0.5f, 1.7f, 2.f,  1.2f, 5.7f, 1.65f,
    2.f,  1.04f, 1.5f, 1.2f, 5.5f, 4.f,  5.5f, 8.f, 0.7f, 4.f,  5.f, 6.2f, 4.3f, 3.2f, 3.4f, 3.6f, 6.5f},
   {"M4", 4.f,  0.7f, 7.f,  3.f, 2.f, 7.f, 2.8f, 3.2f, 4.3f,  9.f,  0.8f, 2.3f, 2.5f, 1.8f, 7.6f, 2.2f,
    2.5f, 1.3f, 2.f,  1.5f, 7.f, 5.f, 7.f, 10.f, 0.9f, 4.65f, 6.5f, 8.f,  5.5f, 4.3f, 4.5f, 4.8f, 8.f},
   {"M5", 5.f,   0.8f, 8.5f, 4.f, 2.5f, 8.f, 3.5f,  4.7f, 5.3f, 10.f, 1.f,  2.8f, 3.f,  2.3f, 9.5f, 2.75f,
    3.f,  1.56f, 2.5f, 2.f,  8.f, 5.f,  8.f, 11.8f, 1.f,  5.f,  7.5f, 10.f, 7.5f, 5.3f, 5.5f, 5.8f, 10.f},
   {"M6", 6.f,   1.f, 10.f, 5.f,  3.f, 10.f, 4.f,   5.2f, 6.4f, 12.f, 1.6f, 3.3f, 4.f,  2.5f, 10.5f, 3.3f,
    4.f,  2.08f, 3.f, 2.f,  10.f, 6.f, 10.f, 14.2f, 1.1f, 6.f,  9.5f, 12.f, 8.f,  6.4f, 6.6f, 7.f,   11.f},
   {"M8", 8.f,  1.25f, 13.f, 6.f,  4.f, 13.f, 5.3f,  6.8f, 8.4f, 16.f,  1.6f, 4.4f, 5.f,  3.5f, 14.f, 4.4f,
    5.f,  2.6f, 4.f,   3.f,  13.f, 8.f, 13.f, 17.9f, 1.2f, 8.f,  12.5f, 15.f, 11.f, 8.4f, 9.f,  10.f, 15.f},
   {"M10", 10.f,  1.5f, 16.f, 8.f,  5.f,  16.f, 6.4f,  8.4f, 10.5f, 20.f, 2.f,  5.5f, 6.f,   4.4f, 17.5f, 5.5f,
    6.f,   3.12f, 5.f,  4.f,  17.f, 10.f, 15.f, 21.8f, 1.5f, 10.f,  15.f, 18.f, 13.f, 10.5f, 11.f, 12.f,  18.f},
   {"M12", 12.f,  1.75f, 18.f, 10.f, 6.f,  18.f, 7.5f, 10.8f, 13.f, 24.f, 2.5f, 6.5f, 8.f,  4.6f,  21.f,  6.6f,
    8.f,   4.16f, 6.f,   4.8f, 19.f, 12.f, 18.f, 26.f, 1.8f,  12.f, 17.f, 22.f, 16.f, 13.f, 13.5f, 14.5f, 20.f},
}};

/// \brief returns the size for the value of a Size parameter, clamped to the table.
const MetricSize& metricSize(float choice);

/// \brief returns the same table as GLSL functions (metricDiameter, metricPitch, ...) that take the Size value, so the
/// shader and the exported mesh cannot disagree.
std::string metricSizesGlsl();

#endif  // METRICSIZES_H

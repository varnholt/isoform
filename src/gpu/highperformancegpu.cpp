// Compiled into each program that renders (see fast_gpu in CMakeLists.txt), since the drivers look for these values
// in the program file itself, not in a library linked into it.
//
// On laptops with a second, faster graphics chip, these exported values ask the NVIDIA and AMD drivers to run the
// program on it. The built-in chip renders the raymarched view many times slower and builds big shaders far slower.

#ifdef _WIN32
extern "C"
{
   __declspec(dllexport) unsigned long NvOptimusEnablement = 1;
   __declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}
#endif

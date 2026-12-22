#pragma once
#include <expected>
#include <stop_token>
#include <string>
#include "core/marchingtetrahedra.h"

struct RemeshSettings
{
   size_t target_triangles;
   float feature_angle = 40.f;
   int relaxation_passes = 3;
};

struct RemeshResult
{
   Mesh mesh;
   bool reached_target;
   size_t collapses;
   size_t relaxed;
};

// Samples must enclose the entire surface. A constrained result may exceed the budget.
std::expected<RemeshResult, std::string>
remesh(const DistanceGrid& grid, RemeshSettings settings, Mesh input = {}, std::stop_token stop = {});

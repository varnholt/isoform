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
   // Positive values enable local plane-error reduction in millimetres.
   // Redundant planar edges can then disappear even below the budget.
   float deviation = 0.f;
   bool optimize_diagonals = false;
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

// Final budget pass for an already validated, closed triangle mesh.
// Creases become a cost, but winding and connectivity remain mandatory.
std::expected<size_t, std::string> reduceToBudget(Mesh& mesh, size_t budget, float crease, std::stop_token stop = {});

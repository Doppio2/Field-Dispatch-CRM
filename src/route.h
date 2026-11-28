#pragma once

#include <cstdint>
#include <span>
#include <vector>

namespace dispatch
{

struct Visit_Point
{
    std::int64_t id;
    double x;
    double y;
};

struct Route_Result
{
    std::vector<Visit_Point> original;
    std::vector<Visit_Point> optimized;
    double original_length;
    double optimized_length;
    double elapsed_ms;
};

// Coordinates are in km. Lengths include departure from and return to the depot.
Route_Result
optimize_route(std::span<const Visit_Point> visits, Visit_Point depot);

}

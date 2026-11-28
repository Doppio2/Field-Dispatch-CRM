#include "route.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <iostream>

namespace
{

using dispatch::Visit_Point;
using dispatch::optimize_route;

constexpr Visit_Point depot{0, 0.0, 0.0};
constexpr double tolerance = 1e-9;

bool
expect(bool condition, const char *message)
{
    if(!condition)
    {
        std::cerr << message << '\n';
    }

    return condition;
}

bool
handles_empty_and_single_visit()
{
    const auto empty = optimize_route({}, depot);
    const std::array visits{Visit_Point{17, 3.0, 4.0}};
    const auto single = optimize_route(visits, depot);

    return expect(empty.original.empty() && empty.optimized.empty(), "Empty input must yield empty routes.") &&
           expect(empty.original_length == 0.0 && empty.optimized_length == 0.0, "Empty route must have zero length.") &&
           expect(single.original_length == 10.0 && single.optimized_length == 10.0, "Route must return to the depot.") &&
           expect(single.optimized.size() == 1 && single.optimized.front().id == 17, "Single visit must be preserved.");
}

bool
shortens_crossing_route()
{
    const std::array visits{Visit_Point{1, 1.0, 1.0}, Visit_Point{2, 1.0, 0.0}, Visit_Point{3, 0.0, 1.0}};
    const auto result = optimize_route(visits, depot);
    const auto repeat = optimize_route(visits, depot);

    return expect(std::abs(result.original_length - (2.0 + 2.0*std::sqrt(2.0))) < tolerance, "Original length is incorrect.") &&
           expect(std::abs(result.optimized_length - 4.0) < tolerance, "Optimized route should follow the square perimeter.") &&
           expect(std::ranges::is_permutation(visits, result.optimized, {}, &Visit_Point::id, &Visit_Point::id), "Every visit must be preserved.") &&
           expect(std::ranges::equal(result.optimized, repeat.optimized, {}, &Visit_Point::id, &Visit_Point::id), "Optimization must be deterministic.") &&
           expect(result.elapsed_ms >= 0.0, "Elapsed time cannot be negative.");
}

bool
improves_nearest_neighbor_route()
{
    const std::array visits{
        Visit_Point{1, 1.0, 0.0}, Visit_Point{2, 0.0, 2.0}, Visit_Point{3, 1.0, 1.0},
        Visit_Point{4, 4.0, 0.0}, Visit_Point{5, 4.0, 3.0},
    };
    const auto result = optimize_route(visits, depot);
    const double nearest_neighbor_length = 9.0 + std::sqrt(2.0) + std::sqrt(17.0);

    return expect(result.optimized_length < nearest_neighbor_length - tolerance, "2-opt should improve the nearest-neighbor route.");
}

bool
keeps_original_order_when_tied()
{
    const std::array visits{Visit_Point{1, 3.0, 0.0}, Visit_Point{2, 2.0, 0.0}, Visit_Point{3, 1.0, 0.0}};
    const auto result = optimize_route(visits, depot);

    return expect(result.original_length == 6.0 && result.optimized_length == 6.0, "Tied routes must have the same length.") &&
           expect(std::ranges::equal(visits, result.optimized, {}, &Visit_Point::id, &Visit_Point::id), "Keep the original order on a tie.");
}

}

int
main()
{
    const bool empty_and_single = handles_empty_and_single_visit();
    const bool crossing_route = shortens_crossing_route();
    const bool improved_heuristic = improves_nearest_neighbor_route();
    const bool tied_routes = keeps_original_order_when_tied();

    return empty_and_single && crossing_route && improved_heuristic && tied_routes ? EXIT_SUCCESS : EXIT_FAILURE;
}

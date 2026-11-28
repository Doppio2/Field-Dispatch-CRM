#include "route.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <utility>

namespace dispatch
{
namespace
{

constexpr double minimum_improvement = 1e-9;
constexpr int maximum_improvement_passes = 16;

double
distance(Visit_Point a, Visit_Point b)
{
    return std::hypot(a.x - b.x, a.y - b.y);
}

double
route_length(std::span<const Visit_Point> visits, Visit_Point depot)
{
    double length = 0.0;
    Visit_Point previous = depot;
    for(const Visit_Point &visit : visits)
    {
        length += distance(previous, visit);
        previous = visit;
    }

    return length + distance(previous, depot);
}

std::vector<Visit_Point>
nearest_neighbor_route(std::span<const Visit_Point> visits, Visit_Point depot)
{
    std::vector<Visit_Point> remaining(visits.begin(), visits.end());
    std::vector<Visit_Point> route;
    route.reserve(visits.size());

    Visit_Point current = depot;
    while(!remaining.empty())
    {
        // min_element keeps the first remaining visit when distances tie.
        const auto nearest = std::ranges::min_element(remaining, {}, [current](Visit_Point visit)
        {
            return distance(current, visit);
        });

        current = *nearest;
        route.push_back(current);
        remaining.erase(nearest);
    }

    return route;
}

bool
improve_route(std::vector<Visit_Point> &route, Visit_Point depot)
{
    double best_gain = minimum_improvement;
    std::size_t best_first = 0;
    std::size_t best_last = 0;

    // A 2-opt reversal changes only the two edges at the ends of the segment.
    for(std::size_t first = 0;
        first + 1 < route.size();
        ++first)
    {
        const Visit_Point before = first == 0 ? depot : route[first - 1];
        for(std::size_t last = first + 1;
            last < route.size();
            ++last)
        {
            const Visit_Point after = last + 1 == route.size() ? depot : route[last + 1];
            const double original_edges = distance(before, route[first]) + distance(route[last], after);
            const double reversed_edges = distance(before, route[last]) + distance(route[first], after);
            const double gain = original_edges - reversed_edges;
            if(gain > best_gain)
            {
                best_gain = gain;
                best_first = first;
                best_last = last;
            }
        }
    }

    if(best_first == best_last)
    {
        return false;
    }

    std::ranges::reverse(std::span{route}.subspan(best_first, best_last - best_first + 1));

    return true;
}

}

Route_Result
optimize_route(std::span<const Visit_Point> visits, Visit_Point depot)
{
    const auto start = std::chrono::steady_clock::now();
    Route_Result result{};
    result.original.assign(visits.begin(), visits.end());
    result.original_length = route_length(visits, depot);

    auto candidate = nearest_neighbor_route(visits, depot);
    for(int pass = 0;
        pass < maximum_improvement_passes;
        ++pass)
    {
        if(!improve_route(candidate, depot))
        {
            break;
        }
    }

    const double candidate_length = route_length(candidate, depot);
    if(result.original_length - candidate_length > minimum_improvement)
    {
        result.optimized = std::move(candidate);
        result.optimized_length = candidate_length;
    }
    else
    {
        result.optimized = result.original;
        result.optimized_length = result.original_length;
    }

    result.elapsed_ms = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - start).count();

    return result;
}

}

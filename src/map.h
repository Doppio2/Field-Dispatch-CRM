#pragma once

#include "route.h"

class QGraphicsView;

namespace dispatch
{
inline constexpr Visit_Point depot{0, 0.0, 0.0};

void draw_route_map(QGraphicsView &view,
                    std::span<const Visit_Point> visits,
                    const Route_Result *route);
}

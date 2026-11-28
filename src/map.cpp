#include "map.h"

#include <QBrush>
#include <QColor>
#include <QFont>
#include <QGraphicsScene>
#include <QGraphicsSimpleTextItem>
#include <QGraphicsView>
#include <QPainterPath>
#include <QPen>

#include <algorithm>

namespace dispatch
{
namespace
{
constexpr QRectF map_bounds{0.0, 0.0, 520.0, 380.0};
constexpr double margin = 36.0;

struct Map_Projection
{
    double center_x;
    double center_y;
    double scale;
};

Map_Projection
map_projection(std::span<const Visit_Point> visits)
{
    double min_x = depot.x;
    double max_x = depot.x;
    double min_y = depot.y;
    double max_y = depot.y;

    for(const Visit_Point &visit : visits)
    {
        min_x = std::min(min_x, visit.x);
        max_x = std::max(max_x, visit.x);
        min_y = std::min(min_y, visit.y);
        max_y = std::max(max_y, visit.y);
    }

    return {
        (min_x + max_x) / 2.0,
        (min_y + max_y) / 2.0,
        std::min((map_bounds.width() - 2.0*margin) / std::max(2.0, max_x - min_x),
                 (map_bounds.height() - 2.0*margin) / std::max(2.0, max_y - min_y)),
    };
}

QPointF
map_position(Map_Projection projection, Visit_Point visit)
{
    return map_bounds.center() + QPointF((visit.x - projection.center_x)*projection.scale,
                                        (projection.center_y - visit.y)*projection.scale);
}

void
draw_path(QGraphicsScene &scene,
          Map_Projection projection,
          std::span<const Visit_Point> visits,
          const QPen &pen)
{
    const QPointF start = map_position(projection, depot);
    QPainterPath path(start);
    for(const Visit_Point &visit : visits)
    {
        path.lineTo(map_position(projection, visit));
    }
    path.lineTo(start);
    scene.addPath(path, pen);
}
}

void
draw_route_map(QGraphicsView &view,
               std::span<const Visit_Point> visits,
               const Route_Result *route)
{
    QGraphicsScene &scene = *view.scene();
    scene.clear();
    scene.setSceneRect(map_bounds);

    const QPen grid(QColor(44, 59, 67));
    for(int x = 20;
        x < map_bounds.width();
        x += 24)
    {
        scene.addLine(x, 0, x, map_bounds.height(), grid);
    }
    for(int y = 20;
        y < map_bounds.height();
        y += 24)
    {
        scene.addLine(0, y, map_bounds.width(), y, grid);
    }

    const Map_Projection projection = map_projection(visits);
    const QColor teal(84, 220, 197);
    if(route)
    {
        draw_path(scene, projection, route->original, QPen(QColor(233, 170, 104), 2, Qt::DashLine));
        draw_path(scene, projection, route->optimized, QPen(teal, 2.5));
        visits = route->optimized;
    }

    int sequence = 0;
    for(const Visit_Point &visit : visits)
    {
        const QPointF position = map_position(projection, visit);
        scene.addEllipse(position.x() - 4, position.y() - 4, 8, 8,
                         QPen(QColor(21, 32, 38), 1), QBrush(teal));
        ++sequence;
        if(visits.size() <= 30)
        {
            QGraphicsSimpleTextItem *label = scene.addSimpleText(QString::number(sequence));
            label->setBrush(QColor(232, 248, 245));
            label->setFont(QFont(QStringLiteral("Segoe UI"), 9, QFont::DemiBold));
            label->setPos(position + QPointF(6, -17));
        }
    }

    const QPointF start = map_position(projection, depot);
    const QColor white(230, 242, 246);
    scene.addRect(start.x() - 5, start.y() - 5, 10, 10,
                  QPen(QColor(21, 32, 38), 1), QBrush(white));
    QGraphicsSimpleTextItem *label = scene.addSimpleText(QStringLiteral("База"));
    label->setBrush(white);
    label->setPos(start + QPointF(7, 4));

    view.fitInView(map_bounds, Qt::KeepAspectRatio);
}
}

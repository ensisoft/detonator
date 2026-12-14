// Copyright (C) 2020-2021 Sami Väisänen
// Copyright (C) 2020-2021 Ensisoft http://www.ensisoft.com
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with this program.  If not, see <https://www.gnu.org/licenses/>.

#include "config.h"

#include <algorithm>
#include <iostream>

#include "base/test_minimal.h"
#include "base/test_float.h"
#include "base/math.h"
#include "base/geometry.h"

#if !defined(UNIT_TEST_BUNDLE)
#  include "base/assert.cpp"
#endif

struct Point2D {
    float x, y;
};

bool operator==(const Point2D& lhs, const Point2D& rhs)
{
    return real::equals(lhs.x, rhs.x) &&
           real::equals(lhs.y, rhs.y);
}

inline Point2D GetPosition(const Point2D& p)
{ return p; }

void unit_test_math()
{
    TEST_CASE(test::Type::Feature)

    TEST_REQUIRE(math::RunningAvg(0.0f, 1, 5.0f) == real::float32(5.0f));
    TEST_REQUIRE(math::RunningAvg(5.0f, 2, 3.0f) == real::float32(4.0f));
    TEST_REQUIRE(math::RunningAvg(4.0f, 3, 10.0f) == real::float32(6.0f));
    TEST_REQUIRE(math::RunningAvg(6.0f, 4, -10.0f) == real::float32(2.0f));
}

void unit_test_triangle_winding_order()
{
    TEST_CASE(test::Type::Feature)

    const Point2D a = {1.0f,  0.0f};
    const Point2D b = {2.0f,  1.0f};
    const Point2D c = {2.0f, -1.0f};

    TEST_REQUIRE(base::FindTriangleWindingOrder(a, b, c) == base::TriangleWindingOrder::Clockwise);
    TEST_REQUIRE(base::FindTriangleWindingOrder(c, b, a) == base::TriangleWindingOrder::CounterClockwise);
    TEST_REQUIRE(base::FindTriangleWindingOrder(a, a, a) == base::TriangleWindingOrder::Indeterminate);
}

void unit_test_convex_hull()
{
    TEST_CASE(test::Type::Feature)

    std::vector<Point2D> points;
    points.push_back({2.0f, 2.0f});
    points.push_back({4.0f, 4.0f});
    points.push_back({4.0f, 1.0f}); // inside
    points.push_back({5.0f, 2.0f}); // inside
    points.push_back({6.0f, 1.0f}); // inside
    points.push_back({4.0f, -1.0f});
    points.push_back({8.0f, 2.0f});

    const std::vector<Point2D> expected = {
        {2.0f, 2.0f},
        {4.0f, 4.0f},
        {8.0f, 2.0f},
        {4.0f, -1.0f}
    };

    for (size_t i=0; i<points.size(); ++i)
    {
        auto ret = base::FindConvexHull(points);
        for (const auto& p : ret)
            std::cout << "(" << p.x << "," << p.y << ") ";
        std::cout << std::endl;

        TEST_REQUIRE(ret.size() == expected.size());
        for (size_t i=0; i<ret.size(); ++i)
            TEST_REQUIRE(ret[i] == expected[i]);

        std::rotate(points.begin(), points.begin() +1 , points.end());
    }
}

void unit_test_triangulate_polygon()
{
    TEST_CASE(test::Type::Feature)

    auto SignedArea = [](const std::vector<Point2D>& points, const std::vector<uint32_t>& indices, size_t triangle) {
        const auto& a = points[indices[triangle*3+0]];
        const auto& b = points[indices[triangle*3+1]];
        const auto& c = points[indices[triangle*3+2]];
        return 0.5f * ((b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x));
    };
    auto TotalArea = [&](const std::vector<Point2D>& points, const std::vector<uint32_t>& indices) {
        float area = 0.0f;
        for (size_t i=0; i<indices.size()/3; ++i)
        {
            const auto a = SignedArea(points, indices, i);
            // all the triangles must be counter-clockwise
            TEST_REQUIRE(a > 0.0f);
            area += a;
        }
        return area;
    };

    std::vector<uint32_t> indices;

    // too few points or no area
    TEST_REQUIRE(!base::TriangulatePolygon(std::vector<Point2D>{{0.0f, 0.0f}, {1.0f, 0.0f}}, indices));
    TEST_REQUIRE(indices.empty());
    TEST_REQUIRE(!base::TriangulatePolygon(std::vector<Point2D>{{0.0f, 0.0f}, {1.0f, 0.0f}, {2.0f, 0.0f}}, indices));
    TEST_REQUIRE(indices.empty());

    // triangle, ccw and cw
    {
        std::vector<Point2D> ccw = {{0.0f, 0.0f}, {1.0f, 0.0f}, {0.0f, 1.0f}};
        TEST_REQUIRE(base::TriangulatePolygon(ccw, indices));
        TEST_REQUIRE(indices.size() == 3);
        TEST_REQUIRE(real::equals(TotalArea(ccw, indices), 0.5f));

        std::vector<Point2D> cw = {{0.0f, 0.0f}, {0.0f, 1.0f}, {1.0f, 0.0f}};
        TEST_REQUIRE(base::TriangulatePolygon(cw, indices));
        TEST_REQUIRE(indices.size() == 3);
        TEST_REQUIRE(real::equals(TotalArea(cw, indices), 0.5f));
    }

    // quad, ccw and cw
    {
        std::vector<Point2D> ccw = {{0.0f, 0.0f}, {2.0f, 0.0f}, {2.0f, 2.0f}, {0.0f, 2.0f}};
        TEST_REQUIRE(base::TriangulatePolygon(ccw, indices));
        TEST_REQUIRE(indices.size() == 6);
        TEST_REQUIRE(real::equals(TotalArea(ccw, indices), 4.0f));

        std::vector<Point2D> cw(ccw.rbegin(), ccw.rend());
        TEST_REQUIRE(base::TriangulatePolygon(cw, indices));
        TEST_REQUIRE(indices.size() == 6);
        TEST_REQUIRE(real::equals(TotalArea(cw, indices), 4.0f));
    }

    // concave L shape (area 3), in both windings
    {
        std::vector<Point2D> ccw = {
            {0.0f, 0.0f}, {2.0f, 0.0f}, {2.0f, 1.0f}, {1.0f, 1.0f}, {1.0f, 2.0f}, {0.0f, 2.0f}
        };
        TEST_REQUIRE(base::TriangulatePolygon(ccw, indices));
        TEST_REQUIRE(indices.size() == 4 * 3);
        TEST_REQUIRE(real::equals(TotalArea(ccw, indices), 3.0f));

        std::vector<Point2D> cw(ccw.rbegin(), ccw.rend());
        TEST_REQUIRE(base::TriangulatePolygon(cw, indices));
        TEST_REQUIRE(indices.size() == 4 * 3);
        TEST_REQUIRE(real::equals(TotalArea(cw, indices), 3.0f));
    }

    // collinear vertex doesn't produce triangles of its own
    {
        std::vector<Point2D> points = {{0.0f, 0.0f}, {1.0f, 0.0f}, {2.0f, 0.0f}, {2.0f, 2.0f}, {0.0f, 2.0f}};
        TEST_REQUIRE(base::TriangulatePolygon(points, indices));
        TEST_REQUIRE(real::equals(TotalArea(points, indices), 4.0f));
    }
}

void unit_test_rect_circle_intersection()
{
    TEST_CASE(test::Type::Feature)

    // outside any edge
    TEST_REQUIRE(!base::TestRectCircleIntersection(0.0f, 100.0f, 0.0f, 100.0f, 110.0f, 50.0f, 10.0f));
    TEST_REQUIRE(!base::TestRectCircleIntersection(0.0f, 100.0f, 0.0f, 100.0f, -10.0f, 50.0f, 10.0f));
    TEST_REQUIRE(!base::TestRectCircleIntersection(0.0f, 100.0f, 0.0f, 100.0f,  50.0f, 110.0f, 10.0f));
    TEST_REQUIRE(!base::TestRectCircleIntersection(0.0f, 100.0f, 0.0f, 100.0f,  50.0f, -10.0f, 10.0f));

    // intersecting any edge
    TEST_REQUIRE(base::TestRectCircleIntersection(0.0f, 100.0f, 0.0f, 100.0f, 110.0f, 50.0f, 15.0f));
    TEST_REQUIRE(base::TestRectCircleIntersection(0.0f, 100.0f, 0.0f, 100.0f, -10.0f, 50.0f, 15.0f));
    TEST_REQUIRE(base::TestRectCircleIntersection(0.0f, 100.0f, 0.0f, 100.0f,  50.0f, 110.0f, 15.0f));
    TEST_REQUIRE(base::TestRectCircleIntersection(0.0f, 100.0f, 0.0f, 100.0f,  50.0f, -10.0f, 15.0f));

    // inside the rect
    TEST_REQUIRE(base::TestRectCircleIntersection(0.0f, 100.0f, 0.0f, 100.0f, 50.0f, 50.0f, 10.0f));
}

void unit_test_rect_line_intersection()
{
    // testing rectangle is 100x50 units, centered around the origin.
    auto test = [](float x1, float y1, float x2, float y2) {
        return base::TestRectLineIntersection(-50.0f, // left
                                                50.0f, // right
                                               -25.0f, // top
                                                25.0f, // bottom
                                               x1, y1, x2, y2);
    };

    // vertical lines. special because of vertical lines have no slope.
    // to the left of the rect
    TEST_REQUIRE(!test(-51.0f, -10.0f, -51.0f, 10.0f));
    // to the right of the rect
    TEST_REQUIRE(!test(51.0f, -10.0f, 51.0f, 10.0f));
    // above the rect
    TEST_REQUIRE(!test(0.0f, -30.0f, 0.0f, -50.0f));
    // below the rect
    TEST_REQUIRE(!test(0.0f, 30.0f, 0.0f, 50.0f));
    // goes through the rect vertically
    TEST_REQUIRE(test(0.0f, -30.0f, 0.0f, 30.0f));
    // begins inside the rect and extends above
    TEST_REQUIRE(test(0.0f, 0.0f, 0.0f, -30.0f));
    // begins inside the rect and extends below
    TEST_REQUIRE(test(0.0f, 0.0f, 0.0f, 30.0f));
    // begins above the rect and extends inside the rect
    TEST_REQUIRE(test(0.0f, -70.0f, 0.0f, 0.0f));
    // begins below the rect and extends inside the rect
    TEST_REQUIRE(test(0.0f, 70.0f, 0.0f, 0.0f));
    // completely inside the rect
    TEST_REQUIRE(test(0.0f, -10.0f, 0.0f, 10.0f));

    // horizontal lines
    // to the left of the rect
    TEST_REQUIRE(!test(-70.0f, 0.0f, -60.0f, 0.0f));
    // to the right of the rect
    TEST_REQUIRE(!test(70.0f, 0.0f, 90.0f, 0.0f));
    // above the rect
    TEST_REQUIRE(!test(-20.0f, -30.0f, 40.0f, -30.0f));
    // below the rect
    TEST_REQUIRE(!test(-20.0f, 30.0f, 20.0f, 30.0f));
    // goes through the rect horizontally
    TEST_REQUIRE(test(-70.0f, 0.0f, 70.0f, 0.0f));
    // begins inside the rect and extends to the right
    TEST_REQUIRE(test(0.0f, 0.0f, 70.0f, 0.0f));
    // begins outside the rect and extends inside
    TEST_REQUIRE(test(-70.0f, 0.0f, 0.0f, 0.0f));
    // completely inside the rect
    TEST_REQUIRE(test(-30.0f, 0.0f, 30.0f, 0.0f));

    // sloping cases. one point inside the rect
    // ends inside the rect, positive slope
    TEST_REQUIRE(test(-30.0f, -30.0f, -0.0f, -10.0f));
    TEST_REQUIRE(test(-70.0f,  10.0f, -40.0f, 20.0f));
    // ends inside the rect, negative slope
    TEST_REQUIRE(test(-30.0f, 40.0f, 10.0f, 10.0f));
    // begins inside the rect, positive slope
    TEST_REQUIRE(test(30.0f, 20.0f, 60.0f, 40.0f));
    // begins inside the rect, negative slope
    TEST_REQUIRE(test(30.0f, 20.0f, 60.0f, -40.0f));

    // sloping cases. both points outside the rect.
    // negative slope, intersects with the left edge
    TEST_REQUIRE(test(-70.0f, 0.0f, -10.0f, 30.0f));
    // positive slope, intersects with the right edge
    TEST_REQUIRE(test(10.0f, 40.0f, 60.0f, 0.0f));

    // positive slope, intersects with the top and bottom edge
    TEST_REQUIRE(test(-30.0f, -45.0f, 20.0f, 50.0f));
    // negative slope
    TEST_REQUIRE(test(-30.0f, 40.0f, 80.0f, -50.0f));

    // sloping but above the rect
    TEST_REQUIRE(!test(-10.0f, -30.0f, 10.0f, -50.0f));
    // sloping but below the rect
    TEST_REQUIRE(!test(-30.0f, 30.0f, 10.0f, 50.0f));
}

void unit_test_math_transform_direction_and_normal()
{
    // non-uniform scale such as camera zoom (x,y scaled, z not)
    const auto zoom = glm::scale(glm::mat4(1.0f), glm::vec3(2.0f, 2.0f, 1.0f));

    // a direction is consistent with how the matrix transforms geometry.
    const auto dir = math::TransformDirection(zoom, glm::vec3(1.0f, 0.0f, 1.0f));
    const auto expected_dir = glm::normalize(glm::vec3(2.0f, 0.0f, 1.0f));
    TEST_REQUIRE(math::equals(dir.x, expected_dir.x));
    TEST_REQUIRE(math::equals(dir.y, expected_dir.y));
    TEST_REQUIRE(math::equals(dir.z, expected_dir.z));

    // a normal uses the inverse transpose and stays perpendicular to the surface.
    const auto normal = math::TransformNormal(zoom, glm::vec3(1.0f, 0.0f, 1.0f));
    const auto expected_normal = glm::normalize(glm::vec3(0.5f, 0.0f, 1.0f));
    TEST_REQUIRE(math::equals(normal.x, expected_normal.x));
    TEST_REQUIRE(math::equals(normal.y, expected_normal.y));
    TEST_REQUIRE(math::equals(normal.z, expected_normal.z));

    // translation doesn't affect directions
    const auto move = glm::translate(glm::mat4(1.0f), glm::vec3(10.0f, 20.0f, 30.0f));
    const auto moved = math::TransformDirection(move, glm::vec3(0.0f, 1.0f, 0.0f));
    TEST_REQUIRE(math::equals(moved.x, 0.0f));
    TEST_REQUIRE(math::equals(moved.y, 1.0f));
    TEST_REQUIRE(math::equals(moved.z, 0.0f));
}

EXPORT_TEST_MAIN(
int test_main(int argc, char* argv[])
{
    unit_test_math();
    unit_test_math_transform_direction_and_normal();
    unit_test_triangle_winding_order();
    unit_test_convex_hull();
    unit_test_triangulate_polygon();
    unit_test_rect_circle_intersection();
    unit_test_rect_line_intersection();
    return 0;
}
) // TEST_MAIN

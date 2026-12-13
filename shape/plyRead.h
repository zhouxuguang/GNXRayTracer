#ifndef GNXRAYTRACE_PLY_READER_BNHNVJNSD_INCLUDE_H
#define GNXRAYTRACE_PLY_READER_BNHNVJNSD_INCLUDE_H

#include "core/Geometry.h"
#include <fstream>
#include <limits>
#include <string>
#include <vector>

namespace pbr
{

// The tutorial's .3d format stores positions followed by zero-based triangle indices.
inline bool ReadTriangleMesh3d(const std::string &filename, std::vector<Point3f> &vertices,
                               std::vector<int> &indices, std::string &error)
{
    auto fail = [&](const char *message)
    {
        error = filename + ": " + message;
        return false;
    };
    std::ifstream file(filename);
    if (!file)
        return fail("cannot open mesh file");

    std::string vertexLabel, faceLabel;
    int vertexCount, faceCount;
    if (!(file >> vertexLabel >> vertexCount >> faceLabel >> faceCount) ||
        vertexLabel != "vertex" || faceLabel != "face" ||
        vertexCount <= 0 || faceCount <= 0 || faceCount > std::numeric_limits<int>::max() / 3)
        return fail("invalid mesh header");

    for (int i = 0; i < vertexCount; ++i)
    {
        Point3f p;
        if (!(file >> p.x >> p.y >> p.z) ||
            !std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z))
            return fail("invalid vertex position");
        vertices.push_back(p);
    }
    for (int i = 0; i < faceCount; ++i)
    {
        int corners, a, b, c;
        if (!(file >> corners >> a >> b >> c) || corners != 3 ||
            std::min({a, b, c}) < 0 || std::max({a, b, c}) >= vertexCount)
            return fail("invalid triangle indices");
        indices.insert(indices.end(), {a, b, c});
    }
    return true;
}

} // namespace pbr

#endif

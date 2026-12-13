
#ifndef PBR_MEDIA_GRID_H
#define PBR_MEDIA_GRID_H

#include "core/Medium.h"
#include "core/Transform.h"
#include <vector>

namespace pbr
{

// 密度参与介质
class GridDensityMedium : public Medium
{
public:
    GridDensityMedium(const Spectrum &sigma_a, const Spectrum &sigma_s, Float g,
                      int nx, int ny, int nz, const Transform &mediumToWorld,
                      std::vector<Float> density);

    Float Density(const Point3f &p) const;
    Float D(const Point3i &p) const
    {
        Bounds3i sampleBounds(Point3i(0, 0, 0), Point3i(nx, ny, nz));
        if (!InsideExclusive(p, sampleBounds))
            return 0;
        return density[(std::size_t(p.z) * ny + p.y) * nx + p.x];
    }
    Spectrum Sample(const Ray &ray, Sampler &sampler, MemoryArena &arena,
                    MediumInteraction *mi) const override;
    Spectrum Tr(const Ray &ray, Sampler &sampler) const override;

private:
    bool IntersectGrid(const Ray &worldRay, const Vector3f &unitDirection,
                       Float rayLength, Ray &gridRay, Float &tMin, Float &tMax) const;

    const Spectrum sigma_s;
    const Float g;
    const int nx, ny, nz;
    const Transform WorldToMedium;
    const std::vector<Float> density;
    const Float sigma_t, maxDensity;
};

// Read the reference renderer's ASCII .volume header and x-fastest density samples.
std::shared_ptr<Medium> LoadGridDensityMedium(const std::string &filename,
                                              const Transform &mediumToWorld, Float g,
                                              Float scatteringScale, std::string &error);

} // namespace pbr

#endif // PBR_MEDIA_GRID_H

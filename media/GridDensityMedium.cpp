
#include "GridDensityMedium.h"
#include "core/Sampler.h"
#include "core/Interaction.h"
#include <fstream>
#include <limits>
#include <utility>

namespace pbr
{

GridDensityMedium::GridDensityMedium(const Spectrum &sigma_a, const Spectrum &sigma_s,
                                     Float g, int nx, int ny, int nz,
                                     const Transform &mediumToWorld, std::vector<Float> density)
    : sigma_s(sigma_s), g(g), nx(nx), ny(ny), nz(nz),
      WorldToMedium(Inverse(mediumToWorld)), density(std::move(density)),
      sigma_t((sigma_a + sigma_s)[0]),
      maxDensity(*std::max_element(this->density.begin(), this->density.end()))
{
}

bool GridDensityMedium::IntersectGrid(const Ray &worldRay, const Vector3f &unitDirection,
                                      Float rayLength, Ray &gridRay, Float &tMin, Float &tMax) const
{
    // The parameter is world-space distance even after a nonuniform scale.
    gridRay = Ray(WorldToMedium(worldRay.o), WorldToMedium(unitDirection),
                  worldRay.tMax * rayLength);
    const Bounds3f bounds(Point3f(0, 0, 0), Point3f(1, 1, 1));
    return bounds.IntersectP(gridRay, &tMin, &tMax) && tMin < tMax;
}

Float GridDensityMedium::Density(const Point3f &p) const
{
    // Compute voxel coordinates and offsets for _p_
    Point3f pSamples(p.x * nx - .5f, p.y * ny - .5f, p.z * nz - .5f);
    Point3i pi = (Point3i)Floor(pSamples);
    Vector3f d = pSamples - (Point3f)pi;

    // Trilinearly interpolate density values to compute local density
    Float d00 = Lerp(d.x, D(pi), D(pi + Vector3i(1, 0, 0)));
    Float d10 = Lerp(d.x, D(pi + Vector3i(0, 1, 0)), D(pi + Vector3i(1, 1, 0)));
    Float d01 = Lerp(d.x, D(pi + Vector3i(0, 0, 1)), D(pi + Vector3i(1, 0, 1)));
    Float d11 = Lerp(d.x, D(pi + Vector3i(0, 1, 1)), D(pi + Vector3i(1, 1, 1)));
    Float d0 = Lerp(d.y, d00, d10);
    Float d1 = Lerp(d.y, d01, d11);
    return Lerp(d.z, d0, d1);
}

Spectrum GridDensityMedium::Sample(const Ray &rWorld, Sampler &sampler, MemoryArena &arena, MediumInteraction *mi) const
{
    const double majorant = double(maxDensity) * sigma_t;
    const Float rayLength = rWorld.d.Length();
    if (majorant == 0 || rayLength == 0)
        return Spectrum(1.f);
    const Vector3f unitDirection = rWorld.d / rayLength;
    Ray ray;
    Float tMin, tMax;
    if (!IntersectGrid(rWorld, unitDirection, rayLength, ray, tMin, tMax))
        return Spectrum(1.f);

    // Run delta-tracking iterations to sample a medium interaction
    double t = tMin;
    while (true)
    {
        t -= std::log1p(-double(sampler.Get1D())) / majorant;
        if (t >= tMax)
            break;
        if (Density(ray(Float(t))) / maxDensity > sampler.Get1D())
        {
            // Populate _mi_ with medium interaction information and return
            PhaseFunction *phase = ARENA_ALLOC(arena, HenyeyGreenstein)(g);
            *mi = MediumInteraction(rWorld.o + Float(t) * unitDirection, -unitDirection,
                                    rWorld.time, this,
                                    phase);
            return sigma_s / sigma_t;
        }
    }
    return Spectrum(1.f);
}

Spectrum GridDensityMedium::Tr(const Ray &rWorld, Sampler &sampler) const
{
    const double majorant = double(maxDensity) * sigma_t;
    const Float rayLength = rWorld.d.Length();
    if (majorant == 0 || rayLength == 0)
        return Spectrum(1.f);
    Ray ray;
    Float tMin, tMax;
    if (!IntersectGrid(rWorld, rWorld.d / rayLength, rayLength, ray, tMin, tMax))
        return Spectrum(1.f);

    // Perform ratio tracking to estimate the transmittance value
    Float Tr = 1;
    double t = tMin;
    while (true)
    {
        t -= std::log1p(-double(sampler.Get1D())) / majorant;
        if (t >= tMax)
            break;
        Tr *= 1 - Clamp(Density(ray(Float(t))) / maxDensity, 0.f, 1.f);
        if (Tr == 0)
            return Spectrum(0.f);
        // Added after book publication: when transmittance gets low,
        // start applying Russian roulette to terminate sampling.
        const Float rrThreshold = .1;
        if (Tr < rrThreshold)
        {
            Float q = std::max((Float).05, 1 - Tr);
            if (sampler.Get1D() < q)
                return 0;
            Tr /= 1 - q;
        }
    }
    return Spectrum(Tr);
}

std::shared_ptr<Medium> LoadGridDensityMedium(const std::string &filename,
                                              const Transform &mediumToWorld, Float g,
                                              Float scatteringScale, std::string &error)
{
    auto fail = [&](const char *message) -> std::shared_ptr<Medium>
    {
        error = filename + ": " + message;
        return nullptr;
    };
    std::ifstream file(filename);
    if (!file)
        return fail("cannot open volume file");

    auto readLabel = [&](const char *expected)
    {
        std::string label;
        return (file >> label) && label == expected;
    };
    int nx, ny, nz;
    if (!readLabel("nx") || !(file >> nx) || !readLabel("ny") || !(file >> ny) ||
        !readLabel("nz") || !(file >> nz) || nx <= 0 || ny <= 0 || nz <= 0)
        return fail("expected positive volume dimensions (nx, ny, nz)");

    Point3f p0, p1;
    if (!readLabel("p0") || !(file >> p0.x >> p0.y >> p0.z) ||
        !readLabel("p1") || !(file >> p1.x >> p1.y >> p1.z))
        return fail("expected volume bounds (p0, p1)");
    for (int axis = 0; axis < 3; ++axis)
    {
        const Float extent = p1[axis] - p0[axis];
        if (!std::isfinite(extent) || extent <= 0 || !std::isfinite(1 / extent))
            return fail("volume bounds must have finite, positive extents");
    }

    Spectrum sigmaA, sigmaS;
    if (!readLabel("sigma_a") || !(file >> sigmaA[0] >> sigmaA[1] >> sigmaA[2]) ||
        !readLabel("sigma_s") || !(file >> sigmaS[0] >> sigmaS[1] >> sigmaS[2]))
        return fail("expected RGB coefficients (sigma_a, sigma_s)");
    for (int channel = 0; channel < Spectrum::nSamples; ++channel)
    {
        if (!std::isfinite(sigmaA[channel]) || sigmaA[channel] < 0 ||
            !std::isfinite(sigmaS[channel]) || sigmaS[channel] < 0 ||
            !std::isfinite(sigmaA[channel] + scatteringScale * sigmaS[channel]))
            return fail("volume coefficients must be finite and non-negative");
    }
    sigmaS *= scatteringScale;
    const Spectrum sigmaT = sigmaA + sigmaS;
    if (sigmaT != Spectrum(sigmaT[0]))
        return fail("grid density tracking requires equal RGB extinction (sigma_a + sigma_s)");

    std::vector<Float> density;
    if (density.max_size() / nx / ny < std::size_t(nz))
        return fail("volume dimensions are too large");
    const std::size_t count = std::size_t(nx) * ny * nz;
    for (std::size_t i = 0; i < count; ++i)
    {
        Float value;
        if (!(file >> value) || !std::isfinite(value) || value < 0)
            return fail("expected nx * ny * nz finite, non-negative densities");
        density.push_back(value);
    }
    file >> std::ws;
    if (!file.eof())
        return fail("unexpected data after the density samples");

    const Vector3f extent = p1 - p0;
    const Transform gridToMedium = Translate(Vector3f(p0)) * Scale(extent.x, extent.y, extent.z);
    return std::make_shared<GridDensityMedium>(sigmaA, sigmaS, g, nx, ny, nz,
                                               mediumToWorld * gridToMedium, std::move(density));
}

} // namespace pbr


// media/homogeneous.cpp*
#include "HomogeneousMedium.h"
#include "core/Sampler.h"
#include "core/Interaction.h"

namespace pbr
{

// HomogeneousMedium Method Definitions
Spectrum HomogeneousMedium::Tr(const Ray &ray, Sampler &sampler) const
{
    return Exp(-sigma_t * std::min(ray.tMax * ray.d.Length(), MaxFloat));
}

Spectrum HomogeneousMedium::Sample(const Ray &ray, Sampler &sampler, MemoryArena &arena, MediumInteraction *mi) const
{
    // Sample a channel and distance along the ray
    int channel = std::min((int)(sampler.Get1D() * Spectrum::nSamples),
                           Spectrum::nSamples - 1);
    const Float u = sampler.Get1D();
    const Float rayLength = ray.d.Length();
    if (rayLength == 0)
    {
        return Spectrum(1.f);
    }
    const Float segmentLength = ray.tMax * rayLength;
    const Float dist = sigma_t[channel] > 0 ? -std::log1p(-u) / sigma_t[channel] : Infinity;
    const bool sampledMedium = dist < segmentLength;
    if (sampledMedium)
    {
        *mi = MediumInteraction(ray(dist / rayLength), -ray.d / rayLength, ray.time, this,
                                ARENA_ALLOC(arena, HenyeyGreenstein)(g));
    }

    // Compute the transmittance and sampling density
    Spectrum Tr = Exp(-sigma_t * std::min(std::min(dist, segmentLength), MaxFloat));

    // Return weighting factor for scattering from homogeneous medium
    Spectrum density = sampledMedium ? (sigma_t * Tr) : Tr;
    Float pdf = 0;
    for (int i = 0; i < Spectrum::nSamples; ++i)
        pdf += density[i];
    pdf *= 1 / (Float)Spectrum::nSamples;
    if (pdf == 0)
    {
        CHECK(Tr.IsBlack());
        pdf = 1;
    }
    return sampledMedium ? (Tr * sigma_s / pdf) : (Tr / pdf);
}

} // namespace pbr

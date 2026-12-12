
#ifndef PBR_INTEGRATORS_PATH_INCLUDE_H
#define PBR_INTEGRATORS_PATH_INCLUDE_H

#include "core/Integrator.h"
#include "core/LightDistribution.h"

namespace pbr
{

// 路径追踪积分器
class PathIntegrator : public SamplerIntegrator
{
public:
    PathIntegrator(int maxDepth, std::shared_ptr<Sampler> sampler,
                   Float rrThreshold = 1,
                   const std::string &lightSampleStrategy = "spatial");

    void Preprocess(const Scene &scene) override;

    Spectrum Li(const RayDifferential &ray, const Scene &scene,
                Sampler &sampler, MemoryArena &arena, int depth) const override;

private:
    Spectrum LiInternal(const RayDifferential &ray, const Scene &scene,
                        Sampler &sampler, MemoryArena &arena, int depth,
                        Spectrum beta, bool specularBounce) const;

    const int mMaxDepth;        // 光线弹射的最大深度
    const Float mRRThreshold;   //俄罗斯轮盘赌的阈值
    const std::string mLightSampleStrategy;
    std::unique_ptr<LightDistribution> mLightDistribution;
};

} // namespace pbr

#endif // PBR_INTEGRATORS_PATH_INCLUDE_H

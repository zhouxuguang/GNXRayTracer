#ifndef PBR_CORE_SCENE_H
#define PBR_CORE_SCENE_H

// core/scene.h*
#include "Geometry.h"
#include "Primitive.h"
#include "Light.h"
#include <utility>

namespace pbr
{

// 场景定义
class Scene
{
public:
    Scene(std::shared_ptr<Primitive> aggregate, const std::vector<std::shared_ptr<Light>> &lights,
          std::vector<std::shared_ptr<Medium>> media = {})
        : lights(lights), mMedia(std::move(media)), mAggregate(aggregate)
    {
        mWorldBound = aggregate->WorldBound();

        for (const auto &light : lights)
        {
            light->Preprocess(*this);
            if (light->flags & (int)LightFlags::Infinite)
            {
                infiniteLights.push_back(light);
            }
        }
    }

    const Bounds3f &WorldBound() const
    {
        return mWorldBound;
    }
    bool Intersect(const Ray &ray, SurfaceInteraction *isect) const;
    bool IntersectP(const Ray &ray) const;
    bool IntersectTr(Ray ray, Sampler &sampler, SurfaceInteraction *isect,
                     Spectrum *transmittance) const;

    // Scene Public Data
    std::vector<std::shared_ptr<Light>> lights;
    // Store infinite light sources separately for cases where we only want
    // to loop over them.
    std::vector<std::shared_ptr<Light>> infiniteLights;

private:
    // Camera and primitive medium interfaces borrow pointers from this storage.
    std::vector<std::shared_ptr<Medium>> mMedia;
    std::shared_ptr<Primitive> mAggregate;   // 聚合结构，目前也就是BVH加速结构
    Bounds3f mWorldBound;                    //世界范围
};

} // namespace pbr

#endif // PBR_CORE_SCENE_H

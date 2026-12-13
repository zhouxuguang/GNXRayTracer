#include "Renderer.h"
#include <MiniFB.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <thread>
#include <vector>

#include "camera/Perspective.h"
#include "core/SceneLoader.h"
#include "core/Integrator.h"
#include "integrators/PathIntegrator.h"
#include "integrators/VolPathIntegrator.h"
#include "samplers/HaltonSampler.h"

namespace
{

// Narkowicz ACES Filmic curve for one linear RGB channel.
pbr::Float ACESFilm(pbr::Float x)
{
    constexpr pbr::Float a = 2.51f;
    constexpr pbr::Float b = 0.03f;
    constexpr pbr::Float c = 2.43f;
    constexpr pbr::Float d = 0.59f;
    constexpr pbr::Float e = 0.14f;
    // Divide by x² for bright inputs so the quadratic terms cannot overflow.
    if (x > 1.f)
    {
        const pbr::Float inv = 1 / x;
        return pbr::Clamp((a + b * inv) / (c + inv * (d + e * inv)), 0.f, 1.f);
    }
    return pbr::Clamp((x * (a * x + b)) / (x * (c * x + d) + e), 0.f, 1.f);
}

} // namespace

Renderer::Renderer(const char *filePath)
{
    pbr::LoadedScene loaded;
    std::string error;
    const char *path = filePath ? filePath : "";
    if (!pbr::LoadSceneFromXml(path, loaded, &error) || !loaded.scene)
    {
        std::fprintf(stderr, "Failed to load scene '%s': %s\n", path, error.c_str());
        return;
    }
    mScene = loaded.scene;
    mViewportWidth = loaded.render.width;
    mViewportHeight = loaded.render.height;

    // 使用 XML 中描述的相机：位置、朝向、视场角
    const pbr::SceneCameraDesc &cam = loaded.camera;
    pbr::Transform worldToCamera = pbr::LookAt(cam.position, cam.target, cam.up);
    mCameraToWorld = Inverse(worldToCamera);
    pbr::AnimatedTransform cameraMotion(&mCameraToWorld, 0.f, &mCameraToWorld, 1.f);

    auto camera = std::shared_ptr<pbr::Camera>(
        pbr::CreatePerspectiveCamera(mViewportWidth, mViewportHeight, cameraMotion, cam.fov));
    camera->medium = cam.medium;
    mCamera = std::move(camera);

    if (loaded.render.useVolPath)
    {
        // Delta and ratio tracking can exceed the Halton sampler's dimension table.
        class VolumeSampler final : public pbr::PixelSampler
        {
        public:
            explicit VolumeSampler(int64_t samplesPerPixel) : PixelSampler(samplesPerPixel, 0)
            {
            }

            std::unique_ptr<pbr::Sampler> Clone(int seed) override
            {
                auto sampler = std::make_unique<VolumeSampler>(samplesPerPixel);
                sampler->rng.SetSequence(static_cast<uint32_t>(seed));
                return sampler;
            }
        };

        mSampler = std::make_shared<VolumeSampler>(loaded.render.samplesPerPixel);
        mIntegrator = std::make_shared<pbr::VolPathIntegrator>(loaded.render.maxDepth, mSampler);
    }
    else
    {
        const pbr::Bounds2i sampleBounds(
            pbr::Point2i(0, 0), pbr::Point2i(mViewportWidth, mViewportHeight));
        mSampler = std::make_shared<pbr::HaltonSampler>(loaded.render.samplesPerPixel, sampleBounds, false);
        mIntegrator = std::make_shared<pbr::PathIntegrator>(loaded.render.maxDepth, mSampler, 0.8);
    }
    mIntegrator->Preprocess(*mScene);
}

void Renderer::Run()
{
    struct mfb_window *window = mfb_open_ex("GNXRaytracer", mViewportWidth, mViewportHeight, MFB_WF_RESIZABLE);
    if (window == NULL)
        return;

    // 屏幕/窗口/视口上每个像素点的颜色，以32位整数表示，格式为0xAARRGGBB（Alpha, Red, Green, Blue）
    mBuffer = (uint32_t *)malloc(mViewportWidth * mViewportHeight * 4);
    memset(mBuffer, 0, mViewportWidth * mViewportHeight * 4);

    int numThreads = std::thread::hardware_concurrency();
    std::vector<std::thread> renderThreads(numThreads);
    for (int i = 0; i < numThreads; i++)
    {
        renderThreads[i] = std::thread(&Renderer::RunRenderThread, this);
        renderThreads[i].detach();
    }

    // Present：
    mfb_update_state state;
    do
    {
        state = mfb_update_ex(window, mBuffer, mViewportWidth, mViewportHeight);

        if (state != MFB_STATE_OK)
            break;

    } while (mfb_wait_sync(window));

    free(mBuffer);
    mBuffer = NULL;
    window = NULL;
}

pbr::Spectrum Renderer::RenderPixel(int x, int y, pbr::MemoryArena &arena)
{
    pbr::Spectrum color(0.f);
    if (!mIntegrator || !mScene || !mCamera)
        return color;

    // 主光线生成、spp 循环与采样器管理都交给积分器，结果通过回调拿回
    double timeConsume = 0.0;
    mIntegrator->Render(*mScene, *mCamera, x, y, arena, timeConsume,
                        [&color](int, int, const pbr::Spectrum &L)
                        {
                            color = L;
                        });

    return color;
}

pbr::Spectrum Renderer::RenderPixel(int x, int y)
{
    pbr::MemoryArena arena;
    return RenderPixel(x, y, arena);
}

// 渲染线程的入口函数，负责执行渲染循环
void Renderer::RunRenderThread()
{
    // 每个线程一个内存池，跨像素复用；MemoryArena 非线程安全，不能共享
    pbr::MemoryArena arena;

    while (true)
    {
        // 读取当前屏幕的下一个像素
        int pixelIndex = mCurrentPixelIndex.fetch_add(1);
        if (pixelIndex >= mViewportWidth * mViewportHeight)
            break;

        int x = pixelIndex % mViewportWidth;
        int y = pixelIndex / mViewportWidth;

        pbr::Float rgb[3];
        RenderPixel(x, y, arena).ToRGB(rgb);

        uint32_t sdr[3];
        for (int i = 0; i < 3; ++i)
        {
            const pbr::Float input = std::max(pbr::Float(0), rgb[i]);
            const pbr::Float srgb = pbr::GammaCorrect(ACESFilm(input));
            sdr[i] = static_cast<uint32_t>(std::round(255 * srgb));
        }

        mBuffer[pixelIndex] = MFB_RGB(sdr[0], sdr[1], sdr[2]);
    }
}

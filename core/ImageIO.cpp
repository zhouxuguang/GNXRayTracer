#include "ImageIO.h"

#define STB_IMAGE_IMPLEMENTATION
#include "thirdparty/stb/stb_image.h"

namespace pbr
{

namespace
{

template <typename T>
std::unique_ptr<RGBSpectrum[]> ConvertImageRgb(const T *pixels, const Point2i &resolution,
                                             Float scale, bool decodeSRGB)
{
    if (!pixels)
        return nullptr;

    const std::size_t count = std::size_t(resolution.x) * resolution.y;
    auto texels = std::make_unique<RGBSpectrum[]>(count);
    for (std::size_t i = 0; i < count; ++i)
    {
        for (int channel = 0; channel < 3; ++channel)
        {
            const Float value = scale * pixels[3 * i + channel];
            texels[i][channel] = decodeSRGB ? InverseGammaCorrect(value) : value;
        }
    }
    return texels;
}

} // namespace

std::unique_ptr<RGBSpectrum[]> ReadImageRgb(const std::string &filename,
                                           Point2i &resolution, bool srgb)
{
    if (filename.empty())
        return nullptr;

    if (stbi_is_hdr(filename.c_str()))
    {
        // RGBE stores linear radiance and can represent values above 1.
        std::unique_ptr<float, decltype(&stbi_image_free)> pixels(
            stbi_loadf(filename.c_str(), &resolution.x, &resolution.y, nullptr, STBI_rgb),
            stbi_image_free);
        return ConvertImageRgb(pixels.get(), resolution, 1.f, false);
    }

    // 其它格式
    std::unique_ptr<stbi_us, decltype(&stbi_image_free)> pixels(
        stbi_load_16(filename.c_str(), &resolution.x, &resolution.y, nullptr, STBI_rgb),
        stbi_image_free);
    return ConvertImageRgb(pixels.get(), resolution, 1 / Float(65535), srgb);
}

} // namespace pbr

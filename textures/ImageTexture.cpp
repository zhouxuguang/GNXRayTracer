
#include "ImageTexture.h"
#include "core/ImageIO.h"

namespace pbr
{

template <typename Tmemory, typename Treturn>
std::map<TexInfo, std::unique_ptr<MIPMap<Tmemory>>>
    ImageTexture<Tmemory, Treturn>::mTextures;

template <typename Tmemory, typename Treturn>
ImageTexture<Tmemory, Treturn>::ImageTexture(
    std::unique_ptr<TextureMapping2D> mapping, const std::string &filename,
    bool doTrilinear, Float maxAniso, ImageWrap wrapMode, Float scale,
    bool srgb)
    : mMapping(std::move(mapping))
{
    mMipmap = GetTexture(filename, doTrilinear, maxAniso, wrapMode, scale, srgb);
}

template <typename Tmemory, typename Treturn>
MIPMap<Tmemory> *ImageTexture<Tmemory, Treturn>::GetTexture(
    const std::string &filename, bool doTrilinear, Float maxAniso,
    ImageWrap wrap, Float scale, bool srgb)
{
    // 从缓存中查找
    TexInfo texInfo(filename, doTrilinear, maxAniso, wrap, scale, srgb);
    if (mTextures.find(texInfo) != mTextures.end())
    {
        return mTextures[texInfo].get();
    }

    // 从文件中创建像素
    Point2i resolution;
    auto texels = ReadImageRgb(filename, resolution, srgb);
    if (!texels)
    {
        resolution.x = resolution.y = 1;
        RGBSpectrum *rgb = new RGBSpectrum[1];
        *rgb = RGBSpectrum(0.5f);
        texels.reset(rgb);
    }

    // Decode color before resampling or averaging texels in the mip pyramid.
    const std::size_t count = std::size_t(resolution.x) * resolution.y;
    auto convertedTexels = std::make_unique<Tmemory[]>(count);
    for (std::size_t i = 0; i < count; ++i)
    {
        convertIn(texels[i], &convertedTexels[i], scale);
    }
    auto mipmap = std::make_unique<MIPMap<Tmemory>>(resolution, convertedTexels.get(),
                                                    doTrilinear, maxAniso, wrap);
    auto *result = mipmap.get();
    mTextures[texInfo] = std::move(mipmap);
    return result;
}

template class ImageTexture<Float, Float>;
template class ImageTexture<RGBSpectrum, Spectrum>;

} // namespace pbr

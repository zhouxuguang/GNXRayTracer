#include "SceneLoader.h"
#include "core/Texture.h"
#include "thirdparty/tinyobjloader/tiny_obj_loader.h"
#include "thirdparty/tinyxml2/tinyxml2.h"
#include "accelerator/BVHAccel.h"
#include "lights/DiffuseAreaLight.h"
#include "lights/DistantLight.h"
#include "lights/InfiniteAreaLight.h"
#include "lights/PointLight.h"
#include "lights/SpotLight.h"
#include "materials/CookTorranceMaterial.h"
#include "materials/GlassMaterial.h"
#include "materials/MatteMaterial.h"
#include "materials/MetalMaterial.h"
#include "materials/MirrorMaterial.h"
#include "media/GridDensityMedium.h"
#include "media/HomogeneousMedium.h"
#include "shape/Sphere.h"
#include "shape/Triangle.h"
#include "shape/plyRead.h"
#include "textures/ConstantTexture.h"
#include "textures/ImageTexture.h"
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>
#include <tuple>
#include <vector>

using namespace tinyxml2;

namespace pbr
{

namespace
{
const Transform &Identity()
{
    static const Transform identity;
    return identity;
}

// Shape 只保存变换指针，生命周期必须不短于形状本身；
// 把场景里用到的世界变换登记到进程级存储，避免指向栈上临时量
const Transform *RegisterTransform(const Transform &transform)
{
    static std::vector<std::unique_ptr<Transform>> registered;
    registered.push_back(std::make_unique<Transform>(transform));
    return registered.back().get();
}

bool ParseNumbers(const char *text, std::vector<Float> &values)
{
    values.clear();
    if (!text)
        return false;
    const char *p = text;
    while (*p)
    {
        while (*p == ',' || *p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')
            ++p;
        if (!*p)
            break;
        char *end = nullptr;
        Float value = std::strtof(p, &end);
        if (end == p || !std::isfinite(value))
            return false;
        values.push_back(value);
        p = end;
    }
    return !values.empty();
}

const char *ChildText(const XMLElement *parent, const char *name)
{
    if (!parent)
        return nullptr;
    const XMLElement *child = parent->FirstChildElement(name);
    return child ? child->GetText() : nullptr;
}

bool ReadTriple(const XMLElement *parent, const char *name, Vector3f &out,
                std::string &error, bool required = true)
{
    const char *text = ChildText(parent, name);
    if (!text)
    {
        if (required)
            error = std::string("missing <") + name + ">";
        return !required;
    }
    std::vector<Float> values;
    if (!ParseNumbers(text, values) || values.size() < 3)
    {
        error = std::string("invalid <") + name + ">: " + text;
        return false;
    }
    out = Vector3f(values[0], values[1], values[2]);
    return true;
}

bool ReadScalar(const XMLElement *parent, const char *name, Float &out,
                std::string &error, bool required = true)
{
    const char *text = ChildText(parent, name);
    if (!text)
    {
        if (required)
            error = std::string("missing <") + name + ">";
        return !required;
    }
    std::vector<Float> values;
    if (!ParseNumbers(text, values))
    {
        error = std::string("invalid <") + name + ">: " + text;
        return false;
    }
    out = values[0];
    return true;
}

bool ReadRgb(const XMLElement *parent, const char *name, Spectrum &out,
             std::string &error, bool required = true)
{
    const char *text = ChildText(parent, name);
    if (!text)
    {
        if (required)
            error = std::string("missing <") + name + ">";
        return !required;
    }
    std::vector<Float> values;
    if (!ParseNumbers(text, values) || values.size() < 3)
    {
        error = std::string("invalid <") + name + ">: " + text;
        return false;
    }
    out = Spectrum(values[0]);
    out[0] = values[0];
    out[1] = values[1];
    out[2] = values[2];
    return true;
}

// <Attenuations> 的三个数按 (A 二次项, B 一次项, C 常数项) 读取，
// 与 DistanceAttenuation 的 1/(C + B*d + A*d^2) 约定一致；缺省为 (1,0,0)。
bool ReadAttenuations(const XMLElement *parent, Vector3f &out, std::string &error)
{
    out = Vector3f(1.f, 0.f, 0.f);
    const char *text = ChildText(parent, "Attenuations");
    if (!text)
        return true;
    std::vector<Float> values;
    if (!ParseNumbers(text, values) || values.size() < 3)
    {
        error = std::string("invalid <Attenuations>: ") + text;
        return false;
    }
    out = Vector3f(values[0], values[1], values[2]);
    return true;
}

// 聚光灯在局部空间的 +Z 是光锥主轴；LookAt 返回 world->light，取逆后
// 正好把局部 +Z 映射到 <Direction>，同时把原点平移到 <Position>。
bool MakeSpotTransform(const Point3f &position, const Vector3f &direction,
                       Transform &out, std::string &error)
{
    if (direction.LengthSquared() <= 0)
    {
        error = "<Direction> must be non-zero";
        return false;
    }
    Vector3f dir = Normalize(direction);
    Vector3f up(0.f, 1.f, 0.f);
    if (std::abs(dir.y) > 0.999f)
        up = Vector3f(1.f, 0.f, 0.f);
    out = Inverse(LookAt(position, position + dir, up));
    return true;
}

bool ReadTransform(const XMLElement *node, Transform &out, std::string &error)
{
    out = Transform();
    if (!node)
        return true;

    Vector3f position(0.f, 0.f, 0.f);
    Vector3f rotation(0.f, 0.f, 0.f);
    Vector3f scale(1.f, 1.f, 1.f);
    if (!ReadTriple(node, "Position", position, error, false))
        return false;
    if (!ReadTriple(node, "Rotation", rotation, error, false))
        return false;

    const char *scaleText = ChildText(node, "Scale");
    if (scaleText)
    {
        std::vector<Float> values;
        if (!ParseNumbers(scaleText, values))
        {
            error = std::string("invalid <Scale>: ") + scaleText;
            return false;
        }
        if (values.size() == 1)
            scale = Vector3f(values[0], values[0], values[0]);
        else if (values.size() >= 3)
            scale = Vector3f(values[0], values[1], values[2]);
        else
        {
            error = std::string("invalid <Scale>: ") + scaleText;
            return false;
        }
    }

    for (int i = 0; i < 3; ++i)
    {
        if (scale[i] == 0 || !std::isfinite(1 / scale[i]))
        {
            error = "<Scale> must be invertible";
            return false;
        }
    }

    out = Translate(position) * RotateZ(rotation.z) * RotateY(rotation.y) *
          RotateX(rotation.x) * Scale(scale.x, scale.y, scale.z);
    return true;
}

std::string TrimText(const char *text)
{
    if (!text)
        return std::string();
    std::string value(text);
    const char *whitespace = " \t\r\n";
    std::size_t begin = value.find_first_not_of(whitespace);
    if (begin == std::string::npos)
        return std::string();
    std::size_t end = value.find_last_not_of(whitespace);
    return value.substr(begin, end - begin + 1);
}

std::string SceneDirectory(const std::string &scenePath)
{
    const std::size_t slash = scenePath.find_last_of("/\\");
    return slash == std::string::npos ? std::string() : scenePath.substr(0, slash + 1);
}

using MediumMap = std::map<std::string, std::shared_ptr<Medium>>;

bool ReadMediumReference(const XMLElement *parent, const char *tag, const MediumMap &media,
                         const Medium *&medium, std::string &error)
{
    const XMLElement *node = parent->FirstChildElement(tag);
    if (!node)
        return true;
    const std::string name = TrimText(node->GetText());
    auto it = media.find(name);
    if (it == media.end())
    {
        error = std::string("<") + tag + "> references undefined medium '" + name + "'";
        return false;
    }
    medium = it->second.get();
    return true;
}

bool AppendMedia(const XMLElement *mediaNodes, const std::string &sceneDir,
                 MediumMap &media, std::string &error)
{
    for (const XMLElement *node = mediaNodes->FirstChildElement("Medium"); node;
         node = node->NextSiblingElement("Medium"))
    {
        const std::string name = TrimText(ChildText(node, "Name"));
        if (name.empty() || media.count(name))
        {
            error = name.empty() ? "<Medium> requires a <Name>" : "duplicate medium '" + name + "'";
            return false;
        }

        Float g = 0.f;
        if (!ReadScalar(node, "G", g, error, false))
            return false;
        if (std::abs(g) >= 1.f)
        {
            error = "medium '" + name + "': <G> must be between -1 and 1, exclusive";
            return false;
        }

        const std::string type = TrimText(ChildText(node, "Type"));
        if (type == "Homogeneous")
        {
            Spectrum sigmaA, sigmaS;
            if (!ReadRgb(node, "SigmaA", sigmaA, error) || !ReadRgb(node, "SigmaS", sigmaS, error))
                return false;
            for (int channel = 0; channel < Spectrum::nSamples; ++channel)
            {
                if (sigmaA[channel] < 0 || sigmaS[channel] < 0 ||
                    !std::isfinite(sigmaA[channel] + sigmaS[channel]))
                {
                    error = "medium '" + name + "': invalid absorption or scattering coefficient";
                    return false;
                }
            }
            media.emplace(name, std::make_shared<HomogeneousMedium>(sigmaA, sigmaS, g));
        }
        else if (type == "GridDensity")
        {
            const std::string filename = TrimText(ChildText(node, "File"));
            if (filename.empty())
            {
                error = "medium '" + name + "': <File> is required";
                return false;
            }
            Float scatteringScale = 1.f;
            Transform mediumToWorld;
            if (!ReadScalar(node, "ScatteringScale", scatteringScale, error, false) ||
                !ReadTransform(node->FirstChildElement("Transform"), mediumToWorld, error))
                return false;
            if (scatteringScale < 0)
            {
                error = "medium '" + name + "': <ScatteringScale> must be non-negative";
                return false;
            }
            auto medium = LoadGridDensityMedium((std::filesystem::path(sceneDir) / filename).string(),
                                                mediumToWorld, g, scatteringScale, error);
            if (!medium)
                return false;
            media.emplace(name, std::move(medium));
        }
        else
        {
            error = "medium '" + name + "' has unsupported <Type>: " + type;
            return false;
        }
    }
    return true;
}

bool ReadRenderSettings(const XMLElement *node, SceneRenderDesc &settings, std::string &error)
{
    auto readInt = [&](const char *tag, int minValue, int &value)
    {
        const XMLElement *child = node->FirstChildElement(tag);
        if (!child)
            return true;
        const std::string text = TrimText(child->GetText());
        auto result = std::from_chars(text.data(), text.data() + text.size(), value);
        if (result.ec == std::errc() && result.ptr == text.data() + text.size() && value >= minValue)
            return true;
        error = std::string("invalid <") + tag + ">: " + text;
        return false;
    };
    if (!readInt("Width", 1, settings.width) || !readInt("Height", 1, settings.height) ||
        !readInt("SamplesPerPixel", 1, settings.samplesPerPixel) ||
        !readInt("MaxDepth", 0, settings.maxDepth))
        return false;
    if (int64_t(settings.width) * settings.height > std::numeric_limits<int>::max() / 4)
    {
        error = "render dimensions are too large";
        return false;
    }
    if (const XMLElement *type = node->FirstChildElement("Integrator"))
    {
        const std::string name = TrimText(type->GetText());
        if (name != "Path" && name != "VolPath")
        {
            error = "unsupported <Integrator>: " + name;
            return false;
        }
        settings.useVolPath = name == "VolPath";
    }
    return true;
}

bool FileExists(const std::string &path)
{
    FILE *file = std::fopen(path.c_str(), "rb");
    if (!file)
        return false;
    std::fclose(file);
    return true;
}

// 读取 <AlbedoMap>：贴图存在就用贴图（丢弃 XML 里的数值），
// 缺 <AlbedoMap> 或文件不存在则回退到 <Albedo> 常量。
std::shared_ptr<Texture<Spectrum>> MakeAlbedoTexture(const XMLElement *node,
                                                     const std::string &materialName,
                                                     const std::string &textureDir,
                                                     std::string &error)
{
    const std::string albedoMap = TrimText(ChildText(node, "AlbedoMap"));
    if (!albedoMap.empty())
    {
        const std::string path = textureDir + albedoMap;
        if (FileExists(path))
        {
            // LDR 反照率贴图先从 sRGB 解码，再进行三线性过滤。
            return std::make_shared<ImageTexture<RGBSpectrum, Spectrum>>(
                std::make_unique<UVMapping2D>(), path, true, 8.f,
                ImageWrap::Repeat, 1.f, /*srgb=*/true);
        }
        std::fprintf(stderr, "warning: material '%s': albedo map not found: %s\n",
                     materialName.c_str(), path.c_str());
    }

    Spectrum albedo;
    if (!ReadRgb(node, "Albedo", albedo, error))
    {
        error = "material '" + materialName + "': " + error;
        return nullptr;
    }
    return std::make_shared<ConstantTexture<Spectrum>>(albedo);
}

// 读取 <NormalMap>：法线贴图是数据贴图，必须按原始值加载，不能做 sRGB 解码。
// 缺 <NormalMap> 或文件不存在时返回 nullptr，材质退化为不使用法线贴图。
std::shared_ptr<Texture<Spectrum>> MakeNormalTexture(const XMLElement *node,
                                                     const std::string &materialName,
                                                     const std::string &textureDir)
{
    const std::string normalMap = TrimText(ChildText(node, "NormalMap"));
    if (normalMap.empty())
        return nullptr;

    const std::string path = textureDir + normalMap;
    if (!FileExists(path))
    {
        std::fprintf(stderr, "warning: material '%s': normal map not found: %s\n",
                     materialName.c_str(), path.c_str());
        return nullptr;
    }

    // 法线贴图保留归一化后的原始通道数据。
    // doTri=false：走 EWA 各向异性过滤，掠射角下比三线性更稳定
    return std::make_shared<ImageTexture<RGBSpectrum, Spectrum>>(
        std::make_unique<UVMapping2D>(), path, false, 8.f,
        ImageWrap::Repeat, 1.f, /*srgb=*/false);
}

// 读取粗糙度/金属度这类标量贴图：<XxxMap> 存在且文件可读就用贴图，
// 否则回退到 <Xxx> 的常量值（缺 <Xxx> 时用 defaultValue）。
std::shared_ptr<Texture<Float>> MakeScalarTexture(const XMLElement *node,
                                                  const char *valueName,
                                                  const char *mapName,
                                                  Float defaultValue,
                                                  const std::string &materialName,
                                                  const std::string &textureDir,
                                                  std::string &error)
{
    const std::string map = TrimText(ChildText(node, mapName));
    if (!map.empty())
    {
        const std::string path = textureDir + map;
        if (FileExists(path))
        {
            // 粗糙度和金属度以线性数据读取。
            // doTri=false 走 EWA 各向异性过滤
            return std::make_shared<ImageTexture<Float, Float>>(
                std::make_unique<UVMapping2D>(), path, false, 8.f,
                ImageWrap::Repeat, 1.f, /*srgb=*/false);
        }
        std::fprintf(stderr, "warning: material '%s': %s not found: %s\n",
                     materialName.c_str(), mapName, path.c_str());
    }

    Float value = defaultValue;
    if (!ReadScalar(node, valueName, value, error, false))
    {
        error = "material '" + materialName + "': " + error;
        return nullptr;
    }
    return std::make_shared<ConstantTexture<Float>>(value);
}

using MaterialMap = std::map<std::string, std::shared_ptr<Material>>;

std::shared_ptr<Material> MakeDefaultMaterial()
{
    auto kd = std::make_shared<ConstantTexture<Spectrum>>(Spectrum(0.8f));
    auto sigma = std::make_shared<ConstantTexture<Float>>(0.f);
    // 不传 bump：ConstantTexture(0) 是非空的，会让 MatteMaterial 在每个交点白跑一遍 Bump
    return std::make_shared<MatteMaterial>(kd, sigma, nullptr);
}

// 解析 <Materials> 下的具名材质，供 <SceneObject> 的 <Material> 按名称引用。
bool AppendMaterials(XMLElement *materialNodes, const std::string &textureDir,
                     MaterialMap &materials, std::string &error)
{
    for (XMLElement *node = materialNodes->FirstChildElement("Material"); node;
         node = node->NextSiblingElement("Material"))
    {
        const std::string name = TrimText(ChildText(node, "Name"));
        if (name.empty())
        {
            error = "<Material> requires a non-empty <Name>";
            return false;
        }
        if (materials.find(name) != materials.end())
        {
            error = "duplicate material name: " + name;
            return false;
        }

        const std::string type = TrimText(ChildText(node, "Type"));
        if (type.empty())
        {
            error = "material '" + name + "' requires a <Type>";
            return false;
        }

        // <BumpScale>：法线贴图强度。0 表示完全平坦，1 为贴图原始强度
        Float bumpScale = 1.f;
        if (!ReadScalar(node, "BumpScale", bumpScale, error, false))
        {
            error = "material '" + name + "': " + error;
            return false;
        }

        // Lambert 与 OrenNayar 共用 MatteMaterial：<Sigma> 为 0 时退化为 Lambertian，
        // 大于 0 时由 MatteMaterial 换成 Oren-Nayar 粗糙漫反射
        if (type == "Lambert" || type == "OrenNayar")
        {
            std::shared_ptr<Texture<Spectrum>> kd =
                MakeAlbedoTexture(node, name, textureDir, error);
            if (!kd)
                return false;
            // <Sigma> 是 Oren-Nayar 粗糙度，单位为弧度，缺省 0 表示理想漫反射
            Float sigma = 0.f;
            if (type == "OrenNayar" &&
                !ReadScalar(node, "Sigma", sigma, error, false))
            {
                error = "material '" + name + "': " + error;
                return false;
            }
            if (sigma < 0.f || sigma > PiOver2)
            {
                error = "material '" + name + "': <Sigma> must be within [0, pi/2] radians";
                return false;
            }
            materials[name] = std::make_shared<MatteMaterial>(
                kd,
                std::make_shared<ConstantTexture<Float>>(sigma),
                nullptr,
                MakeNormalTexture(node, name, textureDir),
                bumpScale);
        }
        else if (type == "Mirror" || type == "ConductorSpecular")
        {
            Spectrum reflectionColor(1.f);
            if (!ReadRgb(node, "ReflectionColor", reflectionColor, error, false))
            {
                error = "material '" + name + "': " + error;
                return false;
            }
            auto kr = std::make_shared<ConstantTexture<Spectrum>>(reflectionColor);

            if (type == "Mirror")
            {
                materials[name] = std::make_shared<MirrorMaterial>(kr, nullptr);
            }
            else
            {
                Spectrum eta, absorptionCoef;
                if (!ReadRgb(node, "Eta", eta, error) ||
                    !ReadRgb(node, "AbsorptionCoef", absorptionCoef, error))
                {
                    error = "material '" + name + "': " + error;
                    return false;
                }
                materials[name] = std::make_shared<MirrorMaterial>(
                    kr,
                    std::make_shared<ConstantTexture<Spectrum>>(eta),
                    std::make_shared<ConstantTexture<Spectrum>>(absorptionCoef),
                    nullptr);
            }
        }
        else if (type == "Metal")
        {
            Spectrum eta, k;
            Float roughness;
            if (!ReadRgb(node, "Eta", eta, error) || !ReadRgb(node, "AbsorptionCoef", k, error) ||
                !ReadScalar(node, "Roughness", roughness, error))
            {
                error = "material '" + name + "': " + error;
                return false;
            }
            if (roughness <= 0 || roughness > 1 || eta.MaxComponentValue() <= 0 ||
                eta.Clamp() != eta || k.Clamp() != k)
            {
                error = "material '" + name + "': invalid conductor coefficients or roughness";
                return false;
            }
            auto alpha = std::make_shared<ConstantTexture<Float>>(roughness);
            materials[name] = std::make_shared<MetalMaterial>(
                std::make_shared<ConstantTexture<Spectrum>>(eta),
                std::make_shared<ConstantTexture<Spectrum>>(k),
                alpha, nullptr, nullptr, nullptr, false);
        }
        else if (type == "DielectricSpecular" || type == "Glass")
        {
            // 与教程 DielectricSpecularMaterial(eta, transmissionColor) 等价：
            // 反射无色、理想光滑、无 bump，外侧 IOR 固定为 1
            Float eta = 1.5f;
            if (!ReadScalar(node, "Eta", eta, error, false))
            {
                error = "material '" + name + "': " + error;
                return false;
            }
            // 教程 ParseVector3f(nullptr) 在字段缺失时返回 (0,0,0)
            Spectrum transmissionColor(0.f);
            if (!ReadRgb(node, "TransmissionColor", transmissionColor, error, false))
            {
                error = "material '" + name + "': " + error;
                return false;
            }
            materials[name] = std::make_shared<GlassMaterial>(
                // 教程的反射项只有 Fresnel 系数，等价于反射颜色恒为 (1,1,1)
                std::make_shared<ConstantTexture<Spectrum>>(Spectrum(1.f)),
                std::make_shared<ConstantTexture<Spectrum>>(transmissionColor),
                std::make_shared<ConstantTexture<Float>>(0.f),
                std::make_shared<ConstantTexture<Float>>(0.f),
                std::make_shared<ConstantTexture<Float>>(eta),
                nullptr,
                MakeNormalTexture(node, name, textureDir),
                bumpScale,
                true);
        }
        else if (type == "CookTorrance")
        {
            // 教程 CookTorranceMaterial(albedo, roughness, metallic) 的 metallic/roughness 工作流：
            // <Albedo>/<AlbedoMap>、<Roughness>/<RoughnessMap>、<Metallic>/<MetallicMap>
            std::shared_ptr<Texture<Spectrum>> albedo =
                MakeAlbedoTexture(node, name, textureDir, error);
            if (!albedo)
                return false;

            // 缺省值与教程保持一致：roughness = 1（最粗糙），metallic = 0（绝缘体）
            std::shared_ptr<Texture<Float>> roughness =
                MakeScalarTexture(node, "Roughness", "RoughnessMap", 1.f, name,
                                  textureDir, error);
            std::shared_ptr<Texture<Float>> metallic =
                MakeScalarTexture(node, "Metallic", "MetallicMap", 0.f, name,
                                  textureDir, error);
            if (!roughness || !metallic)
                return false;

            // 教程没有独立的凹凸贴图，bumpMap 固定为 nullptr，只有法线贴图
            materials[name] = std::make_shared<CookTorranceMaterial>(
                albedo, metallic, roughness, nullptr,
                MakeNormalTexture(node, name, textureDir), bumpScale);
        }
        else
        {
            error = "material '" + name + "' has unsupported <Type>: " + type;
            return false;
        }
    }
    return true;
}

struct ObjMeshData
{
    std::vector<Point3f> positions;
    std::vector<Point2f> uvs;
    std::vector<Normal3f> normals;
    std::vector<int> indices;
    std::map<std::tuple<int, int, int>, int> vertexIndices;
};

bool ValidObjIndex(int index, std::size_t count)
{
    return index >= 0 && static_cast<std::size_t>(index) < count;
}

bool LoadObjMeshes(const std::string &path, const Transform &objectToWorld,
                   std::vector<std::shared_ptr<TriangleMesh>> &meshes, std::string &error)
{
    const std::string prefix = "mesh '" + path + "': ";
    std::ifstream input(std::filesystem::u8path(path), std::ios::binary);
    if (!input)
    {
        error = prefix + "cannot open OBJ file";
        return false;
    }

    tinyobj::attrib_t attrib;
    std::vector<tinyobj::shape_t> shapes;
    std::vector<tinyobj::material_t> materials;
    std::string warning, detail;
    // 材质由场景 XML 指定，流式接口传空 MaterialReader，只导入 OBJ 几何。
    if (!tinyobj::LoadObj(&attrib, &shapes, &materials, &warning, &detail,
                          &input, nullptr, true, false))
    {
        error = prefix + (detail.empty() ? "cannot parse OBJ file" : TrimText(detail.c_str()));
        return false;
    }
    if (!warning.empty())
        std::fprintf(stderr, "warning: %s%s\n", prefix.c_str(), TrimText(warning.c_str()).c_str());

    // TriangleMesh 的 UV 和法线数组按整个网格启用，按三角面的完整属性分组。
    std::map<std::pair<bool, bool>, ObjMeshData> parts;
    const std::size_t positionCount = attrib.vertices.size() / 3;
    const std::size_t uvCount = attrib.texcoords.size() / 2;
    const std::size_t normalCount = attrib.normals.size() / 3;
    const bool flipWinding = objectToWorld.SwapsHandedness();
    for (const auto &shape : shapes)
    {
        const auto &faces = shape.mesh.num_face_vertices;
        const auto &corners = shape.mesh.indices;
        if (corners.size() % 3 != 0 || faces.size() != corners.size() / 3)
        {
            error = prefix + "invalid triangulated OBJ faces";
            return false;
        }
        for (std::size_t face = 0; face < faces.size(); ++face)
        {
            if (faces[face] != 3)
            {
                error = prefix + "expected a triangulated OBJ face";
                return false;
            }

            const auto *triangle = &corners[3 * face];
            bool hasUV = true;
            bool hasNormals = true;
            for (int corner = 0; corner < 3; ++corner)
            {
                const auto &index = triangle[corner];
                if (!ValidObjIndex(index.vertex_index, positionCount) ||
                    (index.texcoord_index != -1 && !ValidObjIndex(index.texcoord_index, uvCount)) ||
                    (index.normal_index != -1 && !ValidObjIndex(index.normal_index, normalCount)))
                {
                    error = prefix + "OBJ face index is out of range";
                    return false;
                }
                hasUV = hasUV && index.texcoord_index != -1;
                hasNormals = hasNormals && index.normal_index != -1;
            }

            ObjMeshData &part = parts[{hasUV, hasNormals}];
            if (part.indices.size() > std::numeric_limits<int>::max() - 3u)
            {
                error = prefix + "too many OBJ triangle indices";
                return false;
            }
            for (int corner = 0; corner < 3; ++corner)
            {
                const auto &index = triangle[corner];
                const auto key = std::make_tuple(index.vertex_index,
                                                 hasUV ? index.texcoord_index : -1,
                                                 hasNormals ? index.normal_index : -1);
                const auto [it, inserted] = part.vertexIndices.try_emplace(
                    key, static_cast<int>(part.positions.size()));
                part.indices.push_back(it->second);
                if (!inserted)
                    continue;

                const std::size_t p = static_cast<std::size_t>(index.vertex_index) * 3;
                part.positions.emplace_back(attrib.vertices[p], attrib.vertices[p + 1],
                                             attrib.vertices[p + 2]);
                if (hasUV)
                {
                    const std::size_t uv = static_cast<std::size_t>(index.texcoord_index) * 2;
                    // OBJ 的 V 从图像底部起算，当前贴图按从顶部起算的行顺序采样。
                    part.uvs.emplace_back(attrib.texcoords[uv], 1.f - attrib.texcoords[uv + 1]);
                }
                if (hasNormals)
                {
                    const std::size_t n = static_cast<std::size_t>(index.normal_index) * 3;
                    part.normals.emplace_back(attrib.normals[n], attrib.normals[n + 1],
                                              attrib.normals[n + 2]);
                }
            }
            if (flipWinding)
                std::swap(part.indices[part.indices.size() - 2], part.indices.back());
        }
    }

    if (parts.empty())
    {
        error = prefix + "OBJ file contains no triangles";
        return false;
    }
    for (const auto &entry : parts)
    {
        const ObjMeshData &part = entry.second;
        meshes.push_back(std::make_shared<TriangleMesh>(
            objectToWorld, static_cast<int>(part.indices.size() / 3), part.indices.data(),
            static_cast<int>(part.positions.size()), part.positions.data(), nullptr,
            part.normals.empty() ? nullptr : part.normals.data(),
            part.uvs.empty() ? nullptr : part.uvs.data(), nullptr));
    }
    return true;
}

void AppendShape(const std::shared_ptr<Shape> &shape, const std::shared_ptr<Material> &material,
                 const MediumInterface &mediumInterface, const Spectrum &emissive,
                 std::vector<std::shared_ptr<Primitive>> &prims,
                 std::vector<std::shared_ptr<Light>> &lights)
{
    std::shared_ptr<DiffuseAreaLight> areaLight;
    if (!emissive.IsBlack())
    {
        areaLight = std::make_shared<DiffuseAreaLight>(
            Identity(), mediumInterface, emissive, 1, shape);
        lights.push_back(areaLight);
    }
    prims.push_back(std::make_shared<GeometricPrimitive>(
        shape, material, areaLight, mediumInterface));
}

void AppendTriangles(const std::shared_ptr<TriangleMesh> &mesh,
                     const std::shared_ptr<Material> &material,
                     const MediumInterface &mediumInterface, const Spectrum &emissive,
                     std::vector<std::shared_ptr<Primitive>> &prims,
                     std::vector<std::shared_ptr<Light>> &lights)
{
    for (int i = 0; i < mesh->nTriangles; ++i)
    {
        auto shape = std::make_shared<Triangle>(&Identity(), &Identity(), false, mesh, i);
        AppendShape(shape, material, mediumInterface, emissive, prims, lights);
    }
}

bool AppendObject(XMLElement *object, const std::string &sceneDir, const MaterialMap &materials,
                  const MediumMap &media,
                  const std::shared_ptr<Material> &defaultMaterial,
                  std::vector<std::shared_ptr<Primitive>> &prims,
                  std::vector<std::shared_ptr<Light>> &lights, std::string &error)
{
    MediumInterface mediumInterface;
    if (const XMLElement *node = object->FirstChildElement("MediumInterface"))
    {
        if (!ReadMediumReference(node, "Inside", media, mediumInterface.inside, error) ||
            !ReadMediumReference(node, "Outside", media, mediumInterface.outside, error))
            return false;
        if (!mediumInterface.IsMediumTransition())
        {
            error = "<MediumInterface> requires different media on its two sides";
            return false;
        }
    }

    std::shared_ptr<Material> material = mediumInterface.IsMediumTransition() ? nullptr : defaultMaterial;
    if (const XMLElement *materialNode = object->FirstChildElement("Material"))
    {
        const std::string materialName = TrimText(materialNode->GetText());
        if (materialName.empty())
        {
            error = "<Material> name is empty";
            return false;
        }
        auto it = materials.find(materialName);
        if (it == materials.end())
        {
            error = "material '" + materialName + "' is not defined in <Materials>";
            return false;
        }
        material = it->second;
    }

    // <Emissive> 让该对象的形状同时充当漫反射面光源，值为出射辐射亮度 Le
    Spectrum emissive(0.f);
    if (!ReadRgb(object, "Emissive", emissive, error, false))
        return false;
    if (!material && !emissive.IsBlack())
    {
        error = "an emissive object requires a surface material";
        return false;
    }

    Transform objectToWorld;
    if (!ReadTransform(object->FirstChildElement("Transform"), objectToWorld, error))
        return false;

    XMLElement *shapes = object->FirstChildElement("Primitives");
    XMLElement *meshNode = object->FirstChildElement("Mesh");
    if (!shapes && !meshNode)
    {
        error = "missing <Primitives> or <Mesh>";
        return false;
    }
    for (; meshNode; meshNode = meshNode->NextSiblingElement("Mesh"))
    {
        const std::string filename = TrimText(meshNode->GetText());
        if (filename.empty())
        {
            error = "<Mesh> requires a filename";
            return false;
        }
        const std::filesystem::path meshPath(filename);
        if (meshPath.extension() == ".3d")
        {
            std::vector<Point3f> positions;
            std::vector<int> indices;
            if (!ReadTriangleMesh3d((std::filesystem::path(sceneDir) / meshPath).string(),
                                    positions, indices, error))
                return false;
            auto mesh = std::make_shared<TriangleMesh>(
                objectToWorld, static_cast<int>(indices.size() / 3), indices.data(),
                static_cast<int>(positions.size()), positions.data(),
                nullptr, nullptr, nullptr, nullptr);
            AppendTriangles(mesh, material, mediumInterface, emissive, prims, lights);
            continue;
        }
        std::vector<std::shared_ptr<TriangleMesh>> meshes;
        if (!LoadObjMeshes(sceneDir + "mesh/" + filename, objectToWorld, meshes, error))
            return false;
        for (const auto &mesh : meshes)
            AppendTriangles(mesh, material, mediumInterface, emissive, prims, lights);
    }
    if (!shapes)
        return true;

    std::vector<Point3f> vertices;
    std::vector<Point2f> uvs;
    std::vector<int> indices;
    // <Vertex> 写成 "x,y,z" 或 "x,y,z,u,v"；只有所有顶点都带 uv 时才启用纹理坐标
    bool hasUV = true;
    for (XMLElement *triangle = shapes->FirstChildElement("Triangle"); triangle;
         triangle = triangle->NextSiblingElement("Triangle"))
    {
        Point3f v[3];
        Point2f uv[3];
        int count = 0;
        for (XMLElement *vertex = triangle->FirstChildElement("Vertex");
             vertex && count < 3; vertex = vertex->NextSiblingElement("Vertex"))
        {
            std::vector<Float> values;
            if (!ParseNumbers(vertex->GetText(), values) || values.size() < 3)
            {
                error = "invalid <Vertex> in <Triangle>";
                return false;
            }
            v[count] = Point3f(values[0], values[1], values[2]);
            if (values.size() >= 5)
                uv[count] = Point2f(values[3], values[4]);
            else
                hasUV = false;
            ++count;
        }
        if (count != 3)
        {
            error = "<Triangle> requires exactly 3 <Vertex> elements";
            return false;
        }

        int base = static_cast<int>(vertices.size());
        for (int i = 0; i < 3; ++i)
        {
            vertices.push_back(objectToWorld(v[i]));
            uvs.push_back(uv[i]);
            indices.push_back(base + i);
        }
    }

    int nTriangles = static_cast<int>(indices.size() / 3);
    if (nTriangles > 0)
    {
        auto mesh = std::make_shared<TriangleMesh>(
            Identity(), nTriangles, indices.data(), static_cast<int>(vertices.size()),
            vertices.data(), nullptr, nullptr, hasUV ? uvs.data() : nullptr, nullptr);
        AppendTriangles(mesh, material, mediumInterface, emissive, prims, lights);
    }

    // 球的几何已烘焙到世界空间，世界变换仍交给 Shape 用于球面参数化；
    // 每个对象只登记一次，供该对象下所有球共享
    const Transform *objectToWorldPtr = &Identity();
    const Transform *worldToObjectPtr = &Identity();
    if (shapes->FirstChildElement("Sphere"))
    {
        objectToWorldPtr = RegisterTransform(objectToWorld);
        worldToObjectPtr = RegisterTransform(Inverse(objectToWorld));
    }

    for (XMLElement *sphere = shapes->FirstChildElement("Sphere"); sphere;
         sphere = sphere->NextSiblingElement("Sphere"))
    {
        Float radius = 0.f;
        if (!ReadScalar(sphere, "Radius", radius, error))
            return false;
        if (radius <= 0)
        {
            error = "<Sphere> radius must be positive";
            return false;
        }

        Point3f center = objectToWorld(Point3f(0.f, 0.f, 0.f));
        Float scaleFactor = objectToWorld(Vector3f(1.f, 0.f, 0.f)).Length();
        if (scaleFactor <= 0)
            scaleFactor = 1.f;
        // center / radius 已把 <Position> / <Scale> 烘焙到世界空间，交点与包围盒都在世界空间算；
        // 世界变换只用于球面参数化，让 <Rotation> 能改变 UV 极点与纹理走向
        auto shape = std::make_shared<Sphere>(objectToWorldPtr, worldToObjectPtr,
                                              radius * scaleFactor, center);
        AppendShape(shape, material, mediumInterface, emissive, prims, lights);
    }
    return true;
}

bool AppendLights(XMLElement *lightNodes, const std::string &sceneDir,
                  std::vector<std::shared_ptr<Light>> &lights, std::string &error)
{
    for (XMLElement *node = lightNodes->FirstChildElement("InfiniteAreaLight"); node;
         node = node->NextSiblingElement("InfiniteAreaLight"))
    {
        // 环境贴图路径相对场景文件所在目录；不写 <Texture> 时退化为恒定辐射亮度
        const std::string texture = TrimText(ChildText(node, "Texture"));
        Spectrum intensity(1.f);
        if (!ReadRgb(node, "Intensity", intensity, error, false))
            return false;
        for (int channel = 0; channel < Spectrum::nSamples; ++channel)
        {
            if (intensity[channel] < 0 || !std::isfinite(intensity[channel]))
            {
                error = "<InfiniteAreaLight> intensity must be non-negative";
                return false;
            }
        }
        Transform lightToWorld;
        if (!ReadTransform(node->FirstChildElement("Transform"), lightToWorld, error))
            return false;

        std::string texturePath;
        if (!texture.empty())
        {
            texturePath = (std::filesystem::path(sceneDir) / texture).string();
            if (!FileExists(texturePath))
            {
                error = "<InfiniteAreaLight> texture not found: " + texturePath;
                return false;
            }
        }
        lights.push_back(std::make_shared<InfiniteAreaLight>(lightToWorld, intensity, 1,
                                                             texturePath));
    }

    for (XMLElement *node = lightNodes->FirstChildElement("PointLight"); node;
         node = node->NextSiblingElement("PointLight"))
    {
        Vector3f position(0.f, 0.f, 0.f);
        Vector3f attenuation(1.f, 0.f, 0.f);
        Spectrum intensity;
        if (!ReadTriple(node, "Position", position, error))
            return false;
        if (!ReadRgb(node, "Intensity", intensity, error))
            return false;
        if (!ReadAttenuations(node, attenuation, error))
            return false;

        Transform lightToWorld = Translate(position);
        lights.push_back(std::make_shared<PointLight>(
            lightToWorld, MediumInterface(), intensity, attenuation));
    }

    for (XMLElement *node = lightNodes->FirstChildElement("SpotLight"); node;
         node = node->NextSiblingElement("SpotLight"))
    {
        Vector3f position(0.f, 0.f, 0.f);
        Vector3f direction(0.f, 0.f, 1.f);
        Vector3f attenuation(1.f, 0.f, 0.f);
        Spectrum intensity;
        Float innerAngle = 10.f;
        Float outerAngle = 45.f;
        if (!ReadTriple(node, "Position", position, error))
            return false;
        if (!ReadTriple(node, "Direction", direction, error))
            return false;
        if (!ReadRgb(node, "Intensity", intensity, error))
            return false;
        if (!ReadScalar(node, "InnerAngle", innerAngle, error, false))
            return false;
        if (!ReadScalar(node, "OuterAngle", outerAngle, error, false))
            return false;
        if (!ReadAttenuations(node, attenuation, error))
            return false;
        if (innerAngle <= 0 || outerAngle <= innerAngle || outerAngle >= 180)
        {
            error = "<SpotLight> requires 0 < InnerAngle < OuterAngle < 180";
            return false;
        }

        Transform lightToWorld;
        if (!MakeSpotTransform(Point3f(position.x, position.y, position.z),
                               direction, lightToWorld, error))
            return false;
        // SpotLight 的 totalWidth 是光锥外角，falloffStart 是开始衰减的内角
        lights.push_back(std::make_shared<SpotLight>(
            lightToWorld, MediumInterface(), intensity, outerAngle, innerAngle,
            attenuation));
    }

    for (XMLElement *node = lightNodes->FirstChildElement("DirectionalLight"); node;
         node = node->NextSiblingElement("DirectionalLight"))
    {
        Vector3f direction(0.f, 0.f, 1.f);
        Spectrum radiance;
        if (!ReadTriple(node, "Direction", direction, error))
            return false;
        if (!ReadRgb(node, "Radiance", radiance, error))
            return false;
        if (direction.LengthSquared() <= 0)
        {
            error = "<DirectionalLight> direction must be non-zero";
            return false;
        }
        // XML 的 <Direction> 是光线传播方向；Sample_Li 的 wi 指向光源，故取负
        Vector3f toLight = -Normalize(direction);
        lights.push_back(std::make_shared<DistantLight>(Identity(), radiance, toLight));
    }
    return true;
}
} // namespace

bool LoadSceneFromXml(const std::string &filePath, LoadedScene &out, std::string *error)
{
    auto fail = [error](const std::string &message) -> bool
    {
        if (error)
            *error = message;
        return false;
    };

    XMLDocument doc;
    if (doc.LoadFile(filePath.c_str()) != XML_SUCCESS)
        return fail("cannot open or parse XML: " + filePath);

    XMLElement *root = doc.FirstChildElement("Scene");
    if (!root)
        return fail("root <Scene> not found in " + filePath);

    std::string detail;
    const std::string sceneDir = SceneDirectory(filePath);
    MediumMap media;
    if (const XMLElement *mediaNodes = root->FirstChildElement("Media"))
    {
        if (!AppendMedia(mediaNodes, sceneDir, media, detail))
            return fail("<Media>: " + detail);
    }

    LoadedScene loaded;
    loaded.render.useVolPath = !media.empty();
    if (const XMLElement *render = root->FirstChildElement("Render"))
    {
        if (!ReadRenderSettings(render, loaded.render, detail))
            return fail("<Render>: " + detail);
    }

    XMLElement *camera = root->FirstChildElement("Camera");
    if (camera)
    {
        Vector3f position(0.f, 0.f, 0.f);
        Vector3f target(0.f, 0.f, 1.f);
        Vector3f up(0.f, 1.f, 0.f);
        if (!ReadTriple(camera, "Position", position, detail, false))
            return fail("Camera: " + detail);
        if (!ReadTriple(camera, "Target", target, detail, false))
            return fail("Camera: " + detail);
        if (!ReadTriple(camera, "Up", up, detail, false))
            return fail("Camera: " + detail);
        if (!ReadScalar(camera, "NearZ", loaded.camera.nearZ, detail, false))
            return fail("Camera: " + detail);
        if (!ReadScalar(camera, "FarZ", loaded.camera.farZ, detail, false))
            return fail("Camera: " + detail);
        if (!ReadScalar(camera, "Fov", loaded.camera.fov, detail, false))
            return fail("Camera: " + detail);
        if (!ReadMediumReference(camera, "Medium", media, loaded.camera.medium, detail))
            return fail("Camera: " + detail);

        loaded.camera.position = Point3f(position.x, position.y, position.z);
        loaded.camera.target = Point3f(target.x, target.y, target.z);
        loaded.camera.up = up;
    }

    XMLElement *objects = root->FirstChildElement("SceneObjects");
    if (!objects)
        return fail("<SceneObjects> not found in " + filePath);

    std::shared_ptr<Material> defaultMaterial = MakeDefaultMaterial();
    MaterialMap materials;
    XMLElement *materialNodes = root->FirstChildElement("Materials");
    if (materialNodes && !AppendMaterials(materialNodes, sceneDir + "texture/", materials, detail))
        return fail("<Materials>: " + detail);

    std::vector<std::shared_ptr<Primitive>> prims;
    std::vector<std::shared_ptr<Light>> lights;
    std::size_t objectCount = 0;
    for (XMLElement *object = objects->FirstChildElement("SceneObject"); object;
         object = object->NextSiblingElement("SceneObject"))
    {
        if (!AppendObject(object, sceneDir, materials, media, defaultMaterial, prims, lights, detail))
            return fail("<SceneObject> #" + std::to_string(objectCount + 1) + ": " + detail);
        ++objectCount;
    }

    if (prims.empty())
        return fail("scene contains no primitives: " + filePath);

    XMLElement *lightNodes = root->FirstChildElement("Lights");
    if (lightNodes && !AppendLights(lightNodes, sceneDir, lights, detail))
        return fail("<Lights>: " + detail);

    auto aggregate = std::make_shared<BVHAccel>(prims, 1, BVHAccel::SplitMethod::SAH);
    std::vector<std::shared_ptr<Medium>> ownedMedia;
    for (const auto &entry : media)
        ownedMedia.push_back(entry.second);
    loaded.scene = std::make_shared<Scene>(aggregate, lights, std::move(ownedMedia));
    loaded.objectCount = objectCount;
    loaded.primitiveCount = prims.size();
    loaded.lightCount = lights.size();
    out = std::move(loaded);
    return true;
}

} // namespace pbr

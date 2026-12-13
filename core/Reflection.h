
#ifndef PBR_CORE_REFLECTION_H
#define PBR_CORE_REFLECTION_H

// core/reflection.h*
#include "Geometry.h"
#include "Shape.h"
#include "Spectrum.h"
#include "Interaction.h"
#include "MicroFacet.h"

namespace pbr
{

// Reflection Declarations
Float FrDielectric(Float cosThetaI, Float etaI, Float etaT);
Spectrum FrConductor(Float cosThetaI, const Spectrum &etaI,
                     const Spectrum &etaT, const Spectrum &k);

// https://seblagarde.wordpress.com/2013/04/29/memo-on-fresnel-equations/
//
// The Schlick Fresnel approximation is:
//
// R = R(0) + (1 - R(0)) (1 - cos theta)^5,
//
// where R(0) is the reflectance at normal indicence.
inline Float SchlickWeight(Float cosTheta)
{
	Float m = Clamp(1 - cosTheta, 0, 1);
	return m * m * m * m * m;
}

inline Float FrSchlick(Float R0, Float cosTheta)
{
	return Lerp(SchlickWeight(cosTheta), R0, 1);
}

inline Spectrum FrSchlick(const Spectrum& R0, Float cosTheta)
{
	return Lerp(SchlickWeight(cosTheta), R0, Spectrum(1.));
}

// BSDF Inline Functions
inline Float CosTheta(const Vector3f &w)
{
    return w.z;
}
inline Float Cos2Theta(const Vector3f &w)
{
    return w.z * w.z;
}
inline Float AbsCosTheta(const Vector3f &w)
{
    return std::abs(w.z);
}
inline Float Sin2Theta(const Vector3f &w)
{
    return std::max((Float)0, (Float)1 - Cos2Theta(w));
}

inline Float SinTheta(const Vector3f &w)
{
    return std::sqrt(Sin2Theta(w));
}

inline Float TanTheta(const Vector3f &w)
{
    return SinTheta(w) / CosTheta(w);
}

inline Float Tan2Theta(const Vector3f &w)
{
    return Sin2Theta(w) / Cos2Theta(w);
}

inline Float CosPhi(const Vector3f &w)
{
    Float sinTheta = SinTheta(w);
    return (sinTheta == 0) ? 1 : Clamp(w.x / sinTheta, -1, 1);
}

inline Float SinPhi(const Vector3f &w)
{
    Float sinTheta = SinTheta(w);
    return (sinTheta == 0) ? 0 : Clamp(w.y / sinTheta, -1, 1);
}

inline Float Cos2Phi(const Vector3f &w)
{
    return CosPhi(w) * CosPhi(w);
}

inline Float Sin2Phi(const Vector3f &w)
{
    return SinPhi(w) * SinPhi(w);
}

inline Float CosDPhi(const Vector3f &wa, const Vector3f &wb)
{
    Float waxy = wa.x * wa.x + wa.y * wa.y;
    Float wbxy = wb.x * wb.x + wb.y * wb.y;
    if (waxy == 0 || wbxy == 0)
        return 1;
    return Clamp((wa.x * wb.x + wa.y * wb.y) / std::sqrt(waxy * wbxy), -1, 1);
}

inline Vector3f Reflect(const Vector3f &wo, const Vector3f &n)
{
    return -wo + 2 * Dot(wo, n) * n;
}

inline bool Refract(const Vector3f &wi, const Normal3f &n, Float eta, Vector3f *wt)
{
    // 根据菲涅尔定律计算sin2ThetaT
    Float cosThetaI = Dot(n, wi);
    Float sin2ThetaI = std::max(Float(0), Float(1 - cosThetaI * cosThetaI));
    Float sin2ThetaT = eta * eta * sin2ThetaI;

    // 处理全内反射，这个时候只有折射
    if (sin2ThetaT >= 1)
        return false;
    Float cosThetaT = std::sqrt(1 - sin2ThetaT);
    *wt = eta * -wi + (eta * cosThetaI - cosThetaT) * Vector3f(n);
    return true;
}

inline bool SameHemisphere(const Vector3f &w, const Vector3f &wp)
{
    return w.z * wp.z > 0;
}

inline bool SameHemisphere(const Vector3f &w, const Normal3f &wp)
{
    return w.z * wp.z > 0;
}

// BSDF的类型
enum BxDFType
{
    BSDF_REFLECTION = 1 << 0,
    BSDF_TRANSMISSION = 1 << 1,
    BSDF_DIFFUSE = 1 << 2,
    BSDF_GLOSSY = 1 << 3,
    BSDF_SPECULAR = 1 << 4,
    BSDF_ALL = BSDF_DIFFUSE | BSDF_GLOSSY | BSDF_SPECULAR | BSDF_REFLECTION |
               BSDF_TRANSMISSION,
};

// 双向散射分布函数
class BSDF
{
public:
    BSDF(const SurfaceInteraction &si, Float eta = 1)
        : eta(eta),
          ns(Normalize(si.shading.n)),
          ng(si.n),
          ss(ShadingTangent(ns, si.shading.dpdu)),
          ts(Cross(ns, ss))
    {
    }

    void Add(BxDF *b)
    {
        CHECK_LT(nBxDFs, MaxBxDFs);
        bxdfs[nBxDFs++] = b;
    }
    int NumComponents(BxDFType flags = BSDF_ALL) const;

    //世界空间向量转换到局部空间
    Vector3f WorldToLocal(const Vector3f &v) const
    {
        return Vector3f(Dot(v, ss), Dot(v, ts), Dot(v, ns));
    }

    //局部空间向量转换到世界空间
    Vector3f LocalToWorld(const Vector3f &v) const
    {
        return Vector3f(ss.x * v.x + ts.x * v.y + ns.x * v.z,
                        ss.y * v.x + ts.y * v.y + ns.y * v.z,
                        ss.z * v.x + ts.z * v.y + ns.z * v.z);
    }
    Spectrum f(const Vector3f &woW, const Vector3f &wiW,
               BxDFType flags = BSDF_ALL) const;
    Spectrum rho(int nSamples, const Point2f *samples1, const Point2f *samples2,
                 BxDFType flags = BSDF_ALL) const;
    Spectrum rho(const Vector3f &wo, int nSamples, const Point2f *samples,
                 BxDFType flags = BSDF_ALL) const;
    Spectrum Sample_f(const Vector3f &wo, Vector3f *wi, const Point2f &u,
                      Float *pdf, BxDFType type = BSDF_ALL,
                      BxDFType *sampledType = nullptr) const;
    Float Pdf(const Vector3f &wo, const Vector3f &wi,
              BxDFType flags = BSDF_ALL) const;
    std::string ToString() const;

    const Float eta;

private:
    static Vector3f ShadingTangent(const Normal3f &n, const Vector3f &dpdu)
    {
        // 法线贴图可能改变着色法线，将原切线投影到新的切平面。
        const Vector3f projected = Cross(Cross(n, dpdu), n);
        if (projected.LengthSquared() > 0.f)
            return Normalize(projected);

        Vector3f tangent, bitangent;
        CoordinateSystem(Vector3f(n), &tangent, &bitangent);
        return tangent;
    }

    ~BSDF()
    {
    }

    const Normal3f ns, ng;
    const Vector3f ss, ts;
    int nBxDFs = 0;
    static constexpr int MaxBxDFs = 8;
    BxDF *bxdfs[MaxBxDFs];
};

inline std::ostream &operator<<(std::ostream &os, const BSDF &bsdf)
{
    os << bsdf.ToString();
    return os;
}

class BxDF
{
public:
    virtual ~BxDF()
    {
    }
    BxDF(BxDFType type)
        : type(type)
    {
    }
    bool MatchesFlags(BxDFType t) const
    {
        return (type & t) == type;
    }
    virtual Spectrum f(const Vector3f &wo, const Vector3f &wi) const = 0;
    virtual Spectrum Sample_f(const Vector3f &wo, Vector3f *wi,
                              const Point2f &sample, Float *pdf,
                              BxDFType *sampledType = nullptr) const;
    virtual Spectrum rho(const Vector3f &wo, int nSamples,
                         const Point2f *samples) const;
    virtual Spectrum rho(int nSamples, const Point2f *samples1,
                         const Point2f *samples2) const;
    virtual Float Pdf(const Vector3f &wo, const Vector3f &wi) const;
    virtual std::string ToString() const = 0;

    const BxDFType type;
};

inline std::ostream &operator<<(std::ostream &os, const BxDF &bxdf)
{
    os << bxdf.ToString();
    return os;
}

// lambert反射模型
class LambertianReflection : public BxDF
{
public:
    LambertianReflection(const Spectrum &albedo)
        : BxDF(BxDFType(BSDF_REFLECTION | BSDF_DIFFUSE)), mAlbedo(albedo)
    {
    }
    Spectrum f(const Vector3f &wo, const Vector3f &wi) const;
    Spectrum rho(const Vector3f &, int, const Point2f *) const
    {
        return mAlbedo;
    }
    Spectrum rho(int, const Point2f *, const Point2f *) const
    {
        return mAlbedo;
    }
    std::string ToString() const;

private:
    const Spectrum mAlbedo;    //反照率系数
};

class LambertianTransmission : public BxDF
{
public:
    LambertianTransmission(const Spectrum &T)
        : BxDF(BxDFType(BSDF_TRANSMISSION | BSDF_DIFFUSE)), T(T)
    {
    }
    Spectrum f(const Vector3f &wo, const Vector3f &wi) const;
    Spectrum rho(const Vector3f &, int, const Point2f *) const
    {
        return T;
    }
    Spectrum rho(int, const Point2f *, const Point2f *) const
    {
        return T;
    }
    Spectrum Sample_f(const Vector3f &wo, Vector3f *wi, const Point2f &u,
                      Float *pdf, BxDFType *sampledType) const;
    Float Pdf(const Vector3f &wo, const Vector3f &wi) const;
    std::string ToString() const;

private:
    Spectrum T;
};

class OrenNayar : public BxDF
{
public:
    Spectrum f(const Vector3f &wo, const Vector3f &wi) const;
    OrenNayar(const Spectrum &R, Float sigma)
        : BxDF(BxDFType(BSDF_REFLECTION | BSDF_DIFFUSE)), mAlbedo(R)
    {
        sigma = Radians(sigma);
        Float sigma2 = sigma * sigma;
        mA = 1.f - (sigma2 / (2.f * (sigma2 + 0.33f)));
        mB = 0.45f * sigma2 / (sigma2 + 0.09f);
    }
    std::string ToString() const;

private:
    const Spectrum mAlbedo;
    Float mA, mB;
};

inline int BSDF::NumComponents(BxDFType flags) const
{
    int num = 0;
    for (int i = 0; i < nBxDFs; ++i)
    {
        if (bxdfs[i]->MatchesFlags(flags))
        {
            ++num;
        }
    }
    return num;
}

class Fresnel
{
public:
    virtual ~Fresnel();
    virtual Spectrum Evaluate(Float cosI) const = 0;
    virtual std::string ToString() const = 0;
};

inline std::ostream &operator<<(std::ostream &os, const Fresnel &f)
{
    os << f.ToString();
    return os;
}

// 导体菲涅耳反射率
class FresnelConductor : public Fresnel
{
public:
    Spectrum Evaluate(Float cosThetaI) const;
    FresnelConductor(const Spectrum &eta, const Spectrum &k)
        : mEta(eta), mK(k)
    {
    }
    std::string ToString() const;

private:
    Spectrum mEta, mK;
};

// 绝缘体菲涅耳反射率
class FresnelDielectric : public Fresnel
{
public:
    FresnelDielectric(Float etaI, Float etaT)
        : mEtaI(etaI), mEtaT(etaT)
    {
    }
    Spectrum Evaluate(Float cosThetaI) const;
    std::string ToString() const;

private:
    Float mEtaI, mEtaT;    // 两种物质的折射率
};

// Schlick菲涅耳反射率
class FresnelSchlick : public Fresnel
{
public:
	FresnelSchlick(const Spectrum& F0) : mF0(F0) {}
	Spectrum Evaluate(Float cosThetaI) const;
	std::string ToString() const;

private:
	const Spectrum mF0;
};

class FresnelSpecular : public BxDF
{
public:
    FresnelSpecular(const Spectrum &R, const Spectrum &T, Float etaA,
                    Float etaB, TransportMode mode)
        : BxDF(BxDFType(BSDF_REFLECTION | BSDF_TRANSMISSION | BSDF_SPECULAR)),
          mR(R),
          mT(T),
          mEtaA(etaA),
          mEtaB(etaB),
          mMode(mode)
    {
    }
    Spectrum f(const Vector3f &wo, const Vector3f &wi) const
    {
        return Spectrum(0.f);
    }
    Spectrum Sample_f(const Vector3f &wo, Vector3f *wi, const Point2f &u,
                      Float *pdf, BxDFType *sampledType) const;

    Float Pdf(const Vector3f &wo, const Vector3f &wi) const
    {
        return 0;
    }

    std::string ToString() const;

private:
    const Spectrum mR, mT;
    const Float mEtaA, mEtaB;
    const TransportMode mMode;
};

class FresnelNoOp : public Fresnel
{
public:
    Spectrum Evaluate(Float) const
    {
        return Spectrum(1.);
    }
    std::string ToString() const
    {
        return "[ FresnelNoOp ]";
    }
};

//镜面反射
class SpecularReflection : public BxDF
{
public:
    SpecularReflection(const Spectrum &R, Fresnel *fresnel)
        : BxDF(BxDFType(BSDF_REFLECTION | BSDF_SPECULAR)),
        mR(R), mFresnel(fresnel)
    {
    }
    Spectrum f(const Vector3f &wo, const Vector3f &wi) const
    {
        // 从实践意义上来说，几乎不可能出射方向刚好等于反射方向
        return Spectrum(0.f);
    }
    Spectrum Sample_f(const Vector3f &wo, Vector3f *wi, const Point2f &sample,
                      Float *pdf, BxDFType *sampledType) const;
    Float Pdf(const Vector3f &wo, const Vector3f &wi) const
    {
        return 0;
    }
    std::string ToString() const;

private:
    const Spectrum mR;
    const Fresnel *mFresnel;
};

class SpecularTransmission : public BxDF
{
public:
    SpecularTransmission(const Spectrum &T, Float etaA, Float etaB,
                         TransportMode mode)
        : BxDF(BxDFType(BSDF_TRANSMISSION | BSDF_SPECULAR)),
          T(T),
          etaA(etaA),
          etaB(etaB),
          fresnel(etaA, etaB),
          mode(mode)
    {
    }
    Spectrum f(const Vector3f &wo, const Vector3f &wi) const
    {
        return Spectrum(0.f);
    }
    Spectrum Sample_f(const Vector3f &wo, Vector3f *wi, const Point2f &sample,
                      Float *pdf, BxDFType *sampledType) const;
    Float Pdf(const Vector3f &wo, const Vector3f &wi) const
    {
        return 0;
    }
    std::string ToString() const;

private:
    const Spectrum T;
    const Float etaA, etaB;
    const FresnelDielectric fresnel;
    const TransportMode mode;
};

class MicrofacetReflection : public BxDF
{
public:
    MicrofacetReflection(const Spectrum &R,
                         MicrofacetDistribution *distribution, Fresnel *fresnel)
        : BxDF(BxDFType(BSDF_REFLECTION | BSDF_GLOSSY)),
          R(R),
          distribution(distribution),
          fresnel(fresnel)
    {
    }
    Spectrum f(const Vector3f &wo, const Vector3f &wi) const;
    Spectrum Sample_f(const Vector3f &wo, Vector3f *wi, const Point2f &u,
                      Float *pdf, BxDFType *sampledType) const;
    Float Pdf(const Vector3f &wo, const Vector3f &wi) const;
    std::string ToString() const;

private:
    const Spectrum R;
    const MicrofacetDistribution *distribution;
    const Fresnel *fresnel;
};

class MicrofacetTransmission : public BxDF
{
public:
    MicrofacetTransmission(const Spectrum &T,
                           MicrofacetDistribution *distribution, Float etaA,
                           Float etaB, TransportMode mode)
        : BxDF(BxDFType(BSDF_TRANSMISSION | BSDF_GLOSSY)),
          T(T),
          distribution(distribution),
          etaA(etaA),
          etaB(etaB),
          fresnel(etaA, etaB),
          mode(mode)
    {
    }
    Spectrum f(const Vector3f &wo, const Vector3f &wi) const;
    Spectrum Sample_f(const Vector3f &wo, Vector3f *wi, const Point2f &u,
                      Float *pdf, BxDFType *sampledType) const;
    Float Pdf(const Vector3f &wo, const Vector3f &wi) const;
    std::string ToString() const;

private:
    const Spectrum T;
    const MicrofacetDistribution *distribution;
    const Float etaA, etaB;
    const FresnelDielectric fresnel;
    const TransportMode mode;
};

// Cook-Torrance：漫反射项与镜面 DFG 项写在同一个 f() 里。
// 不能拆成 LambertianReflection + MicrofacetReflection 两个 BxDF 叠加，因为漫反射
// 权重 Kd = (1 - F)(1 - metallic) 中的 F 依赖入射方向，而材质在生成 BSDF 时还拿不到 wi
class CookTorranceBxDF : public BxDF
{
public:
	CookTorranceBxDF(const Spectrum& albedo, Float metallic, Float roughness,
		MicrofacetDistribution* distrib, Fresnel* fresnel);
	Spectrum f(const Vector3f& wo, const Vector3f& wi) const;
	Spectrum Sample_f(const Vector3f& wo, Vector3f* wi, const Point2f& u,
		Float* pdf, BxDFType* sampledType = nullptr) const;
	Float Pdf(const Vector3f& wo, const Vector3f& wi) const;
	std::string ToString() const;
private:
	// Smith 遮蔽-阴影项，k = (roughness + 1)^2 / 8
	Float GeometrySchlickGGX(Float NdotV) const;
	Float GeometrySmith(const Vector3f& wo, const Vector3f& wi) const;

	const Spectrum mAlbedo;             // 反照率
	const Float mMetallic, mRoughness;  // 金属度和粗糙度
	const Float mK;                     // Schlick-GGX 的 k，构造时预先算好
	MicrofacetDistribution* mDistrib;   // 负责 D 与可见法线采样
	Fresnel* mFresnel;                  // 一般为 FresnelSchlick(F0)
};

} // namespace pbr

#endif // PBR_CORE_REFLECTION_H

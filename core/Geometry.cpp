#include "Geometry.h"

namespace pbr
{

Vector3f SphericalDirection(Float sinTheta, Float cosTheta, Float phi)
{
    return Vector3f(sinTheta * std::cos(phi), sinTheta * std::sin(phi),
                    cosTheta);
}

Vector3f SphericalDirection(Float sinTheta, Float cosTheta, Float phi,
                            const Vector3f &x, const Vector3f &y,
                            const Vector3f &z)
{
    return sinTheta * std::cos(phi) * x + sinTheta * std::sin(phi) * y +
           cosTheta * z;
}

Float SphericalTheta(const Vector3f &v)
{
    return std::acos(Clamp(v.z, -1, 1));
}

Float SphericalPhi(const Vector3f &v)
{
    Float p = std::atan2(v.y, v.x);
    return (p < 0) ? (p + 2 * Pi) : p;
}

} // namespace pbr

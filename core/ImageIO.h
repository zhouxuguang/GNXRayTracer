#ifndef PBR_CORE_IMAGE_IO_H
#define PBR_CORE_IMAGE_IO_H

#include "Geometry.h"
#include "Spectrum.h"
#include <memory>
#include <string>

namespace pbr
{

// Read linear RGB texels in file row order. srgb describes LDR color inputs.
std::unique_ptr<RGBSpectrum[]> ReadImageRgb(const std::string &filename,
                                           Point2i &resolution, bool srgb);

} // namespace pbr

#endif // PBR_CORE_IMAGE_IO_H

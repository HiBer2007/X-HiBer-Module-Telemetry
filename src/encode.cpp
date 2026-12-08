// SPDX-License-Identifier: LGPL-3.0-or-later
#include "xh_telemetry_encode.hpp"

#include <cstdio>
#include <cstring>

namespace XH::Telemetry
{
inline namespace v1
{
size_t EncodeJustFloat(const float* values, size_t count, uint8_t* out) noexcept
{
    size_t pos = 0;
    for (size_t i = 0; i < count; i++)
    {
        const float v = values[i];
        std::memcpy(out + pos, &v, sizeof(v));
        pos += sizeof(v);
    }
    out[pos++] = 0x00U;
    out[pos++] = 0x00U;
    out[pos++] = 0x80U;
    out[pos++] = 0x7FU;
    return pos;
}

size_t EncodeFireWater(const char* name, const float* values, size_t count, uint8_t* out,
                       size_t cap) noexcept
{
    if ((out == nullptr) || (cap == 0U))
    {
        return 0U;
    }

    const int head = std::snprintf(reinterpret_cast<char*>(out), cap, "%s:",
                                   (name != nullptr) ? name : "data");
    if ((head < 0) || (static_cast<size_t>(head) >= cap))
    {
        return 0U;
    }

    size_t pos = static_cast<size_t>(head);
    for (size_t i = 0; i < count; i++)
    {
        const int w = std::snprintf(reinterpret_cast<char*>(out) + pos, cap - pos,
                                    (i == 0U) ? "%.6g" : ",%.6g", static_cast<double>(values[i]));
        if ((w < 0) || ((pos + static_cast<size_t>(w)) >= cap))
        {
            return 0U;
        }
        pos += static_cast<size_t>(w);
    }

    if ((pos + 1U) >= cap)
    {
        return 0U;
    }
    out[pos++] = '\n';
    return pos;
}
}  // namespace v1
}  // namespace XH::Telemetry

extern "C" const char* XH_TELEMETRY_v1_Version(void)
{
    return "0.2.0";
}

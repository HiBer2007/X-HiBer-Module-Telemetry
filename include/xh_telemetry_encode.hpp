// SPDX-License-Identifier: LGPL-3.0-or-later
#ifndef XH_TELEMETRY_ENCODE_HPP
#define XH_TELEMETRY_ENCODE_HPP

#include <cstddef>
#include <cstdint>

namespace XH::Telemetry
{
inline namespace v1
{
/// JustFloat 单帧字节数：count 个 float32（小端）+ 4 字节帧尾 00 00 80 7F
inline size_t JustFloatSize(size_t count) noexcept { return (count * 4U) + 4U; }

/// 编码一帧 JustFloat，返回写入字节数（= JustFloatSize(count)）
size_t EncodeJustFloat(const float* values, size_t count, uint8_t* out) noexcept;

/**
 * @brief 编码一行 FireWater：`name:v0,v1,...\n`
 * @return 写入字节数；缓冲区不足返回 0
 */
size_t EncodeFireWater(const char* name, const float* values, size_t count, uint8_t* out,
                       size_t cap) noexcept;
}  // namespace v1
}  // namespace XH::Telemetry

#endif

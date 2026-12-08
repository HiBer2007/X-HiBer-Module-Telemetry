// SPDX-License-Identifier: LGPL-3.0-or-later
/**
 * @file    cans_source.cpp
 * @brief   CANStream 流式源实现：静态池 + SPSC 环 + C ABI（src_fn 契约）。
 */
#include "xh_telemetry_cans.hpp"

#include <cstring>

#include "xh_telemetry.h"

namespace XH::Telemetry
{
inline namespace v1
{
namespace
{
alignas(8) uint8_t s_cans_arena[XH_TELEMETRY_CANS_ARENA_SIZE];
uint8_t* s_arena_next = s_cans_arena;
size_t s_arena_left = sizeof(s_cans_arena);

CansSource s_sources[XH_TELEMETRY_MAX_CANS_SOURCES];
}  // namespace

CansSource* CansSource::Create(const Config& cfg, bool* pool_full) noexcept
{
    if (pool_full != nullptr)
    {
        *pool_full = false;
    }

    for (auto& source : s_sources)
    {
        if (source.used())
        {
            continue;
        }
        if (!source.Init(cfg))
        {
            return nullptr;  /* arena 不足 */
        }
        return &source;
    }
    if (pool_full != nullptr)
    {
        *pool_full = true;
    }
    return nullptr;
}

bool CansSource::Init(const Config& cfg) noexcept
{
    const uint32_t want = (cfg.ring_bytes == 0U) ? 512U : static_cast<uint32_t>(cfg.ring_bytes);

    uint32_t cap = 1U;
    while (cap < want)
    {
        cap <<= 1U;
    }
    if (cap > s_arena_left)
    {
        return false;
    }

    ring_.Init(s_arena_next, cap);
    s_arena_next += cap;
    s_arena_left -= cap;
    used_ = true;
    return true;
}

uint32_t CansSource::Pull(uint8_t* buf, uint32_t cap) noexcept
{
    if ((buf == nullptr) || (cap == 0U) || (used_ == false))
    {
        return 0U;
    }

    const uint32_t avail = ring_.Available();
    if (avail == 0U)
    {
        return 0U;
    }

    const uint32_t n = (avail < cap) ? avail : cap;
    uint32_t done = 0;
    while (done < n)
    {
        const uint32_t cont = ring_.ContiguousAt(done);
        const uint32_t room = n - done;
        const uint32_t k = (cont < room) ? cont : room;
        std::memcpy(buf + done, ring_.PeekAt(done), k);
        done += k;
    }
    ring_.Commit(n);
    return n;
}
}  // namespace v1
}  // namespace XH::Telemetry

extern "C"
{
    using XH::Telemetry::v1::CansSource;

    /* C 接口：浅转接（空指针防护 + 字段透传 + 状态码映射） */
    XH_Status XH_TELEMETRY_v1_CansSourceCreate(const XH_TELEMETRY_CansSourceCfg* cfg, void** out)
    {
        if (out == nullptr)
        {
            return XH_STATUS_PTR_NULL;
        }

        CansSource::Config c{};
        if (cfg != nullptr)
        {
            c.ring_bytes = cfg->ring_bytes;
        }

        bool pool_full = false;
        auto* source = CansSource::Create(c, &pool_full);
        if (source == nullptr)
        {
            *out = nullptr;
            return pool_full ? XH_STATUS_FULL : XH_STATUS_NO_MEM;
        }
        *out = source;
        return XH_STATUS_OK;
    }

    XH_TELEMETRY_Transport* XH_TELEMETRY_v1_CansSourceTransport(void* cans_source)
    {
        if (cans_source == nullptr)
        {
            return nullptr;
        }
        auto* source = static_cast<CansSource*>(cans_source);
        return reinterpret_cast<XH_TELEMETRY_Transport*>(source->transport());
    }

    uint32_t XH_TELEMETRY_v1_CansSource(void* ctx, uint8_t* buf, uint32_t cap)
    {
        if (ctx == nullptr)
        {
            return 0U;
        }
        return static_cast<CansSource*>(ctx)->Pull(buf, cap);
    }

    uint32_t XH_TELEMETRY_v1_CansSourceQueued(void* cans_source)
    {
        return (cans_source == nullptr) ? 0U : static_cast<CansSource*>(cans_source)->queued();
    }

    uint32_t XH_TELEMETRY_v1_CansSourceDropped(void* cans_source)
    {
        return (cans_source == nullptr) ? 0U : static_cast<CansSource*>(cans_source)->dropped();
    }
}

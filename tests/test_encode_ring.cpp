#include <cstdio>
#include <cstring>

#include "xh_telemetry_encode.hpp"
#include "xh_telemetry_ring.hpp"

using namespace xh::telemetry;

static int g_fail = 0;

static void Check(bool ok, const char* what)
{
    if (!ok)
    {
        std::printf("FAIL: %s\n", what);
        g_fail++;
    }
}

static void TestJustFloat()
{
    const float values[2] = {1.0f, -2.5f};
    uint8_t out[16] = {};
    const size_t n = EncodeJustFloat(values, 2, out);
    Check(n == 12, "JustFloat size");
    const uint8_t expected[12] = {0x00, 0x00, 0x80, 0x3F, 0x00, 0x00, 0x20, 0xC0, 0x00, 0x00, 0x80,
                                  0x7F};
    Check(std::memcmp(out, expected, sizeof(expected)) == 0, "JustFloat bytes");
}

static void TestFireWater()
{
    const float values[2] = {1.0f, -2.5f};
    uint8_t out[64] = {};
    const size_t n = EncodeFireWater("bal", values, 2, out, sizeof(out));
    const char* expected = "bal:1,-2.5\n";
    Check(n == std::strlen(expected), "FireWater size");
    Check(std::memcmp(out, expected, n) == 0, "FireWater text");

    Check(EncodeFireWater("bal", values, 2, out, 4) == 0, "FireWater buffer full");
}

static void TestRing()
{
    float storage[4] = {};
    SpscRing<float> ring;
    ring.Init(storage, 4);
    Check(ring.Capacity() == 4, "ring capacity");

    const float a[3] = {1, 2, 3};
    Check(ring.PushBulk(a, 3), "ring push 3");
    Check(ring.Available() == 3, "ring available");
    Check(!ring.PushBulk(a, 3), "ring overflow drop");
    Check(ring.Dropped() == 3, "ring dropped count");

    Check(ring.PeekAt(0)[0] == 1.0f, "ring peek 0");
    Check(ring.ContiguousAt(0) == 3, "ring contiguous before wrap");
    ring.Commit(3);
    Check(ring.Available() == 0, "ring drained");

    const float b[4] = {4, 5, 6, 7};
    Check(ring.PushBulk(b, 4), "ring push 4");
    Check(ring.ContiguousAt(0) == 1, "ring wrap split point");
    ring.Commit(2);
    Check(ring.Available() == 2, "ring after commit");
}

int main()
{
    TestJustFloat();
    TestFireWater();
    TestRing();

    if (g_fail == 0)
    {
        std::printf("ALL PASS\n");
        return 0;
    }
    std::printf("%d FAILED\n", g_fail);
    return 1;
}

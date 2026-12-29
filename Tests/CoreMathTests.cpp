// Tests for Common/Math.h: the unit clamp, the finiteness fallback, the
// decibel conversions and twoPi.

#include <MakeASound/Common/Math.h>

#include <NanoTest/NanoTest.h>

#include <cmath>
#include <limits>
#include <numbers>

namespace CoreMathTests
{
using namespace nano;
using namespace MakeASound::Math;

namespace
{
constexpr auto nanF = std::numeric_limits<float>::quiet_NaN();
constexpr auto infF = std::numeric_limits<float>::infinity();

bool approx(float a, float b) noexcept
{
    return std::abs(a - b) < 1.0e-5f;
}

static_assert(twoPi<float> == 2.f * std::numbers::pi_v<float>);
static_assert(twoPi<double> == 6.283185307179586);

auto clampUnitCase = test("Core/Math/clampUnitKeepsTheEdgesAndPassesNaN") = []
{
    check(clampUnit(-1.f) == 0.f);
    check(clampUnit(-0.5f) == 0.f);
    check(clampUnit(0.25f) == 0.25f);
    check(clampUnit(2.0) == 1.0);
    check(clampUnit(-0.5) == 0.0);
    check(clampUnit(0.f) == 0.f);
    check(clampUnit(0.5f) == 0.5f);
    check(clampUnit(1.f) == 1.f);
    check(clampUnit(7.f) == 1.f);
    check(clampUnit(-infF) == 0.f);
    check(clampUnit(infF) == 1.f);
    check(std::isnan(clampUnit(nanF)));
};

auto finiteOrCase = test("Core/Math/finiteOrReplacesNaNAndInfinity") = []
{
    check(finiteOr(0.3f, 9.f) == 0.3f);
    check(finiteOr(nanF, 9.f) == 9.f);
    check(finiteOr(infF, 9.f) == 9.f);
    check(finiteOr(-infF, 9.f) == 9.f);
    check(finiteOr(std::numeric_limits<double>::quiet_NaN(), 0.5) == 0.5);
    check(clampUnit(finiteOr(nanF, 0.f)) == 0.f);
    check(clampUnit(finiteOr(infF, 0.f)) == 0.f);
};

auto decibelsToGainCase = test("Core/Math/decibelsToGain") = []
{
    check(decibelsToGain(0.f) == 1.f);
    check(approx(decibelsToGain(20.f), 10.f));
    check(approx(decibelsToGain(-20.f), 0.1f));
    check(approx(decibelsToGain(-6.f), 0.50118723f));
    check(decibelsToGain(-24.f) == std::pow(10.f, -24.f / 20.f));
};

auto gainToDecibelsCase = test("Core/Math/gainToDecibelsStopsAtTheFloor") = []
{
    check(gainToDecibels(1.f, -100.f) == 0.f);
    check(approx(gainToDecibels(10.f, -100.f), 20.f));
    check(approx(gainToDecibels(0.1f, -100.f), -20.f));
    check(gainToDecibels(0.f, -84.f) == -84.f);
    check(gainToDecibels(1.0e-9f, -84.f) == -84.f);
    check(std::isnan(gainToDecibels(nanF, -84.f)));
    check(approx(gainToDecibels(decibelsToGain(-12.f), -100.f), -12.f));
};
} // namespace
} // namespace CoreMathTests

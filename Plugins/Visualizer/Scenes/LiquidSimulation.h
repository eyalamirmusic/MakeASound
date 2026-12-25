#pragma once

#include "../SceneShaders.h"

#include <array>

// The moving parts of the Liquid scene: its balls of liquid and the pool's surface.
namespace Visualizer
{

namespace Liquid
{
// Lengths are in units of about the body's radius, with y up and the body around the
// origin.
inline constexpr auto poolHeight = -1.02f;
inline constexpr auto poolHalfSize = 3.f;
inline constexpr auto poolCells = 256;
inline constexpr auto poolCellSize =
    2.f * poolHalfSize / static_cast<float>(poolCells);

inline constexpr auto numLobes = 3;
inline constexpr auto numOrbiters = 7;
inline constexpr auto numDrips = 2;
inline constexpr auto firstOrbiter = numLobes;
inline constexpr auto firstDrip = firstOrbiter + numOrbiters;
inline constexpr auto numBalls = firstDrip + numDrips;

inline constexpr auto numWaves = 6;
inline constexpr auto numShimmers = 3;

// The slots of the motion buffer. Phases are in turns, from 0 to 1.
namespace Motion
{
inline constexpr auto low = 0;
inline constexpr auto slowLow = 1;
inline constexpr auto mid = 2;
inline constexpr auto high = 3;
inline constexpr auto kick = 4;

inline constexpr auto waves = 5;
inline constexpr auto shimmers = waves + numWaves;
inline constexpr auto lobes = shimmers + numShimmers;
inline constexpr auto orbits = lobes + numLobes;
inline constexpr auto breaths = orbits + numOrbiters;
inline constexpr auto drips = breaths + numOrbiters;
inline constexpr auto film = drips + numDrips;
inline constexpr auto count = film + 1;
} // namespace Motion

inline eacp::GPU::Float getRadians(const eacp::GPU::Float& turns)
{
    return turns * 6.2831853f;
}
} // namespace Liquid

// One thread: follows the energies, advances every phase and places the balls.
struct LiquidMotionKernel final : eacp::GPU::ComputeProgram
{
    LiquidMotionKernel() { compile(); }

    void define() override
    {
        using namespace eacp::GPU;
        using namespace Liquid;

        auto thread = threadId();

        auto follow = [&](int slot, const Float& target, float attack, float release)
        {
            auto held = motion[static_cast<unsigned>(slot)];
            auto rate = select(target > held, attack, release);
            auto value = mix(target, held, exp(rate * -delta));
            write(motion, thread + static_cast<unsigned>(slot), value);
            return value;
        };

        auto low =
            follow(Motion::low, clamp(energies[Energy::low], 0.f, 1.f), 11.f, 3.2f);
        auto slowLow = follow(Motion::slowLow, low, 1.3f, 1.3f);
        auto mid =
            follow(Motion::mid, clamp(energies[Energy::mid], 0.f, 1.f), 4.f, 1.6f);
        follow(Motion::high, clamp(energies[Energy::high], 0.f, 1.f), 9.f, 2.4f);
        auto onset = clamp((low - slowLow - 0.03f) * 4.f, 0.f, 1.f);
        auto kick = follow(Motion::kick, onset, 16.f, 3.6f);

        auto advance = [&](int slot, const Float& turnsPerSecond)
        {
            auto turns =
                fract(motion[static_cast<unsigned>(slot)] + turnsPerSecond * delta);
            write(motion, thread + static_cast<unsigned>(slot), turns);
            return turns;
        };

        auto flow = 0.55f + mid * 1.5f;

        for (auto index = 0; index < numWaves; ++index)
        {
            constexpr auto rates =
                std::array {0.071f, -0.083f, 0.097f, -0.113f, 0.131f, -0.149f};
            advance(Motion::waves + index,
                    flow * rates[static_cast<std::size_t>(index)]);
        }

        for (auto index = 0; index < numShimmers; ++index)
        {
            constexpr auto rates = std::array {0.41f, -0.53f, 0.61f};
            advance(Motion::shimmers + index,
                    flow * rates[static_cast<std::size_t>(index)]);
        }

        advance(Motion::film, flow * 0.05f);

        auto place = [&](int ball, const Float3& position, const Float& radius)
        {
            write(balls,
                  thread + static_cast<unsigned>(ball),
                  float4(position, radius));
        };

        auto swelling = 1.f + low * 0.13f + kick * 0.14f;

        for (auto index = 0; index < numLobes; ++index)
        {
            constexpr auto rates = std::array {0.037f, -0.047f, 0.029f};
            constexpr auto reaches = std::array {0.12f, 0.42f, 0.47f};
            constexpr auto radii = std::array {0.54f, 0.39f, 0.33f};
            auto slot = static_cast<std::size_t>(index);

            auto angle =
                getRadians(advance(Motion::lobes + index, flow * rates[slot]));
            auto reach = swelling * reaches[slot];
            place(index,
                  float3(cos(angle) * reach,
                         sin(angle * 2.f + 1.3f * static_cast<float>(index)) * reach
                             * 0.7f,
                         sin(angle) * reach),
                  swelling * radii[slot]);
        }

        for (auto index = 0; index < numOrbiters; ++index)
        {
            constexpr auto orbitRates = std::array {
                0.043f, -0.036f, 0.051f, 0.032f, -0.047f, 0.039f, -0.056f};
            constexpr auto breathRates =
                std::array {0.061f, 0.073f, 0.053f, 0.083f, 0.067f, 0.091f, 0.059f};
            constexpr auto tilts =
                std::array {0.35f, 0.75f, -0.55f, 0.15f, 0.6f, -0.8f, 0.45f};
            constexpr auto radii =
                std::array {0.23f, 0.15f, 0.19f, 0.11f, 0.17f, 0.09f, 0.13f};
            auto slot = static_cast<std::size_t>(index);

            auto angle =
                getRadians(advance(Motion::orbits + index, flow * orbitRates[slot]));
            auto breath = getRadians(
                advance(Motion::breaths + index, flow * breathRates[slot]));
            auto reach = 0.94f + sin(breath) * 0.36f + low * 0.10f + kick * 0.10f;
            auto lean = sin(angle + static_cast<float>(index) * 0.9f) * tilts[slot];

            place(firstOrbiter + index,
                  float3(cos(angle) * reach,
                         lean * reach * 0.85f + 0.08f,
                         sin(angle) * reach),
                  radii[slot] * (1.f + low * 0.25f));
        }

        for (auto index = 0; index < numDrips; ++index)
        {
            constexpr auto rates = std::array {0.17f, 0.125f};
            constexpr auto across = std::array {-0.16f, 0.24f};
            constexpr auto along = std::array {0.18f, 0.02f};
            constexpr auto radii = std::array {0.115f, 0.095f};
            constexpr auto fallingPart = 0.75f;
            auto slot = static_cast<std::size_t>(index);

            auto cycle =
                advance(Motion::drips + index, (0.8f + low * 0.9f) * rates[slot]);
            auto fall = cycle * (1.f / fallingPart);
            auto isFalling = fall < 1.f;
            auto height = -0.32f - fall * 0.30f - fall * fall * fall * fall * 0.75f;

            auto radius =
                select(isFalling, smoothstep(0.f, 0.4f, fall) * radii[slot], 0.02f);

            place(firstDrip + index,
                  float3(constant(across[slot]), height, along[slot]),
                  radius);
        }
    }

    eacp::GPU::Uniform<eacp::GPU::InputBuffer> energies;
    eacp::GPU::Uniform<eacp::GPU::OutputBuffer> motion;
    eacp::GPU::Uniform<eacp::GPU::OutputBuffer> balls;
    eacp::GPU::Uniform<eacp::GPU::Float> delta;

    EACP_SHADER(energies, motion, balls, delta)
};

// One step of the wave equation over the pool's cells, each a height and a velocity.
// Stable for a delta up to longestStep.
struct LiquidPoolKernel final : eacp::GPU::ComputeProgram
{
    static constexpr auto longestStep = 1.f / 90.f;

    LiquidPoolKernel() { compile(); }

    void define() override
    {
        using namespace eacp::GPU;
        using namespace Liquid;

        constexpr auto cells = static_cast<unsigned>(poolCells);
        constexpr auto lastCell = static_cast<float>(poolCells - 1);
        constexpr auto waveSpeed = 0.95f;
        constexpr auto stiffness =
            waveSpeed * waveSpeed / (poolCellSize * poolCellSize);

        auto cell = threadPosition();
        auto column = toFloat(cell.x);
        auto row = toFloat(cell.y);

        auto cellAt = [&](float x, float y)
        {
            auto neighbourColumn = toUInt(clamp(column + x, 0.f, lastCell) + 0.25f);
            auto neighbourRow = toUInt(clamp(row + y, 0.f, lastCell) + 0.25f);
            return before.read2(neighbourRow * cells + neighbourColumn);
        };

        auto centre = cellAt(0.f, 0.f);
        auto sides = cellAt(-1.f, 0.f) + cellAt(1.f, 0.f) + cellAt(0.f, -1.f)
                     + cellAt(0.f, 1.f);
        auto corners = cellAt(-1.f, -1.f) + cellAt(1.f, -1.f) + cellAt(-1.f, 1.f)
                       + cellAt(1.f, 1.f);
        auto curvature = (sides * 4.f + corners - centre * 20.f) * (1.f / 6.f);

        auto position = (float2(column, row) + 0.5f) * poolCellSize - poolHalfSize;
        auto reach = length(position);
        auto shore = smoothstep(poolHalfSize * 0.6f, poolHalfSize * 0.98f, reach);

        auto kick = motion[static_cast<unsigned>(Motion::kick)];
        auto force = exp(reach * reach * -22.f) * kick * -9.f;

        for (auto index = 0; index < numDrips; ++index)
        {
            auto ball = balls.read4(static_cast<unsigned>(firstDrip + index));
            auto away = position - float2(ball.x(), ball.z());
            auto depth = (ball.y() - poolHeight) * 11.f;
            auto splash = exp(dot(away, away) * -130.f) * exp(depth * depth * -1.f);
            force = force - splash * 16.f;
        }

        auto velocity = centre.y()
                        + delta
                              * (curvature.x() * stiffness + curvature.y() * 7.f
                                 + force - centre.x() * 0.8f);
        auto nextVelocity = velocity * exp(delta * (-0.75f - shore * 9.f));
        auto nextHeight = centre.x() + nextVelocity * delta;

        write(after,
              cell.y * cells + cell.x,
              clamp(float2(nextHeight, nextVelocity), -4.f, 4.f));
    }

    eacp::GPU::Uniform<eacp::GPU::InputBuffer> before;
    eacp::GPU::Uniform<eacp::GPU::OutputBuffer> after;
    eacp::GPU::Uniform<eacp::GPU::InputBuffer> motion;
    eacp::GPU::Uniform<eacp::GPU::InputBuffer> balls;
    eacp::GPU::Uniform<eacp::GPU::Float> delta;

    EACP_SHADER(before, after, motion, balls, delta)
};

} // namespace Visualizer

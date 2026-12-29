#pragma once

#include <eacp/GPU/GPU.h>

#include <array>

// Building blocks for the scenes' shaders, called from ShaderProgram::define() or
// ComputeProgram::define(). Colours are linear light; above 1 they bloom.
namespace Visualizer
{

struct ScreenVertex
{
    float position[2];
};

// Two triangles over the whole target, in clip space.
inline constexpr ScreenVertex screenQuad[] = {
    {{-1.f, -1.f}},
    {{1.f, -1.f}},
    {{-1.f, 1.f}},
    {{-1.f, 1.f}},
    {{1.f, -1.f}},
    {{1.f, 1.f}},
};

// From 0 to 1, with y up.
inline eacp::GPU::Float2 getScreenPosition(const eacp::GPU::Float2& clipPosition)
{
    return clipPosition * 0.5f + 0.5f;
}

// From 0 to 1, with y down, for sampling a render target.
inline eacp::GPU::Float2 getTextureCoordinates(const eacp::GPU::Float2& clipPosition)
{
    return eacp::GPU::float2(clipPosition.x() * 0.5f + 0.5f,
                             0.5f - clipPosition.y() * 0.5f);
}

inline eacp::GPU::Float3
    getTint(const eacp::GPU::Float& amount, float red, float green, float blue)
{
    return eacp::GPU::float3(amount * red, amount * green, amount * blue);
}

inline eacp::GPU::Float getLuminance(const eacp::GPU::Float3& colour)
{
    return colour.x() * 0.2126f + colour.y() * 0.7152f + colour.z() * 0.0722f;
}

// The shared palette over 0 to 1: hot pink, violet, blue, cyan, mint. Position it by
// frequency, so that bass is pink and treble mint.
inline eacp::GPU::Float3 getPaletteColour(const eacp::GPU::Float& position)
{
    using Stops = std::array<float, 5>;
    constexpr auto red = Stops {1.00f, 0.42f, 0.04f, 0.00f, 0.16f};
    constexpr auto green = Stops {0.03f, 0.05f, 0.22f, 0.72f, 1.00f};
    constexpr auto blue = Stops {0.30f, 1.00f, 1.00f, 0.90f, 0.42f};

    auto t = eacp::GPU::clamp(position, 0.f, 1.f);
    auto toViolet = eacp::GPU::smoothstep(0.f, 0.28f, t);
    auto toBlue = eacp::GPU::smoothstep(0.22f, 0.52f, t);
    auto toCyan = eacp::GPU::smoothstep(0.46f, 0.78f, t);
    auto toMint = eacp::GPU::smoothstep(0.74f, 1.f, t);

    auto blend = [&](const Stops& stops)
    {
        return stops[0] + toViolet * (stops[1] - stops[0])
               + toBlue * (stops[2] - stops[1]) + toCyan * (stops[3] - stops[2])
               + toMint * (stops[4] - stops[3]);
    };

    return eacp::GPU::float3(blend(red), blend(green), blend(blue));
}

// A band buffer (levels, peaks, or a row of the history starting at firstBand) at a
// position from 0 to 1 over the frequency range, interpolated between bands.
inline eacp::GPU::Float sampleBands(const eacp::GPU::InputBuffer& bands,
                                    const eacp::GPU::Float& position,
                                    int numBands,
                                    const eacp::GPU::UInt& firstBand)
{
    auto lastBand = static_cast<float>(numBands - 1);
    auto centred = eacp::GPU::clamp(
        position * static_cast<float>(numBands) - 0.5f, 0.f, lastBand);
    auto below = eacp::GPU::floor(centred);
    auto above = eacp::GPU::min(below + 1.f, lastBand);

    return eacp::GPU::mix(bands[firstBand + eacp::GPU::toUInt(below)],
                          bands[firstBand + eacp::GPU::toUInt(above)],
                          centred - below);
}

inline eacp::GPU::Float sampleBands(const eacp::GPU::InputBuffer& bands,
                                    const eacp::GPU::Float& position,
                                    int numBands)
{
    return sampleBands(bands, position, numBands, eacp::GPU::toUInt(position * 0.f));
}

// sampleBands through a cubic B-spline: no corners, for curves and surfaces. It
// lowers narrow peaks a little.
inline eacp::GPU::Float sampleBandsSmoothly(const eacp::GPU::InputBuffer& bands,
                                            const eacp::GPU::Float& position,
                                            int numBands)
{
    auto lastBand = static_cast<float>(numBands - 1);
    auto centred = eacp::GPU::clamp(
        position * static_cast<float>(numBands) - 0.5f, 0.f, lastBand);
    auto below = eacp::GPU::floor(centred);
    auto t = centred - below;
    auto rest = 1.f - t;

    auto bandAt = [&](float offset)
    {
        return bands[eacp::GPU::toUInt(
            eacp::GPU::clamp(below + offset, 0.f, lastBand))];
    };

    auto first = rest * rest * rest;
    auto second = t * t * (t * 3.f - 6.f) + 4.f;
    auto third = rest * rest * (rest * 3.f - 6.f) + 4.f;
    auto fourth = t * t * t;

    return (bandAt(-1.f) * first + bandAt(0.f) * second + bandAt(1.f) * third
            + bandAt(2.f) * fourth)
           * (1.f / 6.f);
}

// GPUSpectrumAnalyzer::getHistory(), interpolated between bands and rows. The age is
// in rows, 0 being the newest; newestRow is getNewestHistoryRow() as a Float uniform.
// A picture scrolls smoothly at an age of distance - getHistoryRowProgress().
inline eacp::GPU::Float sampleHistory(const eacp::GPU::InputBuffer& history,
                                      const eacp::GPU::Float& position,
                                      const eacp::GPU::Float& age,
                                      const eacp::GPU::Float& newestRow,
                                      int numBands,
                                      int numRows)
{
    auto oldest = static_cast<float>(numRows - 1);
    auto limited = eacp::GPU::clamp(age, 0.f, oldest);
    auto newer = eacp::GPU::floor(limited);

    auto rowAt = [&](const eacp::GPU::Float& wholeAge)
    {
        auto row = eacp::GPU::toUInt(newestRow + static_cast<float>(numRows)
                                     - wholeAge + 0.5f)
                   % static_cast<unsigned>(numRows);
        return sampleBands(
            history, position, numBands, row * static_cast<unsigned>(numBands));
    };

    return eacp::GPU::mix(
        rowAt(newer), rowAt(eacp::GPU::min(newer + 1.f, oldest)), limited - newer);
}

// The slots of GPUSpectrumAnalyzer::getEnergies().
namespace Energy
{
inline constexpr auto low = 0u;
inline constexpr auto mid = 1u;
inline constexpr auto high = 2u;
inline constexpr auto all = 3u;
} // namespace Energy

// From 0 to 1, the same for the same input.
inline eacp::GPU::Float getHash(const eacp::GPU::Float2& position)
{
    auto folded = eacp::GPU::fract(position * 0.1031f);
    auto mixed = folded.x() * (folded.y() + 33.33f) + folded.y() * 17.17f;
    return eacp::GPU::fract((folded.x() + mixed) * (folded.y() + mixed) * 91.7f);
}

// Smooth value noise from 0 to 1, with features one unit wide.
inline eacp::GPU::Float getNoise(const eacp::GPU::Float2& position)
{
    auto cell = eacp::GPU::floor(position);
    auto within = position - cell;
    auto blend = within * within * (3.f - within * 2.f);

    auto cornerAt = [&](float x, float y)
    { return getHash(eacp::GPU::float2(cell.x() + x, cell.y() + y)); };

    return eacp::GPU::mix(
        eacp::GPU::mix(cornerAt(0.f, 0.f), cornerAt(1.f, 0.f), blend.x()),
        eacp::GPU::mix(cornerAt(0.f, 1.f), cornerAt(1.f, 1.f), blend.x()),
        blend.y());
}

} // namespace Visualizer

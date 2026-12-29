#pragma once

#include "LiquidSimulation.h"

#include <cmath>

namespace Visualizer
{

// The camera and materials of the Liquid scene, for the three kernels that draw it in
// linear light, one thread per pixel: LiquidMarchKernel, LiquidBodyKernel and
// LiquidPictureKernel, in that order.
struct LiquidRaymarcher : eacp::GPU::ComputeProgram
{
    using Float = eacp::GPU::Float;
    using Float2 = eacp::GPU::Float2;
    using Float3 = eacp::GPU::Float3;
    using Float4 = eacp::GPU::Float4;

    static constexpr auto boundingRadius = 1.85f;
    static constexpr auto refractionIndex = 1.36f;
    static constexpr auto surfaceSteps = 56u;
    static constexpr auto reflectionSteps = 32u;
    static constexpr auto interiorSteps = 16u;

    struct View
    {
        Float3 eye;
        Float3 ray;
        Float toPool;
    };

    View getView()
    {
        using namespace eacp::GPU;

        auto cell = threadPosition();
        auto across = ((toFloat(cell.x) + 0.5f) * 2.f - width) * pixelSize;
        auto up = (height * 0.9f - (toFloat(cell.y) + 0.5f) * 2.f) * pixelSize;

        auto forward = float3(
            sinYaw * cosPitch * -1.f, sinPitch * -1.f, cosYaw * cosPitch * -1.f);
        auto right = float3(cosYaw, 0.f, sinYaw * -1.f);
        auto above = cross(right, forward);
        auto ray = normalize(forward + right * across + above * up);
        auto eye =
            forward * -cameraDistance + float3(constant(0.f), cameraLift, 0.f);

        auto toPool = select(ray.y() < -0.0005f,
                             (Liquid::poolHeight - eye.y()) / min(ray.y(), -0.0005f),
                             1000.f);

        return {eye, ray, toPool};
    }

    // The gradient in xyz, the distance in w.
    auto makeFieldFunction()
    {
        return function<Float4(Float3)>(
            "liquidField", [&](Float3 position) { return getField(position); });
    }

    auto makeSurroundingsFunction()
    {
        return function<Float3(Float3)>("liquidSurroundings",
                                        [&](Float3 direction)
                                        { return getSurroundings(direction); });
    }

    Float getPixelAngle() { return pixelSize * 1.6f; }

    Float getMotion(int slot) { return motion[static_cast<unsigned>(slot)]; }

    Float getPhase(int slot) { return Liquid::getRadians(getMotion(slot)); }

    Float4 getBall(int index) { return balls.read4(static_cast<unsigned>(index)); }

    struct Wave
    {
        float x, y, z, amount;
    };

    // The gradient in xyz, the value in w.
    template <std::size_t Size>
    Float4 getWaves(const Float3& position,
                    const std::array<Wave, Size>& waves,
                    int firstPhase)
    {
        using namespace eacp::GPU;

        auto waveAt = [&](int index)
        {
            auto wave = waves[static_cast<std::size_t>(index)];
            auto angle = position.x() * wave.x + position.y() * wave.y
                         + position.z() * wave.z + getPhase(firstPhase + index);
            auto slope = cos(angle) * wave.amount;
            return float4(slope * wave.x,
                          slope * wave.y,
                          slope * wave.z,
                          sin(angle) * wave.amount);
        };

        auto sum = waveAt(0);

        for (auto index = 1; index < static_cast<int>(Size); ++index)
            sum = sum + waveAt(index);

        return sum;
    }

    // A union without a crease, down to the curvature that reflections show.
    static Float4 merge(const Float4& first, const Float4& second, float blendWidth)
    {
        using namespace eacp::GPU;

        auto difference = first.w() - second.w();
        auto overlap = max(blendWidth - abs(difference), 0.f) * (1.f / blendWidth);
        auto share = overlap * overlap * 0.5f;
        auto towardsSecond = select(difference > 0.f, 1.f - share, share);
        auto blended = mix(first, second, towardsSecond);
        auto distance = min(first.w(), second.w())
                        - overlap * overlap * overlap * (blendWidth / 6.f);
        return float4(blended.xyz(), distance);
    }

    Float4 getField(const Float3& position)
    {
        using namespace eacp::GPU;

        constexpr auto waves =
            std::array<Wave, Liquid::numWaves> {{{2.9f, 1.3f, -1.9f, 0.034f},
                                                 {-1.7f, 3.4f, 2.3f, 0.030f},
                                                 {3.7f, -2.6f, 3.1f, 0.022f},
                                                 {-4.3f, -3.1f, 2.7f, 0.017f},
                                                 {5.3f, 4.1f, -3.7f, 0.0105f},
                                                 {-3.9f, 6.1f, 5.7f, 0.0075f}}};

        auto ballAt = [&](int index)
        {
            auto ball = getBall(index);
            auto away = position - ball.xyz();
            auto reach = max(length(away), 0.0001f);
            return float4(away / reach, reach - ball.w());
        };

        auto merged = ballAt(0);

        for (auto index = 1; index < Liquid::numBalls; ++index)
        {
            auto blendWidth = index < Liquid::firstOrbiter ? 0.5f
                              : index < Liquid::firstDrip  ? 0.34f
                                                           : 0.26f;
            merged = merge(merged, ballAt(index), blendWidth);
        }

        auto swell = 1.f + getMotion(Liquid::Motion::low) * 0.9f
                     + getMotion(Liquid::Motion::mid) * 0.5f;
        return merged - getWaves(position, waves, Liquid::Motion::waves) * swell;
    }

    static Float getSoftbox(const Float3& direction,
                            const std::array<float, 3>& facing,
                            float halfWidth,
                            float halfHeight,
                            float softness)
    {
        using namespace eacp::GPU;

        auto flat = std::sqrt(facing[0] * facing[0] + facing[2] * facing[2]);
        auto size = std::sqrt(flat * flat + facing[1] * facing[1]);
        auto x = facing[0] / size;
        auto y = facing[1] / size;
        auto z = facing[2] / size;
        auto level = flat / size;

        auto towards = direction.x() * x + direction.y() * y + direction.z() * z;
        auto nearer = max(towards, 0.02f);
        auto sideways =
            (direction.x() * (z / level) - direction.z() * (x / level)) / nearer;
        auto upwards = (direction.y() * level
                        - (direction.x() * x + direction.z() * z) * (y / level))
                       / nearer;

        auto isWithin = [&](const Float& offset, float halfSize)
        {
            return 1.f
                   - smoothstep(
                       halfSize - softness, halfSize + softness, abs(offset));
        };

        auto falloff = 0.72f + 0.28f * clamp(upwards / halfHeight, -1.f, 1.f);
        return isWithin(sideways, halfWidth) * isWithin(upwards, halfHeight)
               * falloff * smoothstep(0.02f, 0.2f, towards);
    }

    // What the camera sees where there is no liquid.
    Float3 getBackdrop(const Float3& direction)
    {
        using namespace eacp::GPU;

        auto elevation = direction.y();
        auto facing = max(direction.z() * -1.f, 0.f);
        auto horizon = exp(abs(elevation + 0.02f) * -9.f);
        auto aside = direction.x() * direction.x();
        auto glow = facing * exp(aside * -5.5f - elevation * elevation * 9.f);
        auto low = getMotion(Liquid::Motion::low);

        return float3(constant(0.0010f), 0.0013f, 0.0036f)
               + getTint(horizon * exp(aside * -3.f), 0.0035f, 0.007f, 0.021f)
               + getTint(glow * (0.6f + low * 0.9f), 0.011f, 0.006f, 0.030f);
    }

    // The liquid's light in the air around it.
    Float3 getHalo(const Float3& eye, const Float3& ray, const Float& farthest)
    {
        using namespace eacp::GPU;

        auto haloAt = [&](int index)
        {
            auto ball = getBall(index);
            auto towards = ball.xyz() - eye;
            auto along = clamp(dot(towards, ray), 0.f, farthest);
            auto away = max(length(towards - ray * along) - ball.w(), 0.f);
            auto strength = exp(away * -5.5f) * smoothstep(0.f, 0.2f, ball.w());
            return float4(ball.xyz() * strength, strength);
        };

        auto sum = haloAt(0);

        for (auto index = 1; index < Liquid::numBalls; ++index)
            sum = sum + haloAt(index);

        auto strength = sum.w() / (1.f + sum.w());
        auto source = sum.xyz() / max(sum.w(), 0.0001f);
        auto low = getMotion(Liquid::Motion::low);
        return getBodyColour(source) * (strength * (0.012f + low * 0.085f));
    }

    // The studio around the liquid, seen only in it.
    Float3 getSurroundings(const Float3& direction)
    {
        using namespace eacp::GPU;

        auto elevation = direction.y();
        auto mirrored = float3(direction.x(), abs(elevation), direction.z());
        auto low = getMotion(Liquid::Motion::low);

        auto key =
            getSoftbox(mirrored, {-0.62f, 0.78f, 0.52f}, 0.46f, 0.30f, 0.035f);
        auto cool = getSoftbox(mirrored, {0.94f, 0.32f, 0.10f}, 0.16f, 0.85f, 0.04f);
        auto pink =
            getSoftbox(mirrored, {-0.90f, 0.22f, -0.42f}, 0.20f, 0.75f, 0.06f);
        auto top = getSoftbox(mirrored, {0.22f, 0.80f, -0.66f}, 0.85f, 0.26f, 0.12f);

        auto lamps = getTint(key, 5.2f, 5.0f, 4.8f) + getTint(cool, 0.4f, 3.0f, 4.0f)
                     + getTint(pink, 4.0f, 0.35f, 1.9f)
                     + getTint(top * (1.f + low), 0.75f, 0.65f, 2.4f);

        auto sky = getTint(exp(abs(elevation) * -3.5f), 0.10f, 0.12f, 0.34f)
                   + getTint(max(elevation, 0.f), 0.03f, 0.06f, 0.14f)
                   + getTint(max(direction.z() * -1.f, 0.f), 0.10f, 0.05f, 0.22f)
                   + getTint(max(direction.x(), 0.f), 0.f, 0.10f, 0.12f);

        auto fromPool = 1.f - smoothstep(-0.06f, 0.02f, elevation);
        return (sky + lamps) * (1.f - fromPool * 0.78f);
    }

    // Pink through violet and blue to cyan, drifting through the body.
    Float3 getBodyColour(const Float3& position)
    {
        using namespace eacp::GPU;

        auto drift = getPhase(Liquid::Motion::film);
        auto place =
            0.44f + sin(position.x() * 1.3f + position.y() * 0.9f + drift) * 0.26f
            + sin(position.z() * 1.7f - position.y() * 1.4f - drift) * 0.14f;
        return getPaletteColour(place);
    }

    static Float getFresnel(const Float& facing, float straightOn)
    {
        auto rest = 1.f - eacp::GPU::clamp(facing, 0.f, 1.f);
        auto squared = rest * rest;
        return straightOn + (1.f - straightOn) * squared * squared * rest;
    }

    Float3 getFilm(const Float3& position, const Float3& normal, const Float& facing)
    {
        using namespace eacp::GPU;

        auto drift = getPhase(Liquid::Motion::film);
        auto thickness =
            1.15f + normal.y() * 0.55f
            + sin(position.x() * 2.3f + position.z() * 1.9f + drift) * 0.28f
            + sin(position.y() * 3.1f - position.x() * 1.1f - drift) * 0.22f;
        auto turns = thickness * (0.45f + facing * 0.55f) * 6.2831853f;
        auto red = cos(turns);
        auto green = cos(turns * 1.22f - 0.4f);
        auto blue = cos(turns * 1.47f - 0.9f);
        return float3(red, green, blue) * 0.5f + 0.5f;
    }

    static Float getGlint(const Float3& reflected, const std::array<float, 3>& lamp)
    {
        using namespace eacp::GPU;

        auto size =
            std::sqrt(lamp[0] * lamp[0] + lamp[1] * lamp[1] + lamp[2] * lamp[2]);
        auto towards = reflected.x() * (lamp[0] / size)
                       + reflected.y() * (lamp[1] / size)
                       + reflected.z() * (lamp[2] / size);
        return exp((towards - 1.f) * 900.f);
    }

    template <typename Field, typename Surroundings>
    Float3 getBody(const Field& field,
                   const Surroundings& surroundings,
                   const Float3& position,
                   const Float3& ray)
    {
        using namespace eacp::GPU;

        constexpr auto ripples =
            std::array<Wave, Liquid::numShimmers> {{{17.f, 11.f, -14.f, 0.0021f},
                                                    {-13.f, 19.f, 12.f, 0.0019f},
                                                    {15.f, -16.f, 21.f, 0.0015f}}};

        auto high = getMotion(Liquid::Motion::high);
        auto low = getMotion(Liquid::Motion::low);
        auto shimmer = getWaves(position, ripples, Liquid::Motion::shimmers).xyz();
        auto normal =
            var(normalize(field(position).xyz() + shimmer * (high * 1.6f)));
        auto facing = var(max(dot(normal.get(), ray) * -1.f, 0.f));

        auto inward = var(refract(ray, normal.get(), 1.f / refractionIndex));
        auto entry = position - normal.get() * 0.015f;
        auto depth = var(0.02f);
        auto step = var(0u);

        auto traverse = [&]
        {
            auto beneath = var(field(entry + inward.get() * depth.get()).w() * -1.f);
            ifThen(beneath.get() < 0.002f,
                   [&]
                   {
                       depth += beneath.get();
                       breakLoop();
                   });
            depth += max(beneath.get(), 0.012f);
            step += 1u;
        };

        loop(step.get() < interiorSteps, traverse);

        auto exit = entry + inward.get() * depth.get();
        auto back = var(normalize(field(exit).xyz()) * -1.f);
        auto leaving = var(refract(inward.get(), back.get(), refractionIndex));
        auto isTrapped = dot(leaving.get(), leaving.get()) < 0.01f;
        auto outward =
            select(isTrapped, reflect(inward.get(), back.get()), leaving.get());

        auto colour = getBodyColour(position + inward.get() * (depth.get() * 0.5f));
        auto thickness = depth.get();
        auto absorption = float3(constant(1.15f), 1.15f, 1.15f) - colour;
        auto tint = float3(exp(absorption.x() * thickness * -1.9f),
                           exp(absorption.y() * thickness * -1.9f),
                           exp(absorption.z() * thickness * -1.9f));
        auto within =
            colour * ((1.f - exp(thickness * -1.1f)) * (0.045f + low * 0.30f));
        auto transmitted = surroundings(outward) * tint + within;

        auto mirrored = var(reflect(ray, normal.get()));
        auto fresnel = getFresnel(facing.get(), 0.055f);
        auto film = getFilm(position, normal.get(), facing.get());
        auto coating = 0.35f + film * 1.15f;
        auto filmStrength = 0.05f * (1.f - fresnel);
        auto reflected =
            surroundings(mirrored.get()) * coating * (fresnel + filmStrength);

        auto whiteGlint = getGlint(mirrored.get(), {-0.35f, 0.80f, 0.75f});
        auto cyanGlint = getGlint(mirrored.get(), {0.80f, 0.55f, 0.55f});

        return transmitted * (1.f - fresnel) + reflected
               + getTint(whiteGlint, 9.f, 9.f, 9.f)
               + getTint(cyanGlint, 1.5f, 5.f, 6.f);
    }

    // The pool's height, then its slope along x and along z.
    Float3 getSurface(const Float2& place)
    {
        using namespace eacp::GPU;

        constexpr auto cells = static_cast<unsigned>(Liquid::poolCells);
        constexpr auto lastCell = static_cast<float>(Liquid::poolCells - 1);
        constexpr auto sixth = 1.f / 6.f;

        auto centred = (place + Liquid::poolHalfSize) / Liquid::poolCellSize - 0.5f;
        auto below = floor(centred);
        auto t = centred - below;
        auto rest = 1.f - t;

        auto weights =
            std::array<Float2, 4> {rest * rest * rest * sixth,
                                   (t * t * (t * 3.f - 6.f) + 4.f) * sixth,
                                   (rest * rest * (rest * 3.f - 6.f) + 4.f) * sixth,
                                   t * t * t * sixth};
        auto slopes = std::array<Float2, 4> {rest * rest * -0.5f,
                                             t * (t * 1.5f - 2.f),
                                             rest * (2.f - rest * 1.5f),
                                             t * t * 0.5f};

        auto cellAt = [&](const Float& firstCell, std::size_t offset)
        {
            auto index = firstCell + static_cast<float>(offset) - 1.f;
            return toUInt(clamp(index, 0.f, lastCell) + 0.25f);
        };

        auto sum = float3(constant(0.f), 0.f, 0.f);

        for (auto y = std::size_t {0}; y < 4; ++y)
        {
            auto firstOfRow = cellAt(below.y(), y) * cells;
            auto row = float2(constant(0.f), 0.f);

            for (auto x = std::size_t {0}; x < 4; ++x)
                row = row
                      + float2(weights[x].x(), slopes[x].x())
                            * pool.read2(firstOfRow + cellAt(below.x(), x)).x();

            sum = sum
                  + float3(row.x() * weights[y].y(),
                           row.y() * weights[y].y(),
                           row.x() * slopes[y].y());
        }

        auto isInside = 1.f
                        - smoothstep(Liquid::poolHalfSize * 0.8f,
                                     Liquid::poolHalfSize * 0.98f,
                                     length(place));
        auto perCell = 1.f / Liquid::poolCellSize;
        return sum * float3(constant(1.f), perCell, perCell) * isInside;
    }

    template <typename Field, typename Surroundings>
    Float3 getPool(const Field& field,
                   const Surroundings& surroundings,
                   const Float3& flat,
                   const Float3& ray,
                   const Float& distance)
    {
        using namespace eacp::GPU;

        constexpr auto swell =
            std::array<Wave, Liquid::numShimmers> {{{2.1f, 0.f, 3.3f, 0.0110f},
                                                    {-4.9f, 0.f, 3.6f, 0.0055f},
                                                    {8.7f, 0.f, 6.9f, 0.0022f}}};

        auto shift =
            getSurface(float2(flat.x(), flat.z())).x() / min(ray.y(), -0.12f);
        auto place = var(flat + ray * shift);
        auto ground = float2(place.get().x(), place.get().z());
        auto surface = var(getSurface(ground));
        auto drifting = getWaves(place.get(), swell, Liquid::Motion::shimmers);
        auto calming = exp(distance * -0.10f);
        auto slopeX = (surface.get().y() * 1.5f + drifting.x()) * calming;
        auto slopeZ = (surface.get().z() * 1.5f + drifting.z()) * calming;
        auto normal = normalize(float3(slopeX * -1.f, constant(1.f), slopeZ * -1.f));

        auto bounced = reflect(ray, normal);
        auto mirrored = var(
            normalize(float3(bounced.x(), max(bounced.y(), 0.01f), bounced.z())));
        auto fresnel = getFresnel(dot(normal, ray) * -1.f, 0.10f);

        auto along = max(dot(place.get(), mirrored.get()) * -1.f, 0.f);
        auto closest = place.get() + mirrored.get() * along;
        auto chord = boundingRadius * boundingRadius - dot(closest, closest);
        auto halfChord = sqrt(max(chord, 0.f));
        auto travelled = var(max(along - halfChord, 0.02f));
        auto end = along + halfChord;
        auto nearest = var(1000.f);
        auto nearestTravelled = var(0.f);
        auto step = var(0u);

        auto march = [&]
        {
            auto away =
                var(field(place.get() + mirrored.get() * travelled.get()).w());
            ifThen(away.get() < nearest.get(),
                   [&]
                   {
                       nearest = away.get();
                       nearestTravelled = travelled.get();
                   });
            ifThen(away.get() < 0.0015f, [&] { breakLoop(); });
            travelled += max(away.get() * 0.95f, 0.004f);
            step += 1u;
        };

        ifThen(
            chord > 0.f,
            [&]
            { loop(step.get() < reflectionSteps && travelled.get() < end, march); });

        auto image = var(getReflectedStudio(mirrored.get()));
        auto pixel = (distance + nearestTravelled.get()) * getPixelAngle();
        auto shown = 1.f - smoothstep(0.4f, 1.8f, nearest.get() / pixel);

        ifThen(shown > 0.001f,
               [&]
               {
                   auto hit = place.get() + mirrored.get() * nearestTravelled.get();
                   auto body =
                       getDistantBody(field, surroundings, hit, mirrored.get());
                   image = mix(image.get(), body, shown);
               });

        auto low = getMotion(Liquid::Motion::low);
        auto gathered = clamp(surface.get().x() * 9.f, -0.6f, 2.f);
        auto lit = exp(dot(ground, ground) * -1.1f) * (0.035f + low * 0.20f)
                   * (1.f + gathered);
        auto depths = getBodyColour(place.get()) * lit
                      + float3(constant(0.0015f), 0.003f, 0.008f);

        auto surfaceLight =
            image.get() * (fresnel * 2.2f) + depths * (1.f - fresnel);
        auto haze = 1.f - exp(distance * distance * -0.006f);
        return mix(surfaceLight, getBackdrop(ray), haze);
    }

    // Thin tubes above most of what flat water mirrors: ripples draw them as lines.
    Float3 getReflectedStudio(const Float3& direction)
    {
        using namespace eacp::GPU;

        auto tubeAt = [&](float elevation, float thickness)
        {
            auto away = (direction.y() - elevation) / thickness;
            return exp(away * away * -1.f);
        };

        auto behind = smoothstep(0.1f, 0.5f, direction.z() * -1.f);
        auto place = clamp(direction.x() * 0.9f + 0.45f, 0.f, 1.f);
        auto tubes = tubeAt(0.34f, 0.007f) * 0.75f + tubeAt(0.61f, 0.012f) * 4.f
                     + tubeAt(0.71f, 0.022f) * 9.f;
        return getBackdrop(direction) * 1.6f
               + getPaletteColour(place) * (tubes * behind);
    }

    template <typename Field, typename Surroundings>
    Float3 getDistantBody(const Field& field,
                          const Surroundings& surroundings,
                          const Float3& position,
                          const Float3& ray)
    {
        using namespace eacp::GPU;

        auto normal = var(normalize(field(position).xyz()));
        auto facing = max(dot(normal.get(), ray) * -1.f, 0.f);
        auto fresnel = getFresnel(facing, 0.07f);
        auto through = normalize(ray - normal.get() * 0.35f);
        auto colour = getBodyColour(position);
        auto low = getMotion(Liquid::Motion::low);

        return surroundings(through) * colour * (0.5f * (1.f - fresnel))
               + colour * (facing * (0.04f + low * 0.25f))
               + surroundings(reflect(ray, normal.get())) * fresnel;
    }

    eacp::GPU::Uniform<eacp::GPU::WritableTexture2D> target;
    eacp::GPU::Uniform<eacp::GPU::InputBuffer> motion;
    eacp::GPU::Uniform<eacp::GPU::InputBuffer> balls;
    eacp::GPU::Uniform<eacp::GPU::InputBuffer> pool;
    eacp::GPU::Uniform<eacp::GPU::Float> width;
    eacp::GPU::Uniform<eacp::GPU::Float> height;

    // Half a pixel at a distance of 1.
    eacp::GPU::Uniform<eacp::GPU::Float> pixelSize;

    eacp::GPU::Uniform<eacp::GPU::Float> cameraDistance;
    eacp::GPU::Uniform<eacp::GPU::Float> cameraLift;
    eacp::GPU::Uniform<eacp::GPU::Float> sinYaw;
    eacp::GPU::Uniform<eacp::GPU::Float> cosYaw;
    eacp::GPU::Uniform<eacp::GPU::Float> sinPitch;
    eacp::GPU::Uniform<eacp::GPU::Float> cosPitch;
};

// The body's distance along the ray, then how much of the pixel it covers.
struct LiquidMarchKernel final : LiquidRaymarcher
{
    LiquidMarchKernel() { compile(); }

    void define() override
    {
        using namespace eacp::GPU;

        auto field = makeFieldFunction();
        auto [eye, ray, toPool] = getView();
        auto pixelAngle = getPixelAngle();

        auto along = dot(eye, ray) * -1.f;
        auto closest = eye + ray * along;
        auto chord = boundingRadius * boundingRadius - dot(closest, closest);
        auto halfChord = sqrt(max(chord, 0.f));
        auto start = max(along - halfChord, 0.05f);
        auto end = min(along + halfChord, toPool);

        auto travelled = var(start);
        auto bestTravelled = var(start);
        auto bestRatio = var(1000.f);
        auto step = var(0u);

        auto march = [&, eye = eye, ray = ray]
        {
            auto distance = var(field(eye + ray * travelled.get()).w());
            auto ratio = var(distance.get() / travelled.get());

            ifThen(ratio.get() < bestRatio.get(),
                   [&]
                   {
                       bestRatio = ratio.get();
                       bestTravelled = travelled.get();
                   });

            ifThen(ratio.get() < pixelAngle * 0.25f, [&] { breakLoop(); });
            travelled +=
                max(distance.get() * 0.88f, travelled.get() * pixelAngle * 0.5f);
            step += 1u;
        };

        ifThen(chord > 0.f && start < end,
               [&]
               { loop(step.get() < surfaceSteps && travelled.get() < end, march); });

        auto coverage = 1.f - smoothstep(0.3f, 1.3f, bestRatio.get() / pixelAngle);

        auto cell = threadPosition();
        write(target,
              cell.x,
              cell.y,
              float4(bestTravelled.get(), coverage, constant(0.f), 1.f));
    }

    EACP_SHADER(target,
                motion,
                balls,
                width,
                height,
                pixelSize,
                cameraDistance,
                cameraLift,
                sinYaw,
                cosYaw,
                sinPitch,
                cosPitch)
};

// The light of the body and its halo, over whatever is behind them: premultiplied, with
// how much of the pixel the body covers in w.
struct LiquidBodyKernel final : LiquidRaymarcher
{
    LiquidBodyKernel() { compile(); }

    void define() override
    {
        using namespace eacp::GPU;

        auto field = makeFieldFunction();
        auto surroundings = makeSurroundingsFunction();
        auto view = getView();

        auto cell = threadPosition();
        auto hit = var(load(hits, uint2(cell.x, cell.y), 0u));
        auto travelled = hit.get().x();
        auto coverage = hit.get().y();
        auto light = var(float3(constant(0.f), 0.f, 0.f));

        auto shade = [&]
        {
            light = getBody(
                field, surroundings, view.eye + view.ray * travelled, view.ray);
            light = light.get() * coverage;
        };

        auto addHalo = [&]
        {
            auto halo = getHalo(view.eye, view.ray, view.toPool);
            light = light.get() + halo * (1.f - coverage);
        };

        ifThen(coverage > 0.001f, shade);
        ifThen(coverage < 0.999f, addHalo);

        write(target, cell.x, cell.y, float4(light.get(), coverage));
    }

    eacp::GPU::Uniform<eacp::GPU::Texture2D> hits;

    EACP_SHADER(hits,
                target,
                motion,
                balls,
                width,
                height,
                pixelSize,
                cameraDistance,
                cameraLift,
                sinYaw,
                cosYaw,
                sinPitch,
                cosPitch)
};

// The whole picture: the body over the pool and the backdrop.
struct LiquidPictureKernel final : LiquidRaymarcher
{
    LiquidPictureKernel() { compile(); }

    void define() override
    {
        using namespace eacp::GPU;

        auto field = makeFieldFunction();
        auto surroundings = makeSurroundingsFunction();
        auto [eye, ray, toPool] = getView();

        auto cell = threadPosition();
        auto covering = var(load(body, uint2(cell.x, cell.y), 0u));
        auto coverage = covering.get().w();
        auto light = var(float3(constant(0.f), 0.f, 0.f));

        auto shadeBehind = [&, eye = eye, ray = ray, toPool = toPool]
        {
            light = getBackdrop(ray);
            ifThen(toPool < 60.f,
                   [&]
                   {
                       light = getPool(
                           field, surroundings, eye + ray * toPool, ray, toPool);
                   });
            light = light.get() * (1.f - coverage);
        };

        ifThen(coverage < 0.999f, shadeBehind);
        light = light.get() + covering.get().xyz();

        write(target, cell.x, cell.y, float4(clamp(light.get(), 0.f, 24.f), 1.f));
    }

    eacp::GPU::Uniform<eacp::GPU::Texture2D> body;

    EACP_SHADER(body,
                target,
                motion,
                balls,
                pool,
                width,
                height,
                pixelSize,
                cameraDistance,
                cameraLift,
                sinYaw,
                cosYaw,
                sinPitch,
                cosPitch)
};

} // namespace Visualizer

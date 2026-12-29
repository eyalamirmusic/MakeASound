#include "ParticlesScene.h"

#include "../SceneShaders.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace Visualizer
{
namespace
{
using namespace eacp::GPU;

constexpr auto numParticles = 90000;

// One particle in this many is a wide, faint puff of gas.
constexpr auto particlesPerPuff = 180u;

constexpr auto particleSettlingSteps = 90;
constexpr auto particleSettlingDelta = 1.f / 30.f;

constexpr auto galaxyArmWinding = 2.3f;
constexpr auto galaxyArmSpeed = 0.13f;
constexpr auto galaxyBound = 2.5f;

struct GalaxyParticle
{
    float position[3];

    // From 0 to 1; anything else is reborn by the next step.
    float age;

    float velocity[3];
    float glow;
};

struct GalaxyCorner
{
    float offset[2];
};

constexpr GalaxyCorner galaxyCorners[] = {
    {{-1.f, -1.f}},
    {{1.f, -1.f}},
    {{-1.f, 1.f}},
    {{-1.f, 1.f}},
    {{1.f, -1.f}},
    {{1.f, 1.f}},
};

// The random numbers of a particle, from 0 to 1. Kept for all its lives, but for the
// ones that take a salt of their own.
struct ParticleTraits
{
    explicit ParticleTraits(const UInt& indexToUse)
        : index(indexToUse)
    {
    }

    static UInt scramble(const UInt& seed)
    {
        auto state = seed * 747796405u + 2891336453u;
        auto word = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
        return (word >> 22u) ^ word;
    }

    static Float toUnit(const UInt& bits)
    {
        return toFloat(bits >> 8u) * (1.f / 16777216.f);
    }

    Float get(unsigned trait) const { return toUnit(scramble(index * 16u + trait)); }

    Float get(unsigned trait, const UInt& salt) const
    {
        return toUnit(scramble(scramble(index * 16u + trait) + salt));
    }

    Float getBand() const { return pow(get(0u), 0.8f); }

    Float getRadius() const
    {
        auto jitter = get(1u) + get(2u) - 1.f;
        return 0.09f + getBand() * 1.02f + jitter * (0.08f + getBand() * 0.10f);
    }

    Float getHeight() const
    {
        auto radius = getRadius();
        auto jitter = get(3u) + get(4u) + get(5u) - 1.5f;
        return jitter * (0.07f + exp(radius * radius * -9.f) * 0.20f)
               * select(isPuff(), 0.3f, 1.f);
    }

    // Spread all around the disc instead of along an arm.
    Bool isLoose() const { return get(10u) < 0.3f && !isPuff(); }

    Float getLifetime() const { return 9.f + get(6u) * 10.f; }

    Bool isPuff() const { return index % particlesPerPuff == 0u; }

    UInt index;
};

struct ParticlesKernel final : ComputeProgram
{
    explicit ParticlesKernel(int numBandsToUse)
        : numBands(numBandsToUse)
    {
        compile();
    }

    void define() override
    {
        auto index = threadId();
        auto traits = ParticleTraits {index};

        auto placed = particles.read4(index * 2u);
        auto moving = particles.read4(index * 2u + 1u);
        auto oldPosition = placed.xyz();
        auto oldVelocity = moving.xyz();
        auto oldAge = placed.w();

        auto spread = dot(oldPosition, oldPosition) + dot(oldVelocity, oldVelocity)
                      + moving.w() * moving.w();
        auto isAlive = oldAge >= 0.f && oldAge < 1.f && spread < 64.f;
        auto staggeredAge = select(oldAge >= 1.f && oldAge < 2.f, oldAge - 1.f, 0.f);

        auto birthplace = getBirthplace(traits);
        auto position = select(isAlive, oldPosition, birthplace);
        auto velocity =
            select(isAlive, oldVelocity, getOrbit(birthplace, getReach(birthplace)));
        auto age = select(isAlive, oldAge, staggeredAge);
        auto glow = select(isAlive, moving.w(), 0.f);

        auto level =
            clamp(sampleBands(levels, traits.getBand(), numBands), 0.f, 1.f);
        auto loudness = level * level;
        auto rate = select(loudness > glow, 14.f, 3.5f);
        auto nextGlow = mix(loudness, glow, exp(rate * -delta));

        auto wanted = getFlow(traits, position, nextGlow);
        auto nextVelocity = mix(wanted, velocity, exp(delta * -2.6f));
        auto nextPosition =
            clamp(position + nextVelocity * delta, -galaxyBound, galaxyBound);

        write(particles,
              index * 2u,
              float4(nextPosition, age + delta / traits.getLifetime()));
        write(particles, index * 2u + 1u, float4(nextVelocity, nextGlow));
    }

    static Float getReach(const Float3& position)
    {
        return max(length(float2(position.x(), position.z())), 0.04f);
    }

    static Float getArmAngle(const Float& radius, const Float& armPhase)
    {
        return armPhase - log(radius) * galaxyArmWinding;
    }

    Float3 getBirthplace(const ParticleTraits& traits)
    {
        auto salt = asUInt(time);
        auto radius = traits.getRadius();
        auto side = floor(traits.get(7u, salt) * 2.f) * 3.14159265f;
        auto jitter = traits.get(8u, salt) + traits.get(9u, salt) - 1.f;
        auto angle = getArmAngle(max(radius, 0.04f), armPhase) + side
                     + jitter * select(traits.isLoose(), 3.14159265f, 0.45f);

        return float3(cos(angle) * radius, traits.getHeight(), sin(angle) * radius);
    }

    static Float getTurnRate(const Float& reach) { return 0.27f / (reach + 0.28f); }

    static Float3 getOrbit(const Float3& position, const Float& reach)
    {
        auto rate = getTurnRate(reach);
        return float3(position.z() * -rate, 0.f, position.x() * rate);
    }

    Float3 getFlow(const ParticleTraits& traits,
                   const Float3& position,
                   const Float& glow)
    {
        auto reach = getReach(position);
        auto outward = float3(position.x() / reach, 0.f, position.z() / reach);
        auto along = float3(-outward.z(), 0.f, outward.x());

        // Twice the angle to the nearest arm, without an arc tangent.
        auto armAngle = getArmAngle(reach, armPhase) * 2.f;
        auto doubleSine = outward.x() * outward.z() * 2.f;
        auto doubleCosine = outward.x() * outward.x() - outward.z() * outward.z();
        auto fromArm = doubleSine * cos(armAngle) - doubleCosine * sin(armAngle);
        auto gathering = along * (fromArm * reach * -0.17f);

        auto low = energies[Energy::low];
        auto push = low * low * low * exp(reach * -2.2f) * 0.24f;
        auto home = (traits.getRadius() - reach) * 0.55f + push;
        auto height = traits.getHeight() * (1.f + glow * 1.5f);
        auto settling = float3(
            outward.x() * home, (height - position.y()) * 0.8f, outward.z() * home);

        return getOrbit(position, reach) + gathering + settling
               + getSwirl(traits, position) * (0.55f + glow * 0.55f);
    }

    struct Wave
    {
        float x, y, z, speed, amount;
    };

    // The gradient in xyz, the value in w.
    Float4 getPotential(const Float3& position, const std::array<Wave, 4>& waves)
    {
        auto waveAt = [&](const Wave& wave)
        {
            auto phase = position.x() * wave.x + position.y() * wave.y
                         + position.z() * wave.z + time * wave.speed;
            auto slope = cos(phase) * wave.amount;
            return float4(slope * wave.x,
                          slope * wave.y,
                          slope * wave.z,
                          sin(phase) * wave.amount);
        };

        return waveAt(waves[0]) + waveAt(waves[1]) + waveAt(waves[2])
               + waveAt(waves[3]);
    }

    // The cross product of two gradients has no divergence, so it stirs without
    // clumping; the pull towards both potentials' level sets draws the filaments.
    Float3 getSwirl(const ParticleTraits& traits, const Float3& position)
    {
        constexpr auto first =
            std::array<Wave, 4> {{{3.1f, 1.7f, -2.3f, 0.21f, 0.20f},
                                  {-2.2f, 2.9f, 4.4f, -0.17f, 0.20f},
                                  {7.3f, -3.8f, 2.1f, 0.33f, 0.14f},
                                  {-5.1f, 5.7f, -9.2f, 0.41f, 0.09f}}};
        constexpr auto second =
            std::array<Wave, 4> {{{-1.9f, 3.3f, 2.7f, -0.19f, 0.20f},
                                  {4.6f, 1.2f, -1.4f, 0.23f, 0.20f},
                                  {2.4f, 4.1f, 7.6f, -0.29f, 0.14f},
                                  {9.7f, -4.9f, -4.3f, 0.37f, 0.09f}}};

        auto a = getPotential(position, first);
        auto b = getPotential(position, second);
        auto fromSheet = a.w() - (traits.get(11u) - 0.5f) * 0.8f;
        auto fromLayer = b.w() - (traits.get(12u) - 0.5f) * 0.8f;

        return cross(a.xyz(), b.xyz()) * 0.06f
               - (a.xyz() * fromSheet + b.xyz() * fromLayer) * 0.18f;
    }

    int numBands;

    Uniform<OutputBuffer> particles;
    Uniform<InputBuffer> levels;
    Uniform<InputBuffer> energies;
    Uniform<Float> time;
    Uniform<Float> delta;
    Uniform<Float> armPhase;

    EACP_SHADER(particles, levels, energies, time, delta, armPhase)
};

struct ParticlesShader final : ShaderProgram
{
    static constexpr auto distance = 2.7f;
    static constexpr auto focalLength = 3.1f;
    static constexpr auto trailSeconds = 0.07f;

    ParticlesShader() { compile(); }

    void define() override
    {
        auto corner = vertexInput(&GalaxyCorner::offset);
        auto position = instanceInput(&GalaxyParticle::position, 1);
        auto age = instanceInput(&GalaxyParticle::age, 1);
        auto velocity = instanceInput(&GalaxyParticle::velocity, 1);
        auto glow = instanceInput(&GalaxyParticle::glow, 1);

        auto traits = ParticleTraits {instanceId()};
        auto isPuff = traits.isPuff();

        auto depth = getDepth(position);
        auto nearness = distance / depth;
        auto head = project(position);
        auto trail = head - project(position - velocity * trailSeconds);
        auto trailLength = length(trail);
        auto direction = select(trailLength > 0.01f,
                                trail / max(trailLength, 0.01f),
                                float2(constant(1.f), 0.f));

        auto star = pow(traits.get(13u), 45.f);
        auto starRadius = pointRadius * nearness * (0.8f + star * 1.5f);
        auto radius = select(isPuff, puffRadius * nearness, starRadius);
        auto stretch = select(isPuff, 0.f, min(trailLength * 0.5f, radius * 5.f));

        auto across = float2(-direction.y(), direction.x());
        auto offset = direction * (corner.x() * (radius + stretch) - stretch)
                      + across * (corner.y() * radius);
        auto pixel = head + offset;
        setPosition(float4(pixel.x() / halfWidth, pixel.y() / halfHeight, 0.f, 1.f));

        auto fade = smoothstep(0.f, 0.14f, age) * (1.f - smoothstep(0.8f, 1.f, age));
        auto band = traits.getBand();
        auto twinkle =
            sin(time * (5.f + traits.get(14u) * 9.f) + traits.get(15u) * 6.2832f);
        auto sparkle = smoothstep(0.55f, 1.f, band) * energies[Energy::high]
                       * max(twinkle, 0.f) * star * 5.f;

        auto starLight = (0.12f + glow * 1.1f) * (0.45f + star * 4.f) + sparkle;
        auto spread = radius / (radius + stretch);
        auto lift = position.y() * position.y();
        auto puffLight = (0.10f + glow) * puffBrightness * exp(lift * -30.f);
        auto light = select(isPuff, puffLight, starLight * spread * starBrightness)
                     * fade * clamp(nearness * nearness, 0.4f, 1.8f);

        auto colour = varying(getPaletteColour(band) * light);
        auto within = varying(corner);
        auto falloff = max(1.f - dot(within, within), 0.f);
        setFragment(float4(colour * falloff * falloff, 1.f));
    }

    // The camera looks down on the disc from in front of it.
    Float getDepth(const Float3& position)
    {
        return max(distance + position.z() * cos(tilt) - position.y() * sin(tilt),
                   0.4f);
    }

    // In pixels from the centre.
    Float2 project(const Float3& position)
    {
        auto scale = halfHeight * focalLength / getDepth(position);
        auto x = position.x() * widening * scale;
        auto y = (position.y() * cos(tilt) + position.z() * sin(tilt)) * scale;
        return float2(x * cos(roll) - y * sin(roll), x * sin(roll) + y * cos(roll));
    }

    Uniform<InputBuffer> energies;
    Uniform<Float> time;
    Uniform<Float> tilt;
    Uniform<Float> roll;
    Uniform<Float> widening;
    Uniform<Float> halfWidth;
    Uniform<Float> halfHeight;
    Uniform<Float> pointRadius;
    Uniform<Float> puffRadius;
    Uniform<Float> starBrightness;
    Uniform<Float> puffBrightness;

    EACP_SHADER(energies,
                time,
                tilt,
                roll,
                widening,
                halfWidth,
                halfHeight,
                pointRadius,
                puffRadius,
                starBrightness,
                puffBrightness)
};

// Ages from 1 to 2: the first step gives each particle a place, and a part of its life
// already behind it.
std::vector<GalaxyParticle> getUnbornParticles()
{
    constexpr auto goldenRatio = 0.6180339887;
    auto unborn = std::vector<GalaxyParticle>(numParticles);

    for (auto index = 0; index < numParticles; ++index)
    {
        auto turns = index * goldenRatio;
        auto age = static_cast<float>(1.0 + turns - std::floor(turns));
        unborn[static_cast<std::size_t>(index)].age = std::min(age, 1.9999f);
    }

    return unborn;
}

struct ParticlesScene final : Scene
{
    void prepare(Device& device,
                 const MakeASound::GPUSpectrumAnalyzer& analyzer,
                 const SceneTarget& target) override
    {
        auto unborn = getUnbornParticles();
        particles.emplace(device.makeBuffer(
            unborn.data(),
            static_cast<std::int64_t>(unborn.size() * sizeof(GalaxyParticle)),
            BufferUsage::Storage));

        kernel.emplace(analyzer.getOptions().numBands);
        kernel->particles = *particles;
        kernel->levels = analyzer.getLevels();
        kernel->energies = analyzer.getEnergies();
        kernel->prepare();

        shader.setVertices(galaxyCorners);
        shader.setInstanceBuffer(1, *particles, numParticles);
        shader.energies = analyzer.getEnergies();
        shader.prepare(target.getPipeline(BlendMode::Additive));
    }

    void compute(ComputePass& pass, const SceneFrame& frame) override
    {
        if (!isSettled)
        {
            for (auto left = particleSettlingSteps; left > 0; --left)
                step(pass,
                     frame.time - static_cast<float>(left) * particleSettlingDelta,
                     particleSettlingDelta);

            isSettled = true;
        }

        if (frame.delta > 0.f)
            step(pass, frame.time, frame.delta);
    }

    void step(ComputePass& pass, float time, float delta)
    {
        kernel->time = time;
        kernel->delta = delta;
        kernel->armPhase = std::fmod(time * galaxyArmSpeed, 6.2831853f);
        pass.dispatch(*kernel, numParticles);
        pass.barrier();
    }

    void draw(RenderPass& pass, const SceneFrame& frame) override
    {
        auto width = static_cast<float>(frame.width);
        auto height = static_cast<float>(frame.height);
        auto side = std::sqrt(width * height);

        auto idealRadius = side * 0.00125f;
        auto pointRadius = std::max(idealRadius, 1.1f);
        auto dimming = idealRadius / pointRadius;

        shader.time = frame.time;
        shader.tilt = 0.56f + 0.07f * std::sin(frame.time * 0.11f);
        shader.roll = -0.16f + 0.05f * std::sin(frame.time * 0.07f);
        shader.widening = std::pow(frame.getAspect() / 1.7f, 0.8f);
        shader.halfWidth = width * 0.5f;
        shader.halfHeight = height * 0.5f;
        shader.pointRadius = pointRadius;
        shader.puffRadius = side * 0.078f;
        shader.starBrightness = 1.0f * dimming * dimming;
        shader.puffBrightness = 0.038f;
        pass.drawInstanced(shader, numParticles);
    }

    std::optional<Buffer> particles;
    std::optional<ParticlesKernel> kernel;
    ParticlesShader shader;
    bool isSettled = false;
};
} // namespace

MakeASound::OwningPointer<Scene> createParticlesScene()
{
    return EA::makeOwned<ParticlesScene>();
}

} // namespace Visualizer

#pragma once

#include "../Audio/Buffer.h"

#include <cmath>

namespace MakeASound
{

// One-pole smoother that lands exactly on the target at the end of the ramp time.
class Smoother
{
public:
    void setSampleRate(double sampleRateToUse) noexcept
    {
        sampleRate = sampleRateToUse;
        updateRamp();
    }

    void setRampTime(float secondsToUse) noexcept
    {
        rampSeconds = secondsToUse;
        updateRamp();
    }

    void reset(float value) noexcept
    {
        current = value;
        target = value;
        stepsLeft = 0;
    }

    void setTarget(float value) noexcept
    {
        if (value == target)
            return;

        target = value;
        stepsLeft = rampSamples;
    }

    float getTarget() const noexcept { return target; }
    float getCurrent() const noexcept { return current; }
    bool isSmoothing() const noexcept { return current != target; }

    float next() noexcept
    {
        if (current == target)
            return current;

        auto delta = target - current;
        auto settled = std::abs(delta) <= settleTolerance * (1.f + std::abs(target));

        auto exactStep = static_cast<double>(coefficient) * delta;

        if (--stepsLeft <= 0 || settled)
            current = target;
        else
            current = static_cast<float>(current + exactStep);

        return current;
    }

    void fill(Channel output) noexcept
    {
        for (auto& sample: output)
            sample = next();
    }

    // Every channel gets the same gain at each sample.
    void applyGain(Buffer& buffer) noexcept
    {
        auto unaliased = *this;
        auto sample = 0;

        for (; unaliased.isSmoothing() && sample < buffer.getNumSamples(); ++sample)
        {
            auto gain = unaliased.next();

            for (auto channel = 0; channel < buffer.getNumChannels(); ++channel)
                buffer[channel][sample] *= gain;
        }

        *this = unaliased;
        buffer.getSubBuffer(sample).applyGain(current);
    }

private:
    void updateRamp() noexcept
    {
        auto samples = rampSeconds * sampleRate;
        rampSamples = samples > 0.0 ? static_cast<int>(std::lround(samples)) : 0;

        if (rampSamples == 0)
        {
            coefficient = 1.f;
            return;
        }

        auto perSample = std::log(arrivalLevel) / static_cast<float>(rampSamples);
        coefficient = 1.f - std::exp(perSample);
    }

    static constexpr float arrivalLevel = 1e-4f;
    static constexpr float settleTolerance = 1e-5f;

    double sampleRate = 44100.0;
    float rampSeconds = 0.f;

    int rampSamples = 0;
    int stepsLeft = 0;
    float coefficient = 1.f;
    float current = 0.f;
    float target = 0.f;
};

} // namespace MakeASound

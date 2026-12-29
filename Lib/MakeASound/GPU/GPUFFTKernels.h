#pragma once

#include <eacp/GPU/GPU.h>

namespace MakeASound::Detail
{

struct GPUComplex
{
    eacp::GPU::Float real;
    eacp::GPU::Float imaginary;
};

inline GPUComplex operator+(const GPUComplex& a, const GPUComplex& b)
{
    return {a.real + b.real, a.imaginary + b.imaginary};
}

inline GPUComplex operator-(const GPUComplex& a, const GPUComplex& b)
{
    return {a.real - b.real, a.imaginary - b.imaginary};
}

inline GPUComplex operator*(const GPUComplex& a, const GPUComplex& b)
{
    return {a.real * b.real - a.imaginary * b.imaginary,
            a.real * b.imaginary + a.imaginary * b.real};
}

inline GPUComplex timesMinusI(const GPUComplex& a)
{
    return {a.imaginary, -a.real};
}

class GPUFFTKernel : public eacp::GPU::ComputeProgram
{
protected:
    using UInt = eacp::GPU::UInt;
    using Input = eacp::GPU::Uniform<eacp::GPU::InputBuffer>;
    using Output = eacp::GPU::Uniform<eacp::GPU::OutputBuffer>;

    static GPUComplex
        readBin(const Input& real, const Input& imaginary, const UInt& index)
    {
        return {real[index], imaginary[index]};
    }

    static GPUComplex readSamplePair(const Input& signal, const UInt& index)
    {
        auto pair = signal.read2(index);
        return {pair.x(), pair.y()};
    }
};

class GPUFFTStageKernel : public GPUFFTKernel
{
public:
    Output outputReal;
    Output outputImaginary;

protected:
    void writeBin(const UInt& index, const GPUComplex& value)
    {
        write(outputReal, index, value.real);
        write(outputImaginary, index, value.imaginary);
    }

    template <typename Span>
    void writeRadix4Butterfly(const UInt& firstIndex,
                              const Span& span,
                              const GPUComplex& a,
                              const GPUComplex& b,
                              const GPUComplex& c,
                              const GPUComplex& d)
    {
        auto sumAC = a + c;
        auto differenceAC = a - c;
        auto sumBD = b + d;
        auto turnedDifferenceBD = timesMinusI(b - d);

        auto secondIndex = firstIndex + span;
        auto thirdIndex = secondIndex + span;
        auto fourthIndex = thirdIndex + span;

        writeBin(firstIndex, sumAC + sumBD);
        writeBin(secondIndex, differenceAC + turnedDifferenceBD);
        writeBin(thirdIndex, sumAC - sumBD);
        writeBin(fourthIndex, differenceAC - turnedDifferenceBD);
    }
};

// Dispatched over half the complex points.
struct GPUFFTFirstRadix2Kernel final : GPUFFTStageKernel
{
    GPUFFTFirstRadix2Kernel() { compile(); }

    void define() override
    {
        auto thread = threadId();
        auto a = readSamplePair(signal, thread);
        auto b = readSamplePair(signal, thread + numThreads);
        auto firstIndex = thread * 2u;

        writeBin(firstIndex, a + b);
        writeBin(firstIndex + 1u, a - b);
    }

    Input signal;
    eacp::GPU::Uniform<UInt> numThreads;

    EACP_SHADER(signal, outputReal, outputImaginary, numThreads)
};

// Dispatched over a quarter of the complex points.
struct GPUFFTFirstRadix4Kernel final : GPUFFTStageKernel
{
    GPUFFTFirstRadix4Kernel() { compile(); }

    void define() override
    {
        auto thread = threadId();
        auto input1 = thread + numThreads;
        auto input2 = input1 + numThreads;
        auto input3 = input2 + numThreads;

        writeRadix4Butterfly(thread * 4u,
                             1u,
                             readSamplePair(signal, thread),
                             readSamplePair(signal, input1),
                             readSamplePair(signal, input2),
                             readSamplePair(signal, input3));
    }

    Input signal;
    eacp::GPU::Uniform<UInt> numThreads;

    EACP_SHADER(signal, outputReal, outputImaginary, numThreads)
};

// Dispatched over a quarter of the complex points. span is the length of the
// transforms that the earlier stages finished.
struct GPUFFTRadix4Kernel final : GPUFFTStageKernel
{
    GPUFFTRadix4Kernel() { compile(); }

    void define() override
    {
        auto thread = threadId();
        auto bin = thread & (span - 1u);

        auto input1 = thread + numThreads;
        auto input2 = input1 + numThreads;
        auto input3 = input2 + numThreads;

        auto twiddle1 = bin + span;
        auto twiddle2 = twiddle1 + span;
        auto twiddle3 = twiddle2 + span;

        writeRadix4Butterfly((thread - bin) * 4u + bin,
                             span,
                             readBin(inputReal, inputImaginary, thread),
                             readTurned(input1, twiddle1),
                             readTurned(input2, twiddle2),
                             readTurned(input3, twiddle3));
    }

    GPUComplex readTurned(const UInt& inputIndex, const UInt& twiddleIndex) const
    {
        return readBin(inputReal, inputImaginary, inputIndex)
               * readBin(twiddlesReal, twiddlesImaginary, twiddleIndex);
    }

    Input inputReal;
    Input inputImaginary;
    Input twiddlesReal;
    Input twiddlesImaginary;
    eacp::GPU::Uniform<UInt> numThreads;
    eacp::GPU::Uniform<UInt> span;

    EACP_SHADER(inputReal,
                inputImaginary,
                twiddlesReal,
                twiddlesImaginary,
                outputReal,
                outputImaginary,
                numThreads,
                span)
};

// Turns the half-size complex transform into the real signal's bins. Dispatched over
// those bins.
struct GPUFFTRealBinsKernel final : GPUFFTStageKernel
{
    GPUFFTRealBinsKernel() { compile(); }

    void define() override
    {
        auto bin = threadId();
        auto wrap = numPoints - 1u;

        auto value = readBin(inputReal, inputImaginary, bin & wrap);
        auto mirrored = readBin(inputReal, inputImaginary, (numPoints - bin) & wrap);
        auto conjugate = GPUComplex {mirrored.real, -mirrored.imaginary};

        auto sum = value + conjugate;
        auto even = GPUComplex {sum.real * 0.5f, sum.imaginary * 0.5f};
        auto odd =
            (value - conjugate) * readBin(twiddlesReal, twiddlesImaginary, bin);
        auto result = even + odd;

        writeBin(bin, result);
        write(magnitudes,
              bin,
              sqrt(result.real * result.real + result.imaginary * result.imaginary));
    }

    Input inputReal;
    Input inputImaginary;
    Input twiddlesReal;
    Input twiddlesImaginary;
    Output magnitudes;
    eacp::GPU::Uniform<UInt> numPoints;

    EACP_SHADER(inputReal,
                inputImaginary,
                twiddlesReal,
                twiddlesImaginary,
                outputReal,
                outputImaginary,
                magnitudes,
                numPoints)
};

} // namespace MakeASound::Detail

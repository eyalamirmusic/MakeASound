#pragma once

namespace ConvolutionBench
{

// The width of the SIMD kernel chosen on this processor.
void printVectorWidth();

// One forward plus one inverse transform, and one spectrum multiply-accumulate.
void runBuildingBlocks();

} // namespace ConvolutionBench

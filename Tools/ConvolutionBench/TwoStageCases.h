#pragma once

namespace ConvolutionBench
{

// Convolver without latency, and TwoStageConvolver over a range of tail block sizes.
// False if any output is wrong.
bool runTwoStageCases();

} // namespace ConvolutionBench

#pragma once

namespace ConvolutionBench
{

// Convolver in both latency modes. False if any output is wrong.
bool runConvolutionCases();

// Convolver with partitions of one block and of three.
void runPartitionLengthCases();

} // namespace ConvolutionBench

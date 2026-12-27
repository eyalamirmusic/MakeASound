#pragma once

#include "../Common/Common.h"

namespace MakeASound::ASIO
{

// As the driver reports them, in frames, so not necessarily sane.
struct BufferSizes
{
    int minimum {};
    int maximum {};
    int preferred {};

    // The step between sizes; -1 doubles from the minimum.
    int granularity {};
};

// Ascending. A range with too many sizes to choose from is thinned; see README.md.
Vector<int> getSupportedBlockSizes(const BufferSizes& sizes);

// Any size the driver allows, thinned out or not, the larger of two as near. The
// preferred one for a request of 0; 0 when the driver allows none.
int getNearestBlockSize(const BufferSizes& sizes, int requested);

} // namespace MakeASound::ASIO

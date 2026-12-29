// The worker pool suite checks the bytes a fake worker writes, "\r\n" included,
// verbatim. In the CRT's default text mode Windows writes every "\n" as "\r\n",
// so "\r\n" would reach the pool as "\r\r\n". Before main() runs, put stdout in
// binary mode, so the fake's output is exactly what it prints on every platform.
// (Real workers keep text mode: the pool and the protocol decoders take "\r\n".)

#include <cstdio>
#include <fcntl.h>
#include <io.h>

namespace
{
struct BinaryStdout
{
    BinaryStdout() { _setmode(_fileno(stdout), _O_BINARY); }
};

const BinaryStdout binaryStdout;
} // namespace

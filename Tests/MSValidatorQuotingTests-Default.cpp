// MSValidator's POSIX quoting read back by a real shell: each argument quoted
// by quoteArgument comes out of /bin/sh as the argument it was.

#include <CommandLine.h>

#include <eacp/Core/Process/Process.h>

#include <NanoTest/NanoTest.h>

#include <string>

namespace MSValidatorQuotingTests
{
using namespace nano;
using namespace MakeASound;
using namespace MakeASound::MSValidator;

auto tShell = test("MSValidatorCommandLine/aShellReadsTheQuotedArgumentsBack") = []
{
    const auto arguments = Vector<std::string> {"plain",
                                                "with space",
                                                "",
                                                "It's",
                                                "\"double\"",
                                                "$HOME `x` \\ * ? ; & | < > ( ) ~ #",
                                                "vst3 validator",
                                                "a,b:c=d"};

    // printf repeats its format for every argument, so each lands on a line.
    auto script = std::string("printf '%s\\n'");

    for (const auto& argument: arguments)
        script += " " + quoteArgument(argument);

    auto options = eacp::Processes::ProcessOptions();
    options.executable = "/bin/sh";
    options.arguments = {"-c", script};

    const auto result = eacp::Processes::run(std::move(options));
    check(result.exitCode == 0, result.errorOutput);

    auto expected = std::string();

    for (const auto& argument: arguments)
        expected += argument + "\n";

    check(result.output == expected, script + "\n" + result.output);
};

} // namespace MSValidatorQuotingTests

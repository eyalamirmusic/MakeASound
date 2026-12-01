// MSValidator's window pieces that need eacp's UI but no window: the progress
// bar's value and caption.

#include <UI/ProgressBar.h>

#include <NanoTest/NanoTest.h>

#include <limits>

namespace MSValidatorUITests
{
using namespace nano;
using MakeASound::MSValidator::UI::ProgressBar;

namespace
{
auto tStarts = test("MSValidatorGui/progressBarStartsEmpty") = []
{
    auto bar = ProgressBar();
    check(bar.getValue() == 0.0);
    check(bar.getText().empty());
};

auto tClamps = test("MSValidatorGui/progressBarClampsItsValue") = []
{
    auto bar = ProgressBar("3 of 4");
    check(bar.getText() == "3 of 4");

    bar.setValue(0.75);
    check(bar.getValue() == 0.75);

    bar.setValue(1.5);
    check(bar.getValue() == 1.0);

    bar.setValue(-0.25);
    check(bar.getValue() == 0.0);

    bar.setValue(std::numeric_limits<double>::quiet_NaN());
    check(bar.getValue() == 0.0);

    bar.setValue(std::numeric_limits<double>::infinity());
    check(bar.getValue() == 1.0);
};
} // namespace
} // namespace MSValidatorUITests

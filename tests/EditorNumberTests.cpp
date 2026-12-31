#include "EditorNumber.h"
#include "FaultGuard.h"
#include <cassert>

int main() {
    using namespace alien::editorNumber;
    for (float original : {0.f, .1f, .33333334f, 1.5f, 1e-20f}) {
        float value{};
        assert(parse(formatPoint(original), value) && value == original);
    }
    double number{};
    assert(parse("-14.5", number) && number == -14.5);
    assert(parse("1.25e+1", number) && number == 12.5);
    for (auto input : {"", " 1", "1 ", "+1", "1,5", "1e", "nan", "inf", "1x", "1e999", "1e-999"})
        assert(!parse(input, number));
    int tick{};
    assert(parse("480", tick) && tick == 480);
    assert(!parse("480.5", tick));
}

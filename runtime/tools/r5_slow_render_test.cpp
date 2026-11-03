#include "platform/r5_slow_render.h"
#include <cassert>
#include <thread>

int main(int argc, char** argv) {
    using namespace r5_slow_render;
    assert(!enabled_value(nullptr));
    assert(!enabled_value(""));
    assert(!enabled_value("0"));
    assert(!enabled_value("true"));
    assert(!enabled_value("10"));
    assert(enabled_value("1"));
    (void)argc; (void)argv;
    assert(!requested());
    assert(!apply("synthetic render"));
}

#pragma once

#include "ports/IAbTestService.h"

namespace abtest {

    // Fills in what is measured from side.toolpath: the layers, lengths and
    // line width.
    void measure(ports::AbSide& side);

    // Matches the layers of the two toolpaths and compares them. Fills in
    // everything in the result that is not about one side only.
    void compare(ports::AbTestResult& result);

} // namespace abtest

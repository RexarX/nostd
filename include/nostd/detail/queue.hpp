#pragma once

#include <nostd/meta.hpp>

namespace nostd {

template <Is_Trivial_Value T>
struct Queue_Pop_Result {
    T value     = {};
    bool popped = false;
};

} // namespace nostd

#pragma once

namespace ou {

/// Returns false when memory runs out. Where there are no exceptions, the program ends then.
template <typename Body>
bool attempt(Body body) {
#if defined(__cpp_exceptions)
    try {
        body();
    } catch (...) {
        return false;
    }
#else
    body();
#endif
    return true;
}

}  // namespace ou

#pragma once

// CMake defines this for every target and propagates it through public headers.
// Standalone consumers must opt in explicitly; NDEBUG is not a feature switch.
#ifndef SR_DIAGNOSTICS
#define SR_DIAGNOSTICS 0
#endif

#if SR_DIAGNOSTICS
#define SR_DIAGNOSTIC(...) __VA_ARGS__
#else
// Arguments are discarded by the preprocessor, including their evaluation.
#define SR_DIAGNOSTIC(...)
#endif

#pragma once

// clang-cl on Win32 can record a captureless lambda's operator() in the
// coverage map while writing the counters under its __impl name. Avoid the
// generated static invoker for the affected lambdas in coverage builds.
// The lambda bodies remain capture-free.
#if defined(FBE_COVERAGE_DIAGNOSTIC)
#define FBE_COVERAGE_LAMBDA [&]
#else
#define FBE_COVERAGE_LAMBDA []
#endif

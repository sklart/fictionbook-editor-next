#pragma once

// For diagnostics only. A /include directive retains the tag even with
// /OPT:REF and after symbols have been stripped from a standalone binary.
#if defined(FBE_COVERAGE_DIAGNOSTIC) || defined(FBE_TRACY_DIAGNOSTIC)
#ifdef __cplusplus
extern "C" {
#endif
#if defined(FBE_COVERAGE_DIAGNOSTIC)
extern __declspec(selectany) const char FbeEngineeringBuildMarker[] = "FBE_COVERAGE_DIAGNOSTIC_BUILD";
#else
extern __declspec(selectany) const char FbeEngineeringBuildMarker[] = "FBE_TRACY_DIAGNOSTIC_BUILD";
#endif
#ifdef __cplusplus
}
#endif
#pragma comment(linker, "/include:_FbeEngineeringBuildMarker")
#endif

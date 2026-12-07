#pragma once

#include "ConversionRun.h"
#include "PluginCatalog.h"

namespace FbeConversion {

// The worker must initialize COM. The output path is inside the worker's
// staging directory. The caller publishes completed results separately.
JobResult ConvertFile(const PluginDescriptor& plugin, const Job& job, const std::wstring& profile);

}

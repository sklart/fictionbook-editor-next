#include <cstdlib>
#include <string>

extern "C" void __llvm_profile_set_filename(const char*);

#define FBE_STRINGIZE_IMPL(value) #value
#define FBE_STRINGIZE(value) FBE_STRINGIZE_IMPL(value)

namespace
{
    struct ConfigureCoverageProfile
    {
        ConfigureCoverageProfile() noexcept
        {
            std::size_t length = 0;
            if (::getenv_s(&length, nullptr, 0, "LLVM_PROFILE_FILE") != 0 || length < 2)
                return;

            try
            {
                std::string pattern(length, '\0');
                if (::getenv_s(&length, pattern.data(), pattern.size(), "LLVM_PROFILE_FILE") != 0 || length < 2)
                    return;
                pattern.resize(length - 1);
                const auto separator = pattern.find_last_of("/\\");
                pattern.insert(separator == std::string::npos ? 0 : separator + 1,
                    FBE_STRINGIZE(FBE_COVERAGE_MODULE) "-");
                __llvm_profile_set_filename(pattern.c_str());
            }
            catch (...)
            {
                // Leave the runtime's default profile pattern in place. The
                // report flags a profile whose owning module is unidentified.
            }
        }
    } configureCoverageProfile;
}

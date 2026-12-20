#include <chrono>
#include <cstdlib>
#include <thread>

#include <tracy/Tracy.hpp>

int main()
{
	static_assert(sizeof(size_t) == 4, "This probe exercises the Win32 Tracy protocol");
	const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
	while (!TracyIsConnected && std::chrono::steady_clock::now() < deadline)
		std::this_thread::sleep_for(std::chrono::milliseconds(25));
	if (!TracyIsConnected)
		return 1;
	{
		ZoneScopedN("FBE Tracy Win32 allocation");
		constexpr size_t allocationSize = 0x12345;
		void* allocation = std::malloc(allocationSize);
		if (!allocation)
			return 2;
		TracyAllocN(allocation, allocationSize, "FBE-Win32-memory");
		std::this_thread::sleep_for(std::chrono::milliseconds(100));
		TracyFreeN(allocation, "FBE-Win32-memory");
		std::free(allocation);
	}
	std::this_thread::sleep_for(std::chrono::milliseconds(300));
	return 0;
}

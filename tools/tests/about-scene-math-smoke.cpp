#include "AboutSceneMath.h"
#include "AboutFrost.h"
#include <cassert>
#include <chrono>
#include <cstdio>

int main()
{
	using namespace AboutScene;
	for (unsigned year : {2024u, 2025u, 2026u, 2027u})
	{
		// Season selection ignores the year, including leap-year Februaries.
		assert(ForDate(2, year % 4 == 0 ? 29 : 28) == Season::Classic);
		assert(ForDate(11, 30) == Season::Classic);
		assert(ForDate(12, 1) == Season::Winter);
		assert(ForDate(12, 19) == Season::Winter);
		assert(ForDate(12, 20) == Season::Holiday);
		assert(ForDate(12, 30) == Season::Holiday);
		assert(ForDate(12, 31) == Season::NewYear);
		assert(ForDate(1, 1) == Season::NewYear);
		assert(ForDate(1, 2) == Season::Holiday);
		assert(ForDate(1, 14) == Season::Holiday);
		assert(ForDate(1, 15) == Season::Classic);
	}

	for (float step : {0.01f, 1.0f/60, 1.0f/30, 0.02f, 0.1f})
	{
		float glow = 1.0f;
		double glowElapsed = 0;
		assert(AdvanceStaffGlow(glow, 0) == glow);
		while (glow > 0) { glow = AdvanceStaffGlow(glow, step); glowElapsed += step; }
		assert(glowElapsed >= StaffGlowSeconds && glowElapsed <= StaffGlowSeconds + step);
		StormCycle cycle;
		assert(cycle.Clean() && cycle.Start());
		assert(!cycle.Start() && cycle.Active() && !cycle.Frozen());
		cycle.Advance(0);
		assert(cycle.elapsed == 0 && cycle.Wind() == 0);
		while (cycle.elapsed <= FrostStartSeconds) cycle.Advance(step);
		assert(cycle.Frozen() && cycle.elapsed <= FrostStartSeconds + step);
		while (cycle.elapsed < 3.5) cycle.Advance(step);
		assert(cycle.Wind() > 0.99f && cycle.Frozen());
		while (cycle.Active()) cycle.Advance(step);
		assert(cycle.elapsed >= StormSeconds && cycle.elapsed <= StormSeconds + step);
		assert(cycle.Wind() == 0 && cycle.Frozen());
		while (!cycle.Clean()) cycle.Advance(step);
		assert(cycle.elapsed == FrostEndSeconds && !cycle.Frozen());
		assert(cycle.Start());
		cycle.Advance(8.5f);
		assert(cycle.Start() && cycle.elapsed == 0);
		cycle.Reset();
		assert(cycle.Clean());
	}
	StormCycle uneven;
	assert(uneven.Start());
	unsigned frame = 0;
	while (!uneven.Clean())
	{
		const float step = frame++ % 2 ? 0.013f : 0.035f;
		uneven.Advance(step);
		const double before = uneven.elapsed;
		uneven.Advance(0); uneven.Advance(0);
		assert(uneven.elapsed == before);
	}
	assert(uneven.elapsed == FrostEndSeconds);
	StormCycle held;
	held.Advance(0.1f, 5600);
	assert(held.Clean() && held.Start());
	held.Advance(6.0f, 5600);
	assert(held.elapsed == 5.6);
	held.Advance(2.0f, 5900);
	assert(held.elapsed == 5.9);
	held.Advance(2.0f, 6900);
	assert(held.elapsed == 6.9);
	held.Advance(2.0f, 7600);
	assert(held.elapsed == 7.6 && held.Frozen() && !held.Active());
	held.Advance(0.1f, 7600);
	assert(held.elapsed == 7.6);
	held.Advance(0.1f, 5600);
	assert(held.elapsed > 7.6);
	held.Advance(0.1f);
	assert(held.Frozen() && !held.Active());
	held.Advance(3.0f);
	assert(held.Clean());

	// The raster is the isolated frost layer, so coverage excludes all snow and scene pixels.
	double mean = 0;
	constexpr double reference[][3] = {{17.57, 64.64, 37.31}, {17.63, 62.45, 37.14}, {17.22, 58.91, 36.56}};
	unsigned referenceIndex = 0;
	for (std::uint32_t seed : {2412u, 234u, 98u})
	{
		FrostPattern pattern;
		const auto start = std::chrono::steady_clock::now();
		assert(pattern.Generate(seed));
		const auto milliseconds = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-start).count();
		pattern.Draw(0); assert(!pattern.Visible());
		pattern.Draw(0.6); assert(!pattern.Visible());
		pattern.Draw(2); const double growth = pattern.Coverage();
		pattern.Draw(5.5); const double peak = pattern.Coverage();
		assert(peak >= 55 && peak <= 72 && growth > 10 && growth < peak);
		assert(std::abs(peak-pattern.PeakCoverage()) < 0.1);
		const auto peakPixels = pattern.Pixels();
		assert(!pattern.Draw(5.5) && pattern.Pixels() == peakPixels);
		assert(!pattern.Draw(5.75) && pattern.Pixels() == peakPixels);
		assert(!pattern.Draw(6.5) && pattern.Pixels() == peakPixels);
		assert(!pattern.Draw(7) && pattern.Pixels() == peakPixels);
		assert(pattern.Draw(8.5)); const double thaw = pattern.Coverage();
		assert(thaw > 15 && thaw < peak);
		assert(std::abs(growth-reference[referenceIndex][0]) < 0.5);
		assert(std::abs(peak-reference[referenceIndex][1]) < 0.5);
		assert(std::abs(thaw-reference[referenceIndex][2]) < 0.5);
		++referenceIndex;
		const auto remaining = pattern.Pixels();
		pattern.ResumeVisible(); pattern.Draw(0); assert(pattern.Pixels() == remaining);
		pattern.Draw(5.5); assert(pattern.Pixels() == peakPixels);
		pattern.Draw(10); assert(!pattern.Visible() && pattern.Coverage() == 0);
		FrostPattern same;
		assert(same.Generate(seed)); same.Draw(5.5); assert(same.Pixels() == peakPixels);
		std::printf("seed %u: 2s %.2f%%, 5.5s %.2f%%, 8.5s %.2f%%, preparation %lld ms\n", seed, growth, peak, thaw, static_cast<long long>(milliseconds));
		mean += peak;
	}
	assert(mean/3 >= 60 && mean/3 <= 68);
	FrostPattern first, second, third;
	assert(first.Generate(2412, 800, 450) && second.Generate(234, 800, 450) && third.Generate(98, 800, 450));
	first.Draw(5.5); second.Draw(5.5); third.Draw(5.5);
	assert(first.Pixels() != second.Pixels() && first.Pixels() != third.Pixels() && second.Pixels() != third.Pixels());
	assert(FrostExtent(2412) >= 1.7 && FrostExtent(2412) <= 2.3 && FrostExtent(2412) != FrostExtent(234));
	double minRandomCoverage = 100, maxRandomCoverage = 0;
	for (std::uint32_t seed : {17u, 24u, 521u})
	{
		double spread = FrostExtent(seed);
		FrostPattern varied;
		assert(varied.GenerateVariable(seed, 1600, 900, spread));
		assert(varied.PeakCoverage() >= 55 && varied.PeakCoverage() <= 80);
		minRandomCoverage = (std::min)(minRandomCoverage, varied.PeakCoverage());
		maxRandomCoverage = (std::max)(maxRandomCoverage, varied.PeakCoverage());
		std::printf("random seed %u: extent %.3f, coverage %.2f%%\n", seed, spread, varied.PeakCoverage());
	}

	assert(maxRandomCoverage-minRandomCoverage > 5);
	// The failing ordinary seeds use the same calibration path as production.
	// Simulate when a result becomes available independently of machine speed.
	for (std::uint32_t seed : {43u, 54u})
	{
		double spread = FrostExtent(seed);
		FrostPattern pattern;
		const auto start = std::chrono::steady_clock::now();
		assert(pattern.GenerateVariable(seed, 1200, 900, spread));
		const auto prep = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-start).count();
		assert(pattern.FullGenerations() == 1 && pattern.PeakCoverage() >= 55 && pattern.PeakCoverage() <= 80);
		for (double ready : {0.4, 1.5, 3.0})
			for (unsigned fps : {30u, 60u})
			{
				double firstVisibleCoverage = -1, maxIncrease = 0, earlyIncrease = 0, previous = 0;
				unsigned firstFrames = 0;
				for (double time = ready; time < FrostFullSeconds; time += 1.0/fps)
				{
					pattern.Draw(FrostGrowthTime(time, ready));
					const double coverage = pattern.Coverage();
					const double increase = (std::max)(0.0, coverage-previous);
					if (pattern.Visible() && firstVisibleCoverage < 0) firstVisibleCoverage = coverage;
					if (firstVisibleCoverage >= 0 && firstFrames++ < 3) earlyIncrease = (std::max)(earlyIncrease, increase);
					maxIncrease = (std::max)(maxIncrease, increase);
					previous = coverage;
				}
				pattern.Draw(FrostFullSeconds);
				maxIncrease = (std::max)(maxIncrease, pattern.Coverage()-previous);
				assert(firstVisibleCoverage >= 0 && firstVisibleCoverage <= 1 && earlyIncrease <= 1.5 && maxIncrease < 5);
				assert(pattern.Coverage() == pattern.PeakCoverage());
				std::printf("seed %u ready %.1fs %u fps: first %.2f%%, max increase %.2f pp, peak %.2f%%, prep %lld ms, estimate %u ms, full %u\n",
					seed, ready, fps, firstVisibleCoverage, maxIncrease, pattern.PeakCoverage(), static_cast<long long>(prep),
					pattern.EstimationMilliseconds(), pattern.FullGenerations());
			}
	}
	for (int target : {1200, 1224, 1600, 1200})
	{
		const auto quad = FrostCoverQuad(target, 900, 1200, 900);
		assert(quad.left <= 0 && quad.bottom <= 0 && quad.right >= target && quad.top >= 900);
		assert(std::abs((quad.right-quad.left)/(quad.top-quad.bottom)-1200.0/900) < 0.00001);
	}
	const auto portrait = FrostCoverQuad(500, 900, 1200, 900);
	assert(portrait.left <= 0 && portrait.bottom <= 0 && portrait.right >= 500 && portrait.top >= 900);

	FrostPattern resized; assert(resized.Generate(2412, 520, 800)); resized.Draw(5.5); assert(resized.Visible());
	std::atomic_bool cancelled{true}; FrostPattern aborted; assert(!aborted.Generate(2412, 800, 450, 1.8, &cancelled));

	const float light[] = {2, 8, -3, 1};
	const float plane[] = {0, 1, 2, 2.3f};
	const float point[] = {4, 5, 6, 1};
	float matrix[16]{}, projected[4]{};
	ShadowMatrix(matrix, light, plane);
	for (int row = 0; row < 4; ++row)
		for (int column = 0; column < 4; ++column)
			projected[row] += matrix[column*4 + row]*point[column];
	assert(std::abs(plane[1]*projected[1] + plane[2]*projected[2] +
		plane[3]*projected[3]) < 0.0001f);
	assert(std::abs(matrix[0] - 4.3f) < 0.00001f);

	assert(FrameSeconds(-0.2) == 0 && FrameSeconds(3) == 0.1f);
	assert(FrameSeconds(0.02) == 0.02f);
	assert(Opacity(0.98f, true, 0.2f) == 1);
	assert(Opacity(0.02f, false, 0.2f) == 0);
	assert(ClassicDepth(-8, 200) == -4.5f && ClassicDepth(-8, -200) == -35);
	assert(WinterDistance(8, 20) == 3.8f && WinterDistance(8, -20) == 16);
	assert(WinterPitch(-100) == 9 && WinterPitch(160) == 78);

	constexpr float radians = 0.01745329252f;
	for (float pitch : {9.0f, 25.0f, 78.0f})
	{
		const float rise = std::sin(pitch*radians), run = std::cos(pitch*radians);
		for (float targetY : {0.35f, 1.04f, 2.2f})
		{
			const float safe = ClearOrbitDistance(3.8f, targetY, rise, run, 4.9f, 3.29f);
			assert(safe >= 3.8f);
			assert(safe*run >= 4.9f - 0.00001f || targetY + safe*rise >= 3.29f - 0.00001f);
			assert(ClearOrbitDistance(8.3f, targetY, rise, run, 4.9f, 3.29f) == 8.3f);
		}
	}

	for (float sign : {-1.0f, 1.0f})
	{
		float angle = 0, speed = sign*0.1f;
		AdvanceRotation(angle, speed, 2.5f, 0.1f);
		assert(speed == 0 && std::abs(angle - sign*0.002f) < 0.00001f);
		const float stopped = angle;
		AdvanceRotation(angle, speed, 2.5f, 0.1f);
		assert(angle == stopped);

		float angle20 = 0, speed20 = sign*25.0f;
		float angle50 = 0, speed50 = sign*25.0f;
		for (int step = 0; step < 20; ++step) AdvanceRotation(angle20, speed20, 2.5f, 0.05f);
		for (int step = 0; step < 50; ++step) AdvanceRotation(angle50, speed50, 2.5f, 0.02f);
		assert(std::abs(angle20-angle50) < 0.0001f);
		assert(std::abs(speed20-speed50) < 0.0001f);
	}
}

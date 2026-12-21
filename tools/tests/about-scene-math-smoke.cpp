#include "AboutSceneMath.h"
#include "AboutFrost.h"
#include <cassert>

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

	for (float step : {0.01f, 1.0f/60, 0.02f, 0.1f})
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
	FrostPattern pattern, same, other, third;
	pattern.Generate(123); same.Generate(123); other.Generate(456); third.Generate(789);
	assert(!pattern.Strokes().empty() && pattern.Strokes().size() == same.Strokes().size());
	const auto& first = pattern.Strokes().front();
	const auto& second = other.Strokes().front();
	const auto& last = third.Strokes().front();
	assert(first.x1 != second.x1 && first.x1 != last.x1 && second.x1 != last.x1);
	assert(first.y1 != second.y1 && first.y1 != last.y1 && second.y1 != last.y1);
	for (const auto* variant : {&pattern, &other, &third})
		for (const auto& stroke : variant->Strokes())
			assert(stroke.Visibility(FrostStartSeconds) == 0 && stroke.Visibility(FrostFullSeconds) == 1);
	for (size_t i = 0; i < pattern.Strokes().size(); ++i)
	{
		const auto& a = pattern.Strokes()[i];
		const auto& b = same.Strokes()[i];
		assert(a.x0 == b.x0 && a.y0 == b.y0 && a.x1 == b.x1 && a.y1 == b.y1 && a.birth == b.birth && a.melt == b.melt);
		assert(a.Visibility(0) == 0 && a.Visibility(FrostFullSeconds) == 1 && a.Visibility(FrostEndSeconds) == 0);
	}
	pattern.Resume(8.5);
	for (size_t i = 0; i < pattern.Strokes().size(); ++i)
	{
		const auto& a = pattern.Strokes()[i];
		const auto& b = same.Strokes()[i];
		assert(a.x0 == b.x0 && a.y0 == b.y0 && a.x1 == b.x1 && a.y1 == b.y1);
		assert(a.Visibility(0) == b.Visibility(8.5));
		assert(a.Visibility(FrostFullSeconds) == 1);
	}
	pattern.Clear();
	assert(pattern.Strokes().empty());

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

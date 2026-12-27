#pragma once

#include <algorithm>
#include <cmath>

namespace AboutScene
{
	enum class Season { Classic, Winter, Holiday, NewYear };

	constexpr Season ForDate(unsigned month, unsigned day)
	{
		if ((month == 12 && day == 31) || (month == 1 && day == 1))
			return Season::NewYear;
		if (month == 12 && day >= 1 && day <= 19)
			return Season::Winter;
		if ((month == 12 && day >= 20 && day <= 30) ||
			(month == 1 && day >= 2 && day <= 14))
			return Season::Holiday;
		return Season::Classic;
	}

	inline void ShadowMatrix(float (&matrix)[16], const float (&light)[4],
		const float (&plane)[4])
	{
		const float dot = plane[0]*light[0] + plane[1]*light[1] +
			plane[2]*light[2] + plane[3]*light[3];
		for (int column = 0; column < 4; ++column)
			for (int row = 0; row < 4; ++row)
				matrix[column*4 + row] = (column == row ? dot : 0.0f) -
					light[row]*plane[column];
	}

	inline float FrameSeconds(double elapsed)
	{
		return static_cast<float>(std::clamp(elapsed, 0.0, 0.1));
	}

	constexpr float StaffGlowSeconds = 1.0f / 0.36f;
	constexpr float FrostStartSeconds = 0.6f;
	constexpr float FrostFullSeconds = 5.5f;
	constexpr float StormSeconds = 7.0f;
	constexpr float FrostEndSeconds = 10.0f;

	inline float SmoothProgress(float value)
	{
		const float t = std::clamp(value, 0.0f, 1.0f);
		return t*t*(3.0f - 2.0f*t);
	}

	inline float AdvanceStaffGlow(float glow, float seconds)
	{
		return (std::max)(0.0f, glow - (std::max)(0.0f, seconds)/StaffGlowSeconds);
	}

	struct StormCycle
	{
		double elapsed = FrostEndSeconds;
		bool Active() const { return elapsed < StormSeconds; }
		bool Frozen() const { return elapsed > FrostStartSeconds && elapsed < FrostEndSeconds; }
		bool Clean() const { return elapsed >= FrostEndSeconds; }
		bool Start()
		{
			if (Active()) return false;
			elapsed = 0;
			return true;
		}
		void Reset() { elapsed = FrostEndSeconds; }
		void Advance(float seconds, unsigned testLimitMilliseconds = 0)
		{
			const double previous = elapsed;
			elapsed = (std::min)(static_cast<double>(FrostEndSeconds), elapsed + (std::max)(0.0f, seconds));
			if (testLimitMilliseconds != 0) {
				const double limit = testLimitMilliseconds / 1000.0;
				if (limit >= FrostFullSeconds && limit < FrostEndSeconds && previous <= limit)
					elapsed = (std::min)(elapsed, limit);
			}
		}
		float Wind() const
		{
			return Active() ? static_cast<float>(std::sin(elapsed*3.14159265358979323846/StormSeconds)) : 0.0f;
		}
	};

	inline float Opacity(float alpha, bool visible, float seconds)
	{
		return std::clamp(alpha + (visible ? 2.0f : -2.0f)*seconds, 0.0f, 1.0f);
	}

	inline float ClassicDepth(float depth, float wheelSteps)
	{
		return std::clamp(depth + 0.5f*wheelSteps, -35.0f, -4.5f);
	}

	inline float WinterDistance(float distance, float wheelSteps)
	{
		return std::clamp(distance*std::exp(-0.15f*wheelSteps), 3.8f, 16.0f);
	}

	inline float WinterPitch(float pitch)
	{
		return std::clamp(pitch, 9.0f, 78.0f);
	}

	// An orbit is clear when it goes outside the cylinder or above its top.
	// Using its far horizontal extent keeps the limit independent of azimuth.
	inline float ClearOrbitDistance(float distance, float targetY, float rise, float run,
		float horizontalReach, float obstacleTop)
	{
		return (std::max)(distance, (std::min)(horizontalReach/run, (obstacleTop - targetY)/rise));
	}

	inline void AdvanceRotation(float& angle, float& speed, float damping, float seconds)
	{
		const float magnitude = std::abs(speed);
		const bool stopping = damping > 0.0f && seconds >= magnitude/damping;
		const float activeSeconds = stopping ? magnitude/damping : seconds;
		const float remaining = stopping ? 0.0f : magnitude - damping*activeSeconds;
		angle = std::fmod(angle + std::copysign((magnitude + remaining)*0.5f*activeSeconds, speed), 360.0f);
		speed = remaining == 0.0f ? 0.0f : std::copysign(remaining, speed);
	}
}

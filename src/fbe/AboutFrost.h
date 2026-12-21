#pragma once

#include "AboutSceneMath.h"
#include <cstdint>
#include <vector>

namespace AboutScene
{
	// Geometry is anchored along the viewport edge, with distances measured
	// in fractions of the short side. No viewport or frame rate enters the seed.
	struct FrostStroke
	{
		float anchorX, anchorY, x0, y0, x1, y1;
		float width, opacity, birth, melt, residual = 0;
		bool detail;

		float Visibility(double elapsed) const
		{
			if (elapsed < FrostFullSeconds)
				return residual + (1-residual)*SmoothProgress(static_cast<float>((elapsed-birth)/0.38));
			if (elapsed < StormSeconds) return 1;
			const float finish = (std::min)(FrostEndSeconds, melt + (detail ? 0.8f : 1.25f));
			return 1-SmoothProgress(static_cast<float>((elapsed-melt)/(finish-melt)));
		}
	};

	class FrostPattern
	{
	public:
		const std::vector<FrostStroke>& Strokes() const { return strokes; }
		void Clear() { strokes.clear(); }
		bool Visible(double elapsed) const
		{
			return std::any_of(strokes.begin(), strokes.end(), [elapsed](const FrostStroke& stroke) {
				return stroke.Visibility(elapsed) > 0;
			});
		}
		void Resume(double elapsed)
		{
			for (auto& stroke : strokes) stroke.residual = stroke.Visibility(elapsed);
		}

		void Generate(std::uint32_t seed)
		{
			Clear();
			strokes.reserve(18400);
			// xorshift32 gives the same geometry on both native architectures.
			std::uint32_t state = seed ? seed : 0x9e3779b9u;
			const auto random = [&state]() {
				state ^= state << 13; state ^= state >> 17; state ^= state << 5;
				return static_cast<float>(state >> 8) / 16777216.0f;
			};
			constexpr float pi = 3.14159265358979323846f;
			for (unsigned side = 0; side < 4; ++side)
			{
				const float normal = static_cast<float>(side)*pi/2;
				const bool vertical = side % 2 == 0;
				constexpr float anchors[] = {0.0f, 0.035f, 0.08f, 0.15f, 0.24f, 0.36f, 0.48f,
					0.60f, 0.72f, 0.85f, 0.92f, 0.965f, 1.0f};
				for (unsigned branch = 0; branch < sizeof(anchors)/sizeof(anchors[0]); ++branch)
				{
					const bool corner = branch < 4 || branch > 8;
					const float along = std::clamp(anchors[branch] + (random()-0.5f)*0.07f, 0.01f, 0.99f);
					const float ax = vertical ? (side == 0 ? 0.0f : 1.0f) : along;
					const float ay = vertical ? along : (side == 1 ? 0.0f : 1.0f);
					const float length = (corner ? 0.25f : 0.16f)*(0.85f+0.30f*random());
					const float turn = ((side == 0 || side == 3) == (along < 0.5f)) ? 1.0f : -1.0f;
					const float angle = normal + turn*(0.28f+0.72f*random()) + (random()-0.5f)*0.42f;
					const float bend = (random()-0.5f)*2.10f;
					const float delay = FrostStartSeconds + random()*1.25f;
					const float duration = 2.1f + random()*0.65f;
					const unsigned steps = 18u + static_cast<unsigned>(random()*8);
					float x = 0, y = 0;
					for (unsigned step = 0; step < steps; ++step)
					{
						const float t = static_cast<float>(step)/static_cast<float>(steps);
						const float direction = angle+bend*t;
						const float nx = x + length/static_cast<float>(steps)*std::cos(direction);
						const float ny = y + length/static_cast<float>(steps)*std::sin(direction);
						const float birth = delay + duration*t;
						const float melt = StormSeconds + (1-t)*1.4f + (corner ? 0.55f : 0.10f) + random()*0.3f;
						if (corner && step < steps/2)
							strokes.push_back({ax, ay, x, y, nx, ny, 0.012f*(1-t), 0.16f, birth, melt, 0, true});
						strokes.push_back({ax, ay, x, y, nx, ny, 0.0036f*(1-0.7f*t), 0.73f, birth, melt, 0, false});
						for (float sign : {-1.0f, 1.0f})
						{
							const float reach = length*(0.13f+0.16f*std::sin(pi*t))*(0.7f+0.6f*random())*(1-0.68f*t);
							const float needle = direction + sign*(0.62f+0.6f*random());
							const float tx = x+reach*std::cos(needle), ty = y+reach*std::sin(needle);
							const float appear = birth+0.18f+0.17f*random();
							strokes.push_back({ax, ay, x, y, tx, ty, 0.0021f*(1-0.6f*t), 0.59f, appear, (std::max)(StormSeconds, melt-0.28f), 0, false});
							for (unsigned barb = 1; barb <= 4; ++barb)
							{
								const float u = static_cast<float>(barb)/5;
								const float bx = x+(tx-x)*u, by = y+(ty-y)*u;
								const float barbLength = reach*(1-u)*(0.18f+0.20f*random());
								const float a = needle-sign*(0.55f+random()*0.65f);
								strokes.push_back({ax, ay, bx, by, bx+barbLength*std::cos(a), by+barbLength*std::sin(a),
									0.0010f, 0.38f+0.24f*random(), appear+0.22f*u, (std::max)(StormSeconds, melt-0.55f), 0, true});
							}
						}
						// Faint grains around the base and thin crystalline ridges.
						if (corner && step < steps/2)
						{
							for (unsigned grain = 0; grain < 3; ++grain)
							{
								const float gx = x+(random()-0.5f)*0.035f, gy = y+(random()-0.5f)*0.035f;
								strokes.push_back({ax, ay, gx, gy, gx+0.002f, gy+0.003f, 0.0025f,
									0.18f+0.22f*random(), birth, melt+0.25f, 0, true});
							}
						}
						x = nx; y = ny;
					}
				}
			}
		}
	private:
		std::vector<FrostStroke> strokes;
	};
}

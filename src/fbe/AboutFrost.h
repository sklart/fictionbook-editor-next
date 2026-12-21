#pragma once

#include "AboutSceneMath.h"
#include <cstdint>
#include <utility>
#include <vector>

namespace AboutScene
{
	// Geometry is anchored on the viewport, with distances measured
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
			strokes.reserve(64000);
			// xorshift32 gives the same geometry on both native architectures.
			std::uint32_t state = seed ? seed : 0x9e3779b9u;
			const auto random = [&state]() {
				state ^= state << 13; state ^= state >> 17; state ^= state << 5;
				return static_cast<float>(state >> 8) / 16777216.0f;
			};
			constexpr float pi = 3.14159265358979323846f;
			// The outer fans grow first; smaller feather colonies crystallize between
			// them across the glass. Their anchor positions are independent of aspect.
			const auto feather = [&](float ax, float ay, float length, float angle, float delay, float retention)
			{
				const float bend = (random() < 0.5f ? -1.0f : 1.0f)*(0.35f+0.82f*random());
				const float duration = (std::min)(1.65f + random()*0.85f, FrostFullSeconds-delay-0.95f);
				const unsigned steps = 24u + static_cast<unsigned>(random()*8);
				float x = 0, y = 0;
				for (unsigned step = 0; step < steps; ++step)
				{
					const float t = static_cast<float>(step)/static_cast<float>(steps);
					const float direction = angle+bend*t;
					const float nx = x + length/static_cast<float>(steps)*std::cos(direction);
					const float ny = y + length/static_cast<float>(steps)*std::sin(direction);
					const float birth = delay + duration*t;
					const float melt = StormSeconds + retention*(1.15f+(1-t)*0.85f) + random()*0.22f;
					// A broad translucent base links the needles into a frosted plume.
					strokes.push_back({ax, ay, x, y, nx, ny, 0.025f*(1-0.75f*t), 0.18f, birth, melt, 0, false});
					strokes.push_back({ax, ay, x, y, nx, ny, 0.0030f*(1-0.7f*t), 0.63f, birth, melt, 0, false});
					for (float sign : {-1.0f, 1.0f})
					{
						const float reach = length*(0.14f+0.18f*std::sin(pi*t))*(0.8f+0.4f*random())*(1-0.70f*t);
						const float needle = direction + sign*(0.43f+0.43f*random());
						// A shallow quadratic arc rounds each feather needle. The ridge
						// grows in successive pieces while the fine barbs follow its curve.
						const float sweep = sign*(0.20f+0.25f*random());
						const float cx = x+reach*0.53f*std::cos(needle), cy = y+reach*0.53f*std::sin(needle);
						const float tx = x+reach*std::cos(needle+sweep), ty = y+reach*std::sin(needle+sweep);
						const auto needlePoint = [&](float u) {
							const float v = 1-u;
							return std::pair<float, float>{v*v*x+2*v*u*cx+u*u*tx, v*v*y+2*v*u*cy+u*u*ty};
						};
						const float appear = birth+0.18f+0.17f*random();
						const float needleMelt = (std::max)(StormSeconds, melt-0.28f);
						strokes.push_back({ax, ay, x, y, tx, ty, 0.0090f*(1-0.6f*t), 0.15f, appear, needleMelt, 0, false});
						auto previous = needlePoint(0);
						for (unsigned part = 1; part <= 3; ++part)
						{
							const float u = static_cast<float>(part)/3;
							const auto next = needlePoint(u);
							strokes.push_back({ax, ay, previous.first, previous.second, next.first, next.second,
								0.0020f*(1-0.6f*t)*(1-0.40f*u), 0.50f, appear+0.12f*(u-1.0f/3), needleMelt, 0, false});
							previous = next;
						}
						for (unsigned barb = 1; barb <= 4; ++barb)
						{
							const float u = static_cast<float>(barb)/5;
							const auto point = needlePoint(u);
							const float bx = point.first, by = point.second;
							const float barbLength = reach*(1-u)*(0.22f+0.24f*random());
							const float tangent = std::atan2((1-u)*(cy-y)+u*(ty-cy), (1-u)*(cx-x)+u*(tx-cx));
							const float a = tangent-sign*(0.55f+random()*0.65f);
							strokes.push_back({ax, ay, bx, by, bx+barbLength*std::cos(a), by+barbLength*std::sin(a),
								0.0009f, 0.26f+0.21f*random(), appear+0.22f*u, (std::max)(StormSeconds, melt-0.55f), 0, true});
						}
					}
					// Grains fill the spaces between the feather ridges.
					for (unsigned grain = 0; grain < 2; ++grain)
					{
						const float gx = x+(random()-0.5f)*0.065f, gy = y+(random()-0.5f)*0.065f;
						strokes.push_back({ax, ay, gx, gy, gx+0.002f, gy+0.003f, 0.0022f,
							0.13f+0.20f*random(), birth, (std::min)(FrostEndSeconds-0.10f, melt+0.18f), 0, true});
					}
					x = nx; y = ny;
				}
			};
			for (unsigned side = 0; side < 4; ++side)
			{
				const float normal = static_cast<float>(side)*pi/2;
				const bool vertical = side % 2 == 0;
				constexpr float anchors[] = {0.0f, 0.045f, 0.15f, 0.29f, 0.46f, 0.63f, 0.79f, 0.92f, 1.0f};
				for (unsigned branch = 0; branch < sizeof(anchors)/sizeof(anchors[0]); ++branch)
				{
					const bool corner = branch < 2 || branch > 6;
					const float along = std::clamp(anchors[branch] + (random()-0.5f)*0.07f, 0.01f, 0.99f);
					const float ax = vertical ? (side == 0 ? 0.0f : 1.0f) : along;
					const float ay = vertical ? along : (side == 1 ? 0.0f : 1.0f);
					const float length = (corner ? 0.36f : 0.29f)*(0.85f+0.30f*random());
					const float turn = ((side == 0 || side == 3) == (along < 0.5f)) ? 1.0f : -1.0f;
					const float angle = normal + turn*(0.15f+0.48f*random()) + (random()-0.5f)*0.42f;
					feather(ax, ay, length, angle, FrostStartSeconds+random()*0.95f, corner ? 1.0f : 0.85f);
				}
			}
			constexpr unsigned colonies = 8;
			for (unsigned row = 0; row < colonies; ++row)
			{
				for (unsigned column = 0; column < colonies; ++column)
				{
					const float ax = (static_cast<float>(column)+0.5f+(random()-0.5f)*0.7f)/colonies;
					const float ay = (static_cast<float>(row)+0.5f+(random()-0.5f)*0.7f)/colonies;
					const float proximity = 1-2*(std::min)({ax, ay, 1-ax, 1-ay});
					const float length = 0.205f*(0.85f+0.30f*random());
					const float angle = pi*(0.22f+0.85f*ay+0.52f*std::sin((ax+ay)*pi)) + (random()-0.5f)*0.75f;
					// Center colonies appear later and melt first, opening the view outwards.
					feather(ax, ay, length, angle, 1.35f+(1-proximity)*0.65f+random()*0.30f, proximity*0.68f);
				}
			}
			// Fine granular ice covers the gaps without crossing the delicate feathers.
			// Its faint opacity and independent melt times resemble diffuse frozen glass.
			constexpr unsigned grainCells = 18;
			for (unsigned row = 0; row < grainCells; ++row)
				for (unsigned column = 0; column < grainCells; ++column)
					for (unsigned grain = 0; grain < 7; ++grain)
					{
						const float ax = (static_cast<float>(column)+random())/grainCells;
						const float ay = (static_cast<float>(row)+random())/grainCells;
						const float proximity = 1-2*(std::min)({ax, ay, 1-ax, 1-ay});
						const float radius = 0.0025f+0.0030f*random();
						const float angle = 2*pi*random();
						strokes.push_back({ax, ay, 0, 0, radius*std::cos(angle), radius*std::sin(angle),
							0.0015f+0.0030f*random(), 0.10f+0.16f*random(),
							1.1f+(1-proximity)*1.8f+random(), StormSeconds+proximity*1.6f+random()*0.22f, 0, false});
					}
		}
	private:
		std::vector<FrostStroke> strokes;
	};
}

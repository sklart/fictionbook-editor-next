#pragma once

/*
SPDX-License-Identifier: MIT
Copyright (c) 2026 FrostFern contributors

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
*/

#include "AboutSceneMath.h"
#include <atomic>
#include <chrono>
#include <cstdint>
#include <vector>

namespace AboutScene
{
	constexpr int FrostReferenceWidth = 1600;
	constexpr int FrostReferenceHeight = 900;
	constexpr double FrostReferenceExtent = 1.8;

	inline double FrostClamp(double value) { return std::clamp(value, 0.0, 1.0); }

	constexpr double FrostLatestReady = 3.5;

	// A delayed first map begins at the original start of growth, not partway
	// through an already grown frame. Only growth is compressed; wind and thaw
	// remain on the scene clock. Resizing keeps this same time mapping.
	inline double FrostGrowthTime(double elapsed, double ready)
	{
		if (ready <= FrostStartSeconds || elapsed >= FrostFullSeconds) return elapsed;
		if (elapsed <= ready) return FrostStartSeconds;
		return FrostStartSeconds+(FrostFullSeconds-FrostStartSeconds)*
			(elapsed-ready)/(FrostFullSeconds-ready);
	}

	struct FrostQuad { double left, bottom, right, top; };
	inline FrostQuad FrostCoverQuad(int width, int height, int mapWidth, int mapHeight)
	{
		const double scale = (std::max)(static_cast<double>(width)/mapWidth, static_cast<double>(height)/mapHeight);
		const double halfWidth = (std::max)(width*0.5, mapWidth*scale*0.5);
		const double halfHeight = (std::max)(height*0.5, mapHeight*scale*0.5);
		return {width*0.5-halfWidth, height*0.5-halfHeight, width*0.5+halfWidth, height*0.5+halfHeight};
	}

	// These are independent from the snow simulation and consumed in a fixed order.
	class FrostRandom
	{
	public:
		explicit FrostRandom(std::uint32_t seed) : state(seed ^ 0x9e3779b9u)
		{
			if (!state) state = 0x6d2b79f5u;
		}
		double Next()
		{
			state ^= state << 13; state ^= state >> 17; state ^= state << 5;
			return static_cast<double>(state)/4294967296.0;
		}
		double Range(double a, double b) { return a+(b-a)*Next(); }
		double Sign() { return Next() < 0.5 ? -1.0 : 1.0; }
	private:
		std::uint32_t state;
	};

	inline double FrostExtent(std::uint32_t seed)
	{
		// Mix the cycle number before mapping it to the scale so consecutive
		// seeds do not produce almost identical coverage.
		seed ^= seed >> 16; seed *= 0x7feb352du;
		seed ^= seed >> 15; seed *= 0x846ca68bu;
		seed ^= seed >> 16;
		FrostRandom random(seed ^ 0x85ebca6bu);
		return random.Range(1.70, 2.30);
	}

	// Rasterized optical density and the first/last visibility time of each crystal.
	// The reference geometry is independent of the actual raster dimensions.
	class FrostPattern
	{
	public:
		int Width() const { return width; }
		int Height() const { return height; }
		const std::vector<std::uint8_t>& Pixels() const { return rgba; }
		double PeakCoverage() const { return peakCoverage; }
		double Coverage() const { return coverage; }
		bool Visible() const { return visible; }
		bool Empty() const { return active.empty(); }
		double LastTime() const { return lastTime; }
		unsigned FullGenerations() const { return fullGenerations; }
		unsigned EstimationMilliseconds() const { return estimationMilliseconds; }

		bool Generate(std::uint32_t seed, int w = FrostReferenceWidth, int h = FrostReferenceHeight,
			double spread = FrostReferenceExtent, const std::atomic_bool* cancel = nullptr)
		{
			if (w <= 0 || h <= 0 || (cancel && cancel->load(std::memory_order_relaxed))) return false;
			width = w; height = h;
			const auto count = static_cast<size_t>(w)*static_cast<size_t>(h);
			cells.assign(count, {});
			rgba.assign(count*4, 0);
			residual.assign(count, 0);
			active.clear(); active.reserve(count);
			visible = false; coverage = peakCoverage = 0; lastTime = -1;
			fullGenerations = 1; estimationMilliseconds = 0;
			Generator generator(*this, seed, spread, cancel);
			return generator.Generate();
		}

		bool GenerateVariable(std::uint32_t seed, int w, int h, double& spread, const std::atomic_bool* cancel = nullptr)
		{
			const auto start = std::chrono::steady_clock::now();
			FrostPattern preview;
			const double scale = (std::min)(0.5, 150.0/(std::min)(w, h));
			const int previewW = (std::max)(1, static_cast<int>(std::lround(w*scale)));
			const int previewH = (std::max)(1, static_cast<int>(std::lround(h*scale)));
			// Coverage of the small raster closely estimates the final mask. Only
			// a single full-size map is ever generated for this request.
			for (unsigned attempt = 0; attempt < 2; ++attempt)
			{
				if (!preview.Generate(seed, previewW, previewH, spread, cancel)) return false;
				const double estimate = preview.PeakCoverage();
				if (estimate >= 57 && estimate <= 79) break;
				spread = std::clamp(spread + ((estimate < 57 ? 59.0 : 77.0)-estimate)/40.0, 1.5, 2.4);
			}
			const auto milliseconds = static_cast<unsigned>(std::chrono::duration_cast<std::chrono::milliseconds>(
				std::chrono::steady_clock::now()-start).count());
			const bool result = Generate(seed, w, h, spread, cancel);
			estimationMilliseconds = milliseconds;
			return result;
		}

		// Store the actual alpha at the start of a renewed storm. This makes its
		// first rendered frame identical to the last frame of the previous thaw.
		void Resume(double time)
		{
			Draw(time);
			ResumeVisible();
		}

		void ResumeVisible()
		{
			for (auto i : active) residual[i] = rgba[static_cast<size_t>(i)*4+3];
			lastTime = -1;
		}

		// The peak is a single immutable frame. Returning false also lets the
		// renderer reuse the already uploaded texture.
		bool Draw(double time)
		{
			if (time >= FrostFullSeconds && time <= StormSeconds) time = FrostFullSeconds;
			if (time == lastTime) return false;
			lastTime = time;
			size_t covered = 0;
			visible = false;
			for (auto i : active)
			{
				const auto& cell = cells[i];
				const double growth = FrostClamp((time-cell.birth)*4);
				const double remaining = FrostClamp((cell.thaw+0.45-time)/0.45);
				const double alpha = (residual[i]+(cell.ice-residual[i])*growth)*remaining;
				const auto quantized = Byte(alpha);
				rgba[static_cast<size_t>(i)*4+3] = quantized;
				visible = visible || quantized != 0;
				covered += quantized >= 26;
			}
			coverage = cells.empty() ? 0 : 100.0*static_cast<double>(covered)/static_cast<double>(cells.size());
			return true;
		}

	private:
		struct Cell { float ice = 0, birth = 10, thaw = 0; };
		static std::uint8_t Byte(double value)
		{
			return static_cast<std::uint8_t>(std::clamp(value, 0.0, 255.0)+0.5);
		}
		int width = 0, height = 0;
		std::vector<Cell> cells;
		std::vector<std::uint32_t> active;
		std::vector<std::uint8_t> rgba, residual;
		double coverage = 0, peakCoverage = 0, lastTime = -1;
		bool visible = false;
		unsigned fullGenerations = 0, estimationMilliseconds = 0;

		class Generator
		{
		public:
			Generator(FrostPattern& target, std::uint32_t seed, double spread, const std::atomic_bool* cancel)
				: map(target), random(seed), spread(spread), cancel(cancel),
				unit(static_cast<double>((std::min)(target.width, target.height))/FrostReferenceHeight) {}

			bool Generate()
			{
				constexpr int dx[] = {1, 0, -1, 0}, dy[] = {0, 1, 0, -1};
				constexpr int x0[] = {0, FrostReferenceWidth-1, FrostReferenceWidth-1, 0};
				constexpr int y0[] = {0, 0, FrostReferenceHeight-1, FrostReferenceHeight-1};
				for (unsigned k = 0; k < 4; ++k)
				{
					const int length = k%2 ? FrostReferenceHeight : FrostReferenceWidth;
					const auto root = [&](double s, double angle, double bend, double len) {
						baseX = x0[k]+s*dx[k]; baseY = y0[k]+s*dy[k];
						const double corner = FrostClamp((std::min)(s, length-s)/180);
						zoom = 1+(spread-1)*(0.68+0.32*corner);
						strokeScale = 1+0.56*(zoom-1);
						const double start = random.Range(0.60, 1.55);
						const double duration = len/125+random.Range(0.45, 0.87);
						const double power = random.Range(0.68, 1.18);
						Plume(baseX, baseY, k*Pi/2+angle, bend, len, 0, start, duration, power);
					};
					const double sweep = random.Range(0.65, 1.37);
					for (unsigned j = 0; j < 5; ++j)
					{
						const double s = random.Range(1, 35);
						const double angle = 0.12+j*0.29+random.Range(-0.09, 0.09);
						const double len = random.Range(190, 368);
						root(s, angle, (0.57-j*0.30)*sweep, len);
					}
					for (double s = random.Range(85, 160); s < length-68; s += random.Range(67, 157))
					{
						if (Cancelled()) return false;
						const double flip = random.Sign();
						const double angle = Pi/2+flip*random.Range(0.12, 1.12);
						const double bend = -flip*random.Range(0.60, 1.95);
						const double len = random.Range(107, 244);
						root(s, angle, bend, len);
						for (unsigned j = 0; j < 3; ++j)
						{
							const double at = s+random.Range(-45, 45);
							const double direction = random.Range(0.27, 2.88);
							const double curve = random.Range(-1.3, 1.3);
							const double size = random.Range(34, 107);
							root(at, direction, curve, size);
						}
					}
					for (int s = 0; s < length; ++s)
					{
						const double radius = 7+6*std::sin(s*0.017)+13*(1+std::sin(s*0.038+k))+random.Range(0, 9);
						for (unsigned j = 0; j < radius*1.6; ++j)
						{
							const double r = random.Next();
							const int h = static_cast<int>(std::floor(r*r*radius*1.6));
							const double amount = random.Range(0.05, 0.52);
							const double at = random.Range(0.6, 1.9)+h*0.022;
							const double x = RootX(x0[k]+s*dx[k])-h*dy[k]*unit;
							const double y = RootY(y0[k]+s*dy[k])+h*dx[k]*unit;
							Touch(static_cast<int>(std::floor(x)), static_cast<int>(std::floor(y)), amount, at);
						}
					}
				}
				if (Cancelled()) return false;
				Finish();
				return !Cancelled();
			}

		private:
			static constexpr double Pi = 3.14159265358979323846;
			FrostPattern& map;
			FrostRandom random;
			double spread;
			const std::atomic_bool* cancel;
			double unit, baseX = 0, baseY = 0, zoom = 1, strokeScale = 1;
			bool Cancelled() const { return cancel && cancel->load(std::memory_order_relaxed); }
			double RootX(double x) const { return x*static_cast<double>(map.width-1)/(FrostReferenceWidth-1); }
			double RootY(double y) const { return y*static_cast<double>(map.height-1)/(FrostReferenceHeight-1); }

			void Touch(int x, int y, double amount, double at)
			{
				if (x < 0 || x >= map.width || y < 0 || y >= map.height || amount <= 0) return;
				const auto i = static_cast<std::uint32_t>(y*map.width+x);
				auto& cell = map.cells[i];
				if (cell.ice == 0) map.active.push_back(i);
				cell.ice = static_cast<float>(cell.ice+amount);
				cell.birth = static_cast<float>((std::min)(static_cast<double>(cell.birth), at));
			}

			void Dot(double x, double y, double w, double b, double t)
			{
				x = RootX(baseX)+(x-baseX)*zoom*unit;
				y = RootY(baseY)+(y-baseY)*zoom*unit;
				w *= strokeScale*unit;
				const int ix = static_cast<int>(std::floor(x)), iy = static_cast<int>(std::floor(y)), r = static_cast<int>(std::ceil(w));
				const double radius2 = w*w;
				for (int v = iy-r; v <= iy+r; ++v)
					for (int u = ix-r; u <= ix+r; ++u)
					{
						const double d = (x-u)*(x-u)+(y-v)*(y-v);
						if (d < radius2) Touch(u, v, b*(1-d/radius2), t);
					}
			}

			void Plume(double x, double y, double angle, double bend, double len, unsigned depth,
				double start, double duration, double power)
			{
				if (depth == 0 && Cancelled()) return;
				constexpr double step = 0.84;
				const double curl = bend/len, sideBias = random.Range(-0.34, 0.34);
				double branchAt = random.Range(1, 6), side = random.Sign(), a = angle;
				const double tilt = random.Range(0.62, 1.08), phase = random.Range(0, 6.28), grain = random.Range(0.65, 1.3);
				for (double d = 0; d < len; d += step)
				{
					const double f = d/len, t = start+f*duration;
					a += step*curl*(1+0.48*std::sin(6*f+phase))+random.Range(-0.009, 0.009);
					x += step*std::cos(a); y += step*std::sin(a);
					if (x < -5 || y < -5 || x > FrostReferenceWidth+5 || y > FrostReferenceHeight+5) break;
					constexpr double widths[] = {2.6, 1.45, 0.91};
					const double w = widths[depth]*(1-0.52*f)+0.36;
					Dot(x, y, w, power*random.Range(0.33, 0.86), t);
					if (depth < 2) Dot(x, y, w*3.1, power*0.026, t+0.07);
					if (random.Next() < 0.42)
					{
						const double off = random.Range(-1, 1)*w*3;
						const double radius = random.Range(0.6, 1.55);
						const double brightness = random.Range(0.03, 0.46);
						Dot(x+std::cos(a+Pi/2)*off, y+std::sin(a+Pi/2)*off, radius, brightness, t+0.1);
					}
					if (depth == 2 || d < branchAt) continue;
					side = -side;
					const double shape = (0.36+0.64*std::sqrt(std::sin(f*Pi)))*(1-0.68*f);
					const double rib = len*(depth == 0 ? 0.34 : 0.32)*shape*random.Range(0.49, 1.23)*(1+sideBias*side);
					const double turn = tilt+0.14*std::sin(phase+f*5)+random.Range(-0.095, 0.095);
					if (rib > 2)
					{
						const double curve = -side*random.Range(0.12, 0.67)+curl*rib*0.5;
						const double brightness = power*random.Range(0.48, 1);
						Plume(x, y, a+side*turn, curve, rib, depth+1, t+0.02, duration*rib/len*0.92, brightness);
					}
					branchAt += random.Range(1.3, 3.8)*grain;
				}
			}

			void Finish()
			{
				size_t covered = 0;
				const double reach = 250*spread;
				for (auto i : map.active)
				{
					const double x = static_cast<double>(i%static_cast<unsigned>(map.width))/unit;
					const double y = static_cast<double>(i/static_cast<unsigned>(map.width))/unit;
					const double w = map.width/unit, h = map.height/unit;
					const double edge = (std::min)({x, y, w-x, h-y});
					const double m = FrostClamp((reach-edge)/reach);
					const double noise = 0.12*std::sin(x*0.047+y*0.03)+0.08*std::cos(y*0.11-x*0.04);
					const double center = std::hypot((x-w/2)/(335*w/FrostReferenceWidth), (y-h/2)/(138*h/FrostReferenceHeight));
					const double mask = FrostClamp((center-0.64)/0.61);
					auto& cell = map.cells[i];
					const double ice = (1-std::exp(-cell.ice*0.39))*FrostClamp((358*spread-edge)/69)*mask;
					cell.birth = static_cast<float>((std::min)(5.25, 0.6+4.65*std::pow(FrostClamp((cell.birth-0.6)/4.80), 0.75)));
					cell.thaw = static_cast<float>(7+2.55*FrostClamp(0.58*m*m+0.33*ice+noise+random.Range(-0.075, 0.075)));
					const auto offset = static_cast<size_t>(i)*4;
					map.rgba[offset] = Byte(163+ice*89); map.rgba[offset+1] = Byte(210+ice*44); map.rgba[offset+2] = 255;
					cell.ice = static_cast<float>(244*ice);
					covered += Byte(cell.ice) >= 26;
				}
				map.peakCoverage = 100.0*static_cast<double>(covered)/static_cast<double>(map.cells.size());
			}
		};
	};
}

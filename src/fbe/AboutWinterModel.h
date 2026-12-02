#pragma once

#include <array>
#include <vector>
#include <cstddef>
#include <cstdint>

namespace AboutScene
{
	struct TreeLight
	{
		float position[3];
		uint32_t color;
	};

	class WinterModel
	{
	public:
		enum class CharacterPart : uint32_t { Body = 0, Sack = 512, Staff = 1024 };
		bool Load(HINSTANCE instance, int resourceId);
		void Draw(float scarfAngle = 0.0f, float bulbGlow = 0.3f,
			float headAngle = 0.0f, float armAngle = 0.0f) const;
		void DrawCharacter(CharacterPart object, float glow = 0.0f) const;
		void DrawLights(float brightness, float clock, unsigned mode, int width, int height) const;
		void Release();
		void Forget();
		static bool Validate(const void* bytes, size_t size);
	private:
		void DrawParts(float scarfAngle, float bulbGlow, float headAngle, float armAngle,
			const CharacterPart* object) const;
		struct Part
		{
			GLuint geometry;
			GLuint texture;
			uint32_t flags;
			float cutoff;
		};
		std::array<GLuint, 8> textures{};
		std::vector<Part> parts;
		std::vector<TreeLight> lights;
	};
}

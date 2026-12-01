#pragma once

#include "AboutSceneMath.h"
#include "AboutWinterModel.h"

namespace AboutScene
{
	class WinterScene
	{
	public:
		bool Load(HINSTANCE instance, bool softwareRenderer);
		void Release();
		void Forget();
		void Enter(Season season);
		void Orbit(float dx, float dy);
		void Pan(float dx, float dy);
		void Zoom(float steps);
		void ResetCamera();
		void ToggleOrbit();
		void ToggleSnow();
		void Draw(int width, int height, GLuint logo, float seconds, int pickX = -1, int pickY = -1);
		bool DrawAntialiased(int width, int height, GLuint logo, float seconds);
		float GreetingOpacity() const;
		unsigned LastPicked() const { return lastPicked; }

	private:
		struct MultisampleFrame
		{
			bool Bind(int width, int height);
			bool Resolve();
			void Release();

			void (APIENTRY *createFramebuffers)(GLsizei, GLuint*) = nullptr;
			void (APIENTRY *deleteFramebuffers)(GLsizei, const GLuint*) = nullptr;
			void (APIENTRY *bindFramebuffer)(GLenum, GLuint) = nullptr;
			void (APIENTRY *createRenderbuffers)(GLsizei, GLuint*) = nullptr;
			void (APIENTRY *deleteRenderbuffers)(GLsizei, const GLuint*) = nullptr;
			void (APIENTRY *bindRenderbuffer)(GLenum, GLuint) = nullptr;
			void (APIENTRY *storage)(GLenum, GLsizei, GLenum, GLsizei, GLsizei) = nullptr;
			void (APIENTRY *attach)(GLenum, GLenum, GLenum, GLuint) = nullptr;
			GLenum (APIENTRY *status)(GLenum) = nullptr;
			void (APIENTRY *blit)(GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLbitfield, GLenum) = nullptr;
			GLuint frame = 0, buffers[2]{};
			int width = 0, height = 0;
			bool initialized = false, available = false;
		};

		enum Object : unsigned char { None, Tree, Snowman, Book, Gift, Star };
		struct PickPixel;
		void SetCamera(int width, int height) const;
		void DrawWorld(GLuint logo, int width, int height, PickPixel* pick = nullptr) const;
		void DrawSnow() const;
		void DrawBackdrop(int width, int height) const;
		void Click(Object object);

		WinterModel tree, snowman, sack, book;
		MultisampleFrame multisampling;
		GLuint landscape = 0, gift = 0, topper = 0;
		Season season = Season::Classic;
		float yaw = 0, pitch = 0, distance = 0, zoomTarget = 0;
		float targetX = 0, targetY = 0, targetZ = 0;
		float idle = 0, clock = 0, logoAngle = 0, show = -1, react = 0, burst = 0, page = 0;
		float frameAverage = 0.02f;
		unsigned lights = 0;
		Object lastPicked = None;
		bool orbit = true, snow = true;
	};
}

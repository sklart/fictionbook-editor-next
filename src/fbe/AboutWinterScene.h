#pragma once

#include "AboutSceneMath.h"
#include "AboutFrost.h"
#include "AboutWinterModel.h"
#include <memory>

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
		bool HasCharacter() const { return characterLoaded; }
		bool StaffGlowActive() const { return magic > 0; }
		bool HasPageInk() const { return pageInk != 0; }
		bool SnowBoostActive() const { return storm.Active(); }
		bool HasFrost() const { return frostDrawn; }
		unsigned SceneMilliseconds() const { return static_cast<unsigned>(clock*1000); }
		unsigned FrostSeed() const { return frostSeed; }
		unsigned FrostCoverage() const { return frostDrawn ? static_cast<unsigned>(frost.Coverage()*100+0.5) : 0; }
		unsigned FrostMapWidth() const { return static_cast<unsigned>(frost.Width()); }
		unsigned FrostMapHeight() const { return static_cast<unsigned>(frost.Height()); }
		unsigned FrostPreparationMilliseconds() const { return frostPreparationMilliseconds; }
		unsigned FrostExtentHundredths() const { return static_cast<unsigned>(frostExtent*100+0.5); }
		void SetFrostSeed(unsigned seed, bool variable = false) { testFrostSeed = seed; testFrostVariable = variable; }
		void SetFrostDelay(unsigned milliseconds) { testFrostDelay = milliseconds; }
		void SetFrostTestClockLimit(unsigned milliseconds) { testFrostClockLimit = milliseconds; }
		unsigned FrostFullGenerations() const { return frostFullGenerations; }
		unsigned FrostAlphaPasses() const { return frostAlphaPasses; }
		unsigned FrostUploads() const { return frostUploads; }
		unsigned FrostFirstCoverage() const { return frostFirstCoverage; }
		unsigned FrostMaxGrowthIncrease() const { return frostMaxGrowthIncrease; }
		unsigned FrostFirstMilliseconds() const { return frostFirstMilliseconds; }
		unsigned FrostDiscarded() const { return frostDiscarded; }
		unsigned FrostAdoptions() const { return frostAdoptions; }
		unsigned FrostUncovered() const { return frostUncovered; }
		unsigned FrostEstimationMilliseconds() const { return frostEstimationMilliseconds; }
		bool FrostPending() const { return static_cast<bool>(frostJob); }
		unsigned StormMilliseconds() const { return static_cast<unsigned>(storm.elapsed*1000); }
		bool HasSettledSnow() const { return settledSnow > 0.1f; }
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

		enum Object : unsigned char { None, Tree, Snowman, Book, Gift, Star, Character, Staff, CharacterSack };
		struct PickPixel;
		void SetCamera(int width, int height) const;
		void DrawWorld(GLuint logo, int width, int height, PickPixel* pick = nullptr) const;
		void DrawSnow() const;
		void DrawScreenSnow(int width, int height) const;
		void DrawFrost(int width, int height, float seconds);
		void PrepareFrost(int width, int height);
		void ResetFrost();
		void DrawBackdrop(int width, int height) const;
		void Click(Object object);

		WinterModel tree, snowman, sack, book, character;
		MultisampleFrame multisampling;
		GLuint landscape = 0, gift = 0, topper = 0, pageInk = 0;
		Season season = Season::Classic;
		float yaw = 0, pitch = 0, distance = 0, zoomTarget = 0;
		float targetX = 0, targetY = 0, targetZ = 0;
		float idle = 0, clock = 0, logoAngle = 0, show = -1, react = 0, burst = 0, page = 0;
		float frameAverage = 0.02f;
		float magic = 0;
		float snowFallTime = 0;
		StormCycle storm;
		struct FrostJob;
		std::shared_ptr<FrostJob> frostJob;
		FrostPattern frost;
		GLuint frostTexture = 0;
		int frostTextureWidth = 0, frostTextureHeight = 0, frostTextureLimit = 0;
		bool frostDrawn = false, frostDisabled = false, frostReduced = false, softwareFrost = false;
		double frostExtent = FrostReferenceExtent, frostResumeTime = -1, frostReadyTime = -1;
		bool frostTextureDirty = true, frostCalibrate = false, frostFirstSeen = false, testFrostVariable = false;
		unsigned testFrostDelay = 0, testFrostClockLimit = 0, frostCycle = 0;
		unsigned frostFullGenerations = 0, frostAlphaPasses = 0, frostUploads = 0;
		unsigned frostFirstCoverage = 0, frostMaxGrowthIncrease = 0, frostFirstMilliseconds = 0, frostPreviousCoverage = 0;
		unsigned frostDiscarded = 0, frostAdoptions = 0, frostUncovered = 0, frostEstimationMilliseconds = 0;
		unsigned frostPreparationMilliseconds = 0;
		unsigned frostSeed = 0, testFrostSeed = 0, launchCount = 0;
		float snowDrift = 0, settledSnow = 0;
		unsigned lights = 0;
		Object lastPicked = None;
		bool orbit = true, snow = true, characterLoaded = false;
	};
}

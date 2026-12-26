#include "stdafx.h"
#include <gl/gl.h>
#include <gl/glu.h>
#include "resource.h"
#include <new>
#include <thread>
#include <chrono>
#include "AboutWinterScene.h"

namespace
{
	constexpr float Pi = 3.14159265358979323846f;
	constexpr float Radians = Pi / 180;
	constexpr float TreeX = -1.32f, TreeZ = -0.22f, TreeScale = 1.02f;
	constexpr float SnowmanX = 1.30f, SnowmanZ = 0.42f;
	constexpr float GiftX = -0.73f, GiftZ = 1.09f;
	constexpr float GiftYaw = -18.0f;
	constexpr float SmallGiftX = 0.43f, SmallGiftZ = -0.20f, SmallGiftScale = 0.66f;
	constexpr float SackX = GiftX - 0.70f, SackZ = GiftZ;
	constexpr float StarY = 2.64f, StarScale = 0.70f;
	constexpr float StarRadius = 0.23f * StarScale;
	constexpr float LogoX = 0.52f, LogoY = 0.94f, LogoZ = -0.60f;
	constexpr float LogoScale = 0.39f * 0.70f * 0.80f;
	constexpr float Ground = 0.10f;
	constexpr float CharacterX = -0.82f, CharacterZ = 0.05f, CharacterScale = 0.95f;
	constexpr float CharacterTreeX = -1.84f;
	constexpr float CharacterSackX = CharacterX + 0.49f*CharacterScale;
	constexpr float CharacterSackZ = CharacterZ + 0.049f*CharacterScale;
	constexpr float CharacterGiftX = 0.36f, CharacterGiftZ = 1.53f;
	constexpr float StaffTipX = CharacterX - 0.277f*CharacterScale;
	constexpr float StaffTipY = Ground + 1.8778f*CharacterScale;
	constexpr float StaffTipZ = CharacterZ + 0.247f*CharacterScale;
	// Framebuffer declarations beyond the Windows OpenGL 1.1 header.
	constexpr GLenum Framebuffer = 0x8D40, ReadFramebuffer = 0x8CA8, DrawFramebuffer = 0x8CA9;
	constexpr GLenum Renderbuffer = 0x8D41, FramebufferComplete = 0x8CD5, MaxSamples = 0x8D57;
	constexpr GLenum ColorAttachment = 0x8CE0, DepthAttachment = 0x8D00, Depth24 = 0x81A6;
	constexpr GLenum Multisample = 0x809D;
	constexpr int MaxMultisampledPixels = 1200000;

	template<typename Proc> bool GlProc(Proc& destination, const char* name)
	{
		const auto procedure = wglGetProcAddress(name);
		const auto address = reinterpret_cast<uintptr_t>(procedure);
		if (address <= 3 || address == static_cast<uintptr_t>(-1)) return false;
		destination = reinterpret_cast<Proc>(procedure);
		return true;
	}

	float Scatter(unsigned n)
	{
		n ^= n >> 16;
		n *= 0x7feb352du;
		n ^= n >> 15;
		n *= 0x846ca68bu;
		return static_cast<float>((n ^ (n >> 16)) & 0x00ffffff) / 16777216.0f;
	}

	void Color(float r, float g, float b)
	{
		glColor4f(r, g, b, 1.0f);
	}

	void Sphere(GLUquadric* quadric, float x, float y, float z, float sx, float sy, float sz)
	{
		glPushMatrix();
		glTranslatef(x, y, z);
		glScalef(sx, sy, sz);
		gluSphere(quadric, 1.0, 20, 12);
		glPopMatrix();
	}

	void Island()
	{
		constexpr int slices = 96;
		constexpr float radii[] = {0, 2.1f, 2.8f, 3.28f, 3.34f, 3.27f, 3.08f, 0.0f};
		constexpr float heights[] = {Ground, Ground, Ground, 0.03f, -0.10f, -0.29f, -0.43f, -0.43f};
		constexpr float shades[] = {1, 0.98f, 0.94f, 0.87f, 0.74f, 0.57f, 0.46f, 0.44f};
		for (int ring = 0; ring < 7; ++ring)
		{
			const float nx = heights[ring] - heights[ring + 1];
			const float ny = radii[ring + 1] - radii[ring];
			glBegin(GL_TRIANGLE_STRIP);
			for (int i = 0; i <= slices; ++i)
			{
				const float a = i * (2*Pi/slices);
				const float x = std::cos(a), z = std::sin(a);
				const float ripple = 1.0f + 0.035f*std::sin(a*5) + 0.025f*std::cos(a*3);
				glNormal3f(x*nx, ny, z*nx);
				for (int k = ring + 1; k >= ring; --k)
				{
					const float variation = std::clamp((radii[k] - 2.1f)*0.024f, 0.0f, 0.03f);
					const float tone = shades[k]*(1.0f - variation + variation*std::cos(a*8 + radii[k]));
					Color(0.82f*tone, 0.91f*tone, tone);
					glVertex3f(x*radii[k]*ripple, heights[k], z*radii[k]*ripple*0.83f);
				}
			}
			glEnd();
		}
	}

	void SpruceCrown(float height, int slices, int bands)
	{
		for (int layer = 0; layer < 5; ++layer)
		{
			const float level = height*(0.14f + layer*0.15f);
			const float width = height*(0.29f - layer*0.041f);
			for (int band = 0; band < bands; ++band)
			{
				glBegin(GL_TRIANGLE_STRIP);
				for (int i = 0; i <= slices; ++i)
				{
					const float angle = i*(2*Pi/slices);
					const float lobes = 0.88f + 0.11f*std::cos(angle*7 + layer);
					const float x = std::cos(angle), z = std::sin(angle);
					glNormal3f(x, 0.8f, z);
					for (int k = band; k <= band + 1; ++k)
					{
						const float t = static_cast<float>(k)/bands;
						const float radius = width*(1.0f - 0.995f*t)*lobes*(1.0f - 0.28f*t);
						const float snow = std::clamp((t - 0.09f)*5.5f + 0.28f*std::sin(angle*7), 0.0f, 1.0f);
						Color(0.06f + 0.69f*snow, 0.25f + 0.60f*snow, 0.23f + 0.69f*snow);
						glVertex3f(radius*x, level + height*(0.27f*t + 0.06f*t*t) +
							0.035f*height*(lobes - 0.9f), radius*z);
					}
				}
				glEnd();
			}
		}
	}

	void Box(float x, float y, float z, float sx, float sy, float sz)
	{
		const float corners[][3] = {
			{x-sx,y-sy,z-sz}, {x+sx,y-sy,z-sz}, {x+sx,y+sy,z-sz}, {x-sx,y+sy,z-sz},
			{x-sx,y-sy,z+sz}, {x+sx,y-sy,z+sz}, {x+sx,y+sy,z+sz}, {x-sx,y+sy,z+sz}
		};
		const int faces[][4] = {{0,3,2,1}, {4,5,6,7}, {0,4,7,3}, {1,2,6,5}, {0,1,5,4}, {3,7,6,2}};
		const float normals[][3] = {{0,0,-1},{0,0,1},{-1,0,0},{1,0,0},{0,-1,0},{0,1,0}};
		glBegin(GL_QUADS);
		for (int i = 0; i < 6; ++i)
		{
			glNormal3fv(normals[i]);
			for (int corner : faces[i]) glVertex3fv(corners[corner]);
		}
		glEnd();
	}

	void Topper()
	{
		Color(0.55f, 0.32f, 0.09f);
		Box(0, -0.10f, 0, 0.018f, 0.075f, 0.018f);
		float points[10][2]{};
		for (int i = 0; i < 10; ++i)
		{
			const float angle = Pi/2 + i*(Pi/5);
			const float radius = i % 2 ? 0.105f * StarScale : StarRadius;
			points[i][0] = radius*std::cos(angle);
			points[i][1] = radius*std::sin(angle);
		}
		constexpr float centerDepth = 0.095f * StarScale;
		constexpr float edgeDepth = 0.025f * StarScale;
		glBegin(GL_TRIANGLES);
		for (int i = 0; i < 10; ++i)
		{
			const int j = (i + 1) % 10;
			const float* a = points[i];
			const float* b = points[j];
			Color(1.0f, i % 2 ? 0.77f : 0.59f, 0.16f);
			glNormal3f(0, 0, 1);
			glVertex3f(0,0,centerDepth); glVertex3f(a[0],a[1],edgeDepth); glVertex3f(b[0],b[1],edgeDepth);
			glNormal3f(0, 0, -1);
			glVertex3f(0,0,-centerDepth); glVertex3f(b[0],b[1],-edgeDepth); glVertex3f(a[0],a[1],-edgeDepth);
			glNormal3f(b[1]-a[1], a[0]-b[0], 0);
			glVertex3f(a[0],a[1],edgeDepth); glVertex3f(a[0],a[1],-edgeDepth); glVertex3f(b[0],b[1],-edgeDepth);
			glVertex3f(a[0],a[1],edgeDepth); glVertex3f(b[0],b[1],-edgeDepth); glVertex3f(b[0],b[1],edgeDepth);
		}
		glEnd();
	}

	GLuint CreatePageInk()
	{
		constexpr int size = 128;
		std::array<GLubyte, size*size> ink;
		ink.fill(255);
		for (int row = 0; row < 14; ++row)
		{
			const int baseline = 14 + row*7;
			int column = row % 5 == 0 ? 21 : 15;
			for (int word = 0; word < (row % 5 == 4 ? 4 : 7); ++word)
			{
				const int letters = 2 + (row*7 + word*3) % 4;
				for (int letter = 0; letter < letters; ++letter, column += 3)
				{
					if (column + 1 >= size - 13) break;
					ink[baseline*size + column] = 113;
					ink[baseline*size + column + 1] = 125;
					ink[(baseline-1)*size + column] = 125;
					ink[(baseline-1)*size + column + 1] = 157;
					if ((row + word + letter) % 3 == 0)
						ink[(baseline-2)*size + column] = 154;
				}
				column += 3;
			}
		}
		GLuint texture = 0;
		glGenTextures(1, &texture);
		if (!texture) return 0;
		glPushAttrib(GL_TEXTURE_BIT);
		glBindTexture(GL_TEXTURE_2D, texture);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		const int status = gluBuild2DMipmaps(GL_TEXTURE_2D, GL_RGB, size, size,
			GL_LUMINANCE, GL_UNSIGNED_BYTE, ink.data());
		glPopAttrib();
		if (status == 0 && glGetError() == GL_NO_ERROR) return texture;
		glDeleteTextures(1, &texture);
		while (glGetError() != GL_NO_ERROR) {}
		return 0;
	}

	void TurningPage(float time, GLuint ink)
	{
		if (time <= 0.0f || time >= 1.0f) return;
		const float progress = time*time*(3.0f - 2.0f*time);
		const float angle = (1.0f - progress)*Pi;
		const float x = std::cos(angle), y = std::sin(angle);
		const auto pageVertex = [x, y](float t, float z)
		{
			const float lift = y*t*(1.0f + 0.13f*t);
			glTexCoord2f(t, (z + 0.105f)/0.21f);
			glVertex3f(0.144f*x*t, 0.023f + (0.148f + 0.003f*z/0.105f)*lift, z);
		};
		glPushAttrib(GL_ENABLE_BIT | GL_LIGHTING_BIT | GL_TEXTURE_BIT | GL_CURRENT_BIT);
		if (ink)
		{
			glEnable(GL_TEXTURE_2D);
			glBindTexture(GL_TEXTURE_2D, ink);
			glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
		}
		else glDisable(GL_TEXTURE_2D);
		glDisable(GL_ALPHA_TEST);
		glDisable(GL_CULL_FACE);
		glLightModeli(GL_LIGHT_MODEL_TWO_SIDE, GL_TRUE);
		Color(0.93f, 0.87f, 0.71f);
		glNormal3f(-y, x, 0);
		glBegin(GL_TRIANGLE_STRIP);
		for (int i = 0; i <= 16; ++i)
		{
			const float t = i/16.0f;
			pageVertex(t, -0.105f);
			pageVertex(t, 0.105f);
		}
		glEnd();
		glPopAttrib();
	}

	void ContactShade(float x, float z, float width, float depth)
	{
		glBegin(GL_TRIANGLE_FAN);
		glColor4f(0.18f, 0.29f, 0.47f, 0.43f);
		glVertex3f(x, Ground + 0.004f, z);
		glColor4f(0.18f, 0.29f, 0.47f, 0.0f);
		for (int i = 0; i <= 36; ++i)
		{
			const float a = -i*(2*Pi/36);
			glVertex3f(x + width*std::cos(a), Ground + 0.004f, z + depth*std::sin(a));
		}
		glEnd();
	}
}

bool AboutScene::WinterScene::Load(HINSTANCE instance, bool softwareRenderer)
{
	softwareFrost = softwareRenderer;
	if (landscape) return true;
	try
	{
		if (!tree.Load(instance, softwareRenderer ? IDR_ABOUT_WINTER_TREE_LOD1 : IDR_ABOUT_WINTER_TREE) ||
			!snowman.Load(instance, IDR_ABOUT_WINTER_SNOWMAN) ||
			!sack.Load(instance, IDR_ABOUT_WINTER_SACK) ||
			!book.Load(instance, IDR_ABOUT_WINTER_BOOK))
		{
			Release();
			return false;
		}
	}
	catch (const std::bad_alloc&)
	{
		Release();
		return false;
	}
	try
	{
		characterLoaded = character.Load(instance, IDR_ABOUT_WINTER_CHARACTER);
	}
	catch (const std::bad_alloc&)
	{
		characterLoaded = false;
	}
	if (!characterLoaded)
	{
		character.Release();
		while (glGetError() != GL_NO_ERROR) {}
	}

	landscape = glGenLists(1);
	gift = glGenLists(1);
	topper = glGenLists(1);
	GLUquadric* quadric = gluNewQuadric();
	if (!landscape || !gift || !topper || !quadric)
	{
		if (quadric) gluDeleteQuadric(quadric);
		Release();
		return false;
	}
	glNewList(landscape, GL_COMPILE);
	Island();
	const float trees[][4] = {{-2.52f,-0.93f,0.93f,0.28f}, {-2.15f,-1.47f,0.82f,0.24f},
		{-1.58f,-1.86f,0.92f,0.27f},{-0.73f,-2.16f,1.23f,0.37f},
		{0.12f,-2.24f,0.75f,0.28f},{1.25f,-1.99f,1.18f,0.30f},
		{1.95f,-1.62f,0.79f,0.27f},{2.44f,-0.99f,1.06f,0.28f},
		{2.73f,0.03f,0.61f,0.22f},{-2.76f,0.35f,0.68f,0.21f}};
	for (const auto& t : trees)
	{
		Color(0.82f, 0.91f, 0.99f);
		Sphere(quadric, t[0], 0.07f, t[1], t[3]*1.6f, t[3]*0.55f, t[3]*1.25f);
		glPushMatrix();
		glTranslatef(t[0], Ground, t[1]);
		Color(0.28f, 0.17f, 0.13f);
		Box(0, 0.09f, 0, 0.038f, 0.14f, 0.038f);
		SpruceCrown(t[2], softwareRenderer ? 21 : 36, softwareRenderer ? 3 : 7);
		glPopMatrix();
	}
	Color(0.87f, 0.95f, 1.0f);
	Sphere(quadric, characterLoaded ? CharacterTreeX : TreeX, 0.07f, TreeZ, 0.40f, 0.12f, 0.36f);
	Sphere(quadric, -2.37f, 0.04f, 0.88f, 0.59f, 0.17f, 0.43f);
	Sphere(quadric, 2.33f, 0.05f, 1.02f, 0.42f, 0.17f, 0.48f);
	Sphere(quadric, 0.04f, 0.01f, 2.23f, 0.65f, 0.15f, 0.3f);
	glEndList();

	glNewList(gift, GL_COMPILE);
	Color(0.57f, 0.055f, 0.16f);
	Box(0, 0.15f, 0, 0.23f, 0.15f, 0.18f);
	Color(0.76f, 0.095f, 0.21f);
	Box(0, 0.292f, 0, 0.241f, 0.036f, 0.191f);
	Color(0.98f, 0.70f, 0.25f);
	Box(0, 0.164f, 0, 0.033f, 0.166f, 0.194f);
	Box(0, 0.164f, 0, 0.244f, 0.167f, 0.032f);
	Sphere(quadric, -0.056f, 0.353f, 0, 0.069f, 0.033f, 0.034f);
	Sphere(quadric, 0.056f, 0.353f, 0, 0.069f, 0.033f, 0.034f);
	glEndList();
	glNewList(topper, GL_COMPILE);
	Topper();
	glEndList();
	gluDeleteQuadric(quadric);
	if (glGetError() != GL_NO_ERROR)
	{
		Release();
		return false;
	}
	pageInk = CreatePageInk();
	return true;
}

void AboutScene::WinterScene::Release()
{
	multisampling.Release();
	tree.Release(); snowman.Release(); sack.Release(); book.Release(); character.Release();
	if (landscape) glDeleteLists(landscape, 1);
	if (gift) glDeleteLists(gift, 1);
	if (topper) glDeleteLists(topper, 1);
	if (pageInk) glDeleteTextures(1, &pageInk);
	if (frostTexture) glDeleteTextures(1, &frostTexture);
	Forget();
}

void AboutScene::WinterScene::Forget()
{
	multisampling = {};
	tree.Forget(); snowman.Forget(); sack.Forget(); book.Forget(); character.Forget();
	landscape = gift = topper = pageInk = 0;
	characterLoaded = false;
	storm.Reset();
	testHoldFrostPeak = false;
	ResetFrost();
	frostTexture = 0;
	frostTextureWidth = frostTextureHeight = frostTextureLimit = 0;
}

bool AboutScene::WinterScene::MultisampleFrame::Bind(int w, int h)
{
	if (static_cast<int64_t>(w)*h > MaxMultisampledPixels)
	{
		Release();
		return false;
	}
	if (!initialized)
	{
		initialized = true;
		available = GlProc(createFramebuffers, "glGenFramebuffers") &&
			GlProc(deleteFramebuffers, "glDeleteFramebuffers") && GlProc(bindFramebuffer, "glBindFramebuffer") &&
			GlProc(createRenderbuffers, "glGenRenderbuffers") && GlProc(deleteRenderbuffers, "glDeleteRenderbuffers") &&
			GlProc(bindRenderbuffer, "glBindRenderbuffer") && GlProc(storage, "glRenderbufferStorageMultisample") &&
			GlProc(attach, "glFramebufferRenderbuffer") && GlProc(status, "glCheckFramebufferStatus") &&
			GlProc(blit, "glBlitFramebuffer");
		if (available)
		{
			GLint samples = 0;
			glGetIntegerv(MaxSamples, &samples);
			available = glGetError() == GL_NO_ERROR && samples >= 2;
		}
	}
	if (!available) return false;
	if (frame && width == w && height == h)
	{
		bindFramebuffer(Framebuffer, frame);
		return true;
	}
	Release();
	GLint alphaBits = 0;
	glGetIntegerv(GL_ALPHA_BITS, &alphaBits);
	createFramebuffers(1, &frame);
	createRenderbuffers(2, buffers);
	if (frame && buffers[0] && buffers[1])
	{
		bindFramebuffer(Framebuffer, frame);
		bindRenderbuffer(Renderbuffer, buffers[0]);
		storage(Renderbuffer, 2, alphaBits ? GL_RGBA8 : GL_RGB8, w, h);
		attach(Framebuffer, ColorAttachment, Renderbuffer, buffers[0]);
		bindRenderbuffer(Renderbuffer, buffers[1]);
		storage(Renderbuffer, 2, Depth24, w, h);
		attach(Framebuffer, DepthAttachment, Renderbuffer, buffers[1]);
		bindRenderbuffer(Renderbuffer, 0);
		const GLenum result = status(Framebuffer);
		if (glGetError() == GL_NO_ERROR && result == FramebufferComplete)
		{
			width = w;
			height = h;
			return true;
		}
	}
	bindFramebuffer(Framebuffer, 0);
	Release();
	available = false;
	return false;
}

bool AboutScene::WinterScene::MultisampleFrame::Resolve()
{
	bindFramebuffer(ReadFramebuffer, frame);
	bindFramebuffer(DrawFramebuffer, 0);
	blit(0, 0, width, height, 0, 0, width, height, GL_COLOR_BUFFER_BIT, GL_NEAREST);
	bindFramebuffer(Framebuffer, 0);
	if (glGetError() == GL_NO_ERROR) return true;
	Release();
	available = false;
	return false;
}

void AboutScene::WinterScene::MultisampleFrame::Release()
{
	if (frame) deleteFramebuffers(1, &frame);
	if (buffers[0] || buffers[1]) deleteRenderbuffers(2, buffers);
	frame = buffers[0] = buffers[1] = 0;
	width = height = 0;
}

bool AboutScene::WinterScene::DrawAntialiased(int width, int height, GLuint logo, float seconds)
{
	if (!multisampling.Bind(width, height)) return false;
	glViewport(0, 0, width, height);
	glPushAttrib(GL_ENABLE_BIT);
	glEnable(Multisample);
	Draw(width, height, logo, seconds);
	glPopAttrib();
	if (!multisampling.Resolve()) Draw(width, height, logo, 0.0f);
	return true;
}

void AboutScene::WinterScene::Enter(Season value)
{
	season = value;
	ResetCamera();
	clock = logoAngle = react = burst = page = 0;
	magic = 0;
	snowFallTime = 0;
	storm.Reset();
	testHoldFrostPeak = false;
	ResetFrost();
	snowDrift = settledSnow = 0;
	lights = 0;
	lastPicked = None;
	show = -1;
	orbit = snow = true;
}

void AboutScene::WinterScene::ResetCamera()
{
	yaw = 10.0f;
	pitch = 25.0f;
	distance = zoomTarget = 8.3f;
	targetX = targetZ = 0;
	targetY = 1.04f;
	idle = 0;
}

void AboutScene::WinterScene::Orbit(float dx, float dy)
{
	yaw = std::fmod(yaw + dx, 360.0f);
	pitch = WinterPitch(pitch + dy);
	idle = 0;
}

void AboutScene::WinterScene::Pan(float dx, float dy)
{
	const float angle = yaw*Radians;
	targetX = std::clamp(targetX + dx*std::cos(angle), -1.35f, 1.35f);
	targetZ = std::clamp(targetZ - dx*std::sin(angle), -1.0f, 1.0f);
	targetY = std::clamp(targetY + dy, 0.35f, 2.2f);
	idle = 0;
}

void AboutScene::WinterScene::Zoom(float steps)
{
	zoomTarget = WinterDistance(zoomTarget, steps);
	idle = 0;
}

void AboutScene::WinterScene::ToggleOrbit() { orbit = !orbit; }
void AboutScene::WinterScene::ToggleSnow()
{
	snow = !snow;
	if (!snow)
	{
		storm.Reset();
		ResetFrost();
		settledSnow = 0;
	}
}

void AboutScene::WinterScene::SetCamera(int width, int height) const
{
	const float aspect = static_cast<float>(width)/height;
	const float narrow = (std::min)(aspect, 1.0f);
	const float fit = aspect < 0.8f ? 0.8f/aspect : 1.0f;
	const float fov = 2.0f*std::atan(0.41f/(narrow*fit))/Radians;
	glMatrixMode(GL_PROJECTION);
	glLoadIdentity();
	gluPerspective(fov, aspect, 0.2, 70);
	glMatrixMode(GL_MODELVIEW);
	glLoadIdentity();
	const float rise = std::sin(pitch*Radians), run = std::cos(pitch*Radians);
	float safeDistance = distance*fit;
	// Pad each cylinder for the near plane and use its far extent for the full orbit.
	constexpr float clearance = 0.26f;
	const auto avoid = [&](float x, float z, float radius, float top)
	{
		const float reach = std::hypot(x - targetX, z - targetZ) + radius;
		safeDistance = ClearOrbitDistance(safeDistance, targetY, rise, run,
			reach + clearance, top + clearance);
	};
	// Round up the mesh bounds, including the wider software-rendered tree.
	const float treeX = characterLoaded ? CharacterTreeX : TreeX;
	avoid(treeX, TreeZ, 0.94f*TreeScale, Ground + 2.48f*TreeScale);
	avoid(treeX, TreeZ, StarRadius + 0.025f*StarScale, StarY + StarRadius);
	avoid(SnowmanX, SnowmanZ, 0.72f, 1.82f);
	avoid(LogoX, LogoZ, 0.79f, LogoY + 0.79f);
	avoid(0.0f, 0.0f, 3.45f, 1.36f); // Snow island and surrounding spruces.

	const float giftX = characterLoaded ? CharacterGiftX : GiftX;
	const float giftZ = characterLoaded ? CharacterGiftZ : GiftZ;
	const float giftCos = std::cos(GiftYaw*Radians), giftSin = std::sin(GiftYaw*Radians);
	constexpr float giftRadius = 0.31f, giftHeight = 0.39f;
	avoid(giftX, giftZ, giftRadius, Ground + giftHeight);
	avoid(giftX + giftCos*SmallGiftX + giftSin*SmallGiftZ,
		giftZ - giftSin*SmallGiftX + giftCos*SmallGiftZ,
		giftRadius*SmallGiftScale, Ground + giftHeight*SmallGiftScale);

	if (characterLoaded)
	{
		avoid(CharacterX, CharacterZ, 0.45f*CharacterScale, Ground + 1.86f*CharacterScale);
		avoid(CharacterSackX, CharacterSackZ, 0.29f*CharacterScale, Ground + 0.58f*CharacterScale);
		avoid(StaffTipX, StaffTipZ, 0.10f*CharacterScale, Ground + 1.93f*CharacterScale);
	}
	else
	{
		avoid(SackX, SackZ, 0.35f, Ground + 0.84f);
	}
	const float horizontal = safeDistance*run;
	gluLookAt(targetX + horizontal*std::sin(yaw*Radians),
		targetY + safeDistance*rise,
		targetZ + horizontal*std::cos(yaw*Radians), targetX, targetY, targetZ, 0, 1, 0);
}

void AboutScene::WinterScene::DrawBackdrop(int width, int height) const
{
	glDisable(GL_DEPTH_TEST);
	glDepthMask(GL_FALSE);
	glDisable(GL_LIGHTING);
	glDisable(GL_TEXTURE_2D);
	glDisable(GL_CULL_FACE);
	glMatrixMode(GL_PROJECTION);
	glLoadIdentity();
	glOrtho(0, 1, 0, 1, -1, 1);
	glMatrixMode(GL_MODELVIEW);
	glLoadIdentity();
	glBegin(GL_QUADS);
	Color(0.20f, 0.32f, 0.49f);
	glVertex2f(0,0); glVertex2f(1,0);
	Color(0.028f, 0.062f, 0.14f);
	glVertex2f(1,1); glVertex2f(0,1);
	glEnd();
	glPointSize(width > 320 && height > 320 ? 1.8f : 1.0f);
	glEnable(GL_POINT_SMOOTH);
	glBegin(GL_POINTS);
	for (unsigned i = 1; i <= 94; ++i)
	{
		const float star = 0.30f + 0.45f*Scatter(i*11);
		Color(star*0.74f, star*0.87f, star);
		glVertex2f(Scatter(i*73), 0.16f + 0.84f*Scatter(i*111));
	}
	glEnd();
	glDisable(GL_POINT_SMOOTH);
	glDepthMask(GL_TRUE);
	glEnable(GL_DEPTH_TEST);
}

struct AboutScene::WinterScene::PickPixel
{
	int x, y;
	GLfloat closest = 1.0f;
	Object object = None;

	void Sample(Object candidate)
	{
		GLfloat depth = 1.0f;
		glReadPixels(x, y, 1, 1, GL_DEPTH_COMPONENT, GL_FLOAT, &depth);
		if (depth < closest)
		{
			closest = depth;
			object = candidate;
		}
	}
};

void AboutScene::WinterScene::DrawWorld(GLuint logo, int width, int height, PickPixel* pick) const
{
	const auto sample = [pick](Object object) { if (pick) pick->Sample(object); };
	const float treeX = characterLoaded ? CharacterTreeX : TreeX;
	const float giftX = characterLoaded ? CharacterGiftX : GiftX;
	const float giftZ = characterLoaded ? CharacterGiftZ : GiftZ;
	const GLfloat mainLight[] = {-3, 5, 6, 1};
	const GLfloat fillLight[] = {4, 3, -5, 1};
	const GLfloat ambient[] = {0.35f, 0.40f, 0.50f, 1};
	const GLfloat warm[] = {0.83f, 0.78f, 0.68f, 1};
	const GLfloat cool[] = {0.28f, 0.39f, 0.61f, 1};
	const GLfloat specular[] = {0.15f, 0.17f, 0.22f, 1};
	const GLfloat black[] = {0, 0, 0, 1};

	glEnable(GL_CULL_FACE);
	glEnable(GL_DEPTH_TEST);
	glEnable(GL_NORMALIZE);
	glDisable(GL_TEXTURE_2D);
	glDisable(GL_ALPHA_TEST);
	glDisable(GL_BLEND);
	glEnable(GL_LIGHTING);
	glEnable(GL_LIGHT0);
	glEnable(GL_LIGHT1);
	glLightModelfv(GL_LIGHT_MODEL_AMBIENT, ambient);
	glLightfv(GL_LIGHT0, GL_AMBIENT, black);
	glLightfv(GL_LIGHT0, GL_DIFFUSE, warm);
	glLightfv(GL_LIGHT0, GL_SPECULAR, specular);
	glLightfv(GL_LIGHT0, GL_POSITION, mainLight);
	glLightfv(GL_LIGHT1, GL_DIFFUSE, cool);
	glLightfv(GL_LIGHT1, GL_POSITION, fillLight);
	glEnable(GL_COLOR_MATERIAL);
	glColorMaterial(GL_FRONT_AND_BACK, GL_AMBIENT_AND_DIFFUSE);
	glMaterialfv(GL_FRONT_AND_BACK, GL_SPECULAR, specular);
	glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, black);
	glMaterialf(GL_FRONT_AND_BACK, GL_SHININESS, 28);
	glCallList(landscape);
	sample(None);

	if (!pick)
	{
		glDisable(GL_LIGHTING);
		glEnable(GL_BLEND);
		glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
		glDepthMask(GL_FALSE);
		ContactShade(treeX, TreeZ, 0.91f, 0.74f);
		ContactShade(SnowmanX, SnowmanZ, 0.53f, 0.43f);
		ContactShade(giftX, giftZ, 0.52f, 0.45f);
		if (characterLoaded)
		{
			ContactShade(CharacterX, CharacterZ, 0.49f, 0.39f);
			ContactShade(CharacterSackX, CharacterSackZ, 0.29f, 0.28f);
		}
		ContactShade(LogoX, LogoZ, 0.69f * 0.70f * 0.80f, 0.44f * 0.70f * 0.80f);
		glDepthMask(GL_TRUE);
		glDisable(GL_BLEND);
		glEnable(GL_LIGHTING);
	}
	const float pulse = 0.5f + 0.5f*std::sin((lights == 2 ? 3.7f : 1.9f)*clock);
	const float festive = season == Season::Winter ? 0.78f : 1.0f;
	const float intensity = show > 1.2f ? 0.74f + 0.24f*pulse : festive *
		(lights == 0 ? 0.18f + 0.26f*pulse : (lights == 1 ? 0.82f : 0.10f + 0.84f*pulse));
	glPushMatrix();
	glTranslatef(treeX, Ground, TreeZ);
	glScalef(TreeScale, TreeScale, TreeScale);
	tree.Draw(0, intensity);
	sample(Tree);
	const unsigned glowMode = show > 1.2f ? 1u : lights;
	if (!pick) tree.DrawLights(glowMode == 0 ? 0.65f*intensity : 1.0f, clock, glowMode, width, height);
	glPopMatrix();

	const float nod = 7.0f + std::sin(1.8f*clock)*3.3f + std::sin(react*9.0f)*react*11.0f;
	glPushMatrix();
	glTranslatef(SnowmanX, Ground, SnowmanZ);
	glRotatef(-13, 0, 1, 0);
	snowman.Draw(std::sin(clock*2.7f)*2.1f + react*3.0f, 0.0f, nod,
		-4.0f*std::sin(page*Pi) - std::sin(react*Pi)*2.0f);
	sample(Snowman);
	glTranslatef(0.02f, 0.905f, 0.450f);
	glRotatef(24, 1, 0, 0);
	glRotatef(180, 0, 1, 0);
	glScalef(1.48f, 1.48f, 1.48f);
	book.Draw();
	TurningPage(page, pick ? 0 : pageInk);
	sample(Book);
	glPopMatrix();

	if (characterLoaded)
	{
		glPushMatrix();
		glTranslatef(CharacterX, Ground, CharacterZ);
		glScalef(CharacterScale, CharacterScale, CharacterScale);
		character.DrawCharacter(WinterModel::CharacterPart::Body);
		sample(Character);
		character.DrawCharacter(WinterModel::CharacterPart::Sack);
		sample(CharacterSack);
		character.DrawCharacter(WinterModel::CharacterPart::Staff,
			0.10f + 0.05f*std::sin(clock*2.1f) + (magic > 0 ? 0.44f*std::sin(magic*Pi) : 0));
		sample(Staff);
		glPopMatrix();
	}
	else
	{
		glPushMatrix();
		glTranslatef(SackX, Ground, SackZ);
		glRotatef(22,0,1,0);
		sack.Draw();
		glPopMatrix();
	}
	glPushMatrix();
	glTranslatef(giftX, Ground, giftZ);
	glRotatef(GiftYaw,0,1,0);
	glCallList(gift);
	glTranslatef(SmallGiftX, 0, SmallGiftZ);
	glScalef(SmallGiftScale,SmallGiftScale,SmallGiftScale);
	glRotatef(52,0,1,0);
	glCallList(gift);
	glPopMatrix();
	sample(Gift);

	glPushMatrix();
	glTranslatef(treeX, StarY, TreeZ);
	glRotatef(17, 0, 1, 0);
	const GLfloat starlight[] = {0.17f + intensity*0.42f, 0.09f + intensity*0.23f, 0.025f, 1};
	glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, starlight);
	glCallList(topper);
	glPopMatrix();
	sample(Star);

	glDisable(GL_COLOR_MATERIAL);
	glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, black);
	glEnable(GL_TEXTURE_2D);
	glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
	glPushMatrix();
	glTranslatef(LogoX, LogoY, LogoZ);
	glScalef(LogoScale, LogoScale, LogoScale);
	glRotatef(17,1,0,0);
	glRotatef(logoAngle + 30.0f,0,1,0);
	glRotatef(10,0,0,1);
	glCallList(logo);
	glPopMatrix();
	sample(None);
}

void AboutScene::WinterScene::DrawSnow() const
{
	glDisable(GL_TEXTURE_2D);
	glDisable(GL_LIGHTING);
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	glEnable(GL_POINT_SMOOTH);
	glDepthMask(GL_FALSE);

	const float heading = yaw*Radians;
	const float tilt = pitch*Radians;
	const float treeX = characterLoaded ? CharacterTreeX : TreeX;
	const float glowRadius = (show >= 0 ? 0.56f : 0.38f) * StarScale;
	glBlendFunc(GL_SRC_ALPHA, GL_ONE);
	glDisable(GL_CULL_FACE);
	glBegin(GL_TRIANGLE_FAN);
	glColor4f(0.94f, 0.55f, 0.16f, show >= 0 ? 0.49f : 0.24f);
	glVertex3f(treeX, StarY, TreeZ);
	glColor4f(0.94f, 0.55f, 0.16f, 0);
	for (int i = 0; i <= 32; ++i)
	{
		const float angle = i*(2*Pi/32);
		const float u = glowRadius*std::cos(angle), v = glowRadius*std::sin(angle);
		glVertex3f(treeX + u*std::cos(heading) - v*std::sin(heading)*std::sin(tilt),
			StarY + v*std::cos(tilt),
			TreeZ - u*std::sin(heading) - v*std::cos(heading)*std::sin(tilt));
	}
	glEnd();
	if (characterLoaded)
	{
		const float x = StaffTipX, y = StaffTipY, z = StaffTipZ;
		const float power = magic > 0 ? std::sin(magic*Pi) : 0.0f;
		const float radius = 0.12f + power*0.16f;
		glBegin(GL_TRIANGLE_FAN);
		glColor4f(0.35f, 0.72f, 1.0f, 0.14f + 0.35f*power + 0.05f*std::sin(clock*2.1f));
		glVertex3f(x, y, z);
		glColor4f(0.35f, 0.72f, 1.0f, 0);
		for (int i = 0; i <= 24; ++i)
		{
			const float a = i*(2*Pi/24);
			const float u = radius*std::cos(a), v = radius*std::sin(a);
			glVertex3f(x + u*std::cos(heading) - v*std::sin(heading)*std::sin(tilt),
				y + v*std::cos(tilt), z - u*std::sin(heading) - v*std::cos(heading)*std::sin(tilt));
		}
		glEnd();
	}
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

	if (snow)
	{
		const bool reducedEffects = frameAverage > 0.036f;
		const unsigned count = reducedEffects ? 62u : 135u;
		const float extraOpacity = storm.Wind();
		const unsigned extraCount = extraOpacity > 0 ? (reducedEffects ? 54u : 200u) : 0u;
		for (unsigned group = 0; group < 3; ++group)
		{
			glPointSize(1.3f + group*0.92f);
			glBegin(GL_POINTS);
			for (unsigned i = group + 1; i < count + extraCount; i += 3)
			{
				const float y = 4.4f - std::fmod(Scatter(i*11)*4.4f +
					snowFallTime*(0.18f + Scatter(i*17)*0.43f), 4.4f);
				const float opacity = (0.44f + 0.41f*Scatter(i*31)) *
					(std::min)(1.0f, (std::min)(y, 4.4f-y)*3.0f) *
					(i < count ? 1.0f : extraOpacity);
				glColor4f(0.79f, 0.91f, 1.0f, opacity);
				const float shifted = Scatter(i*41)*8.4f + snowDrift;
				const float x = shifted - (shifted >= 8.4f ? 12.6f : 4.2f);
				const float gust = clock*2.6f + y*1.7f + Scatter(i*83)*2*Pi;
				const float spiral = 0.38f*extraOpacity;
				glVertex3f(x + 0.25f*std::sin(clock*0.62f+i) + spiral*std::sin(gust),
					y, (Scatter(i*71) - 0.5f)*6.8f + spiral*std::cos(gust));
			}
			glEnd();
		}
	}
	const auto sparkles = [](float x, float y, float z, float age, unsigned count, float spin, bool celebration)
	{
		glPointSize(3.0f);
		glBegin(GL_POINTS);
		for (unsigned i = 1; i < count; ++i)
		{
			const float a = i*2.39996f + spin;
			const float t = std::fmod(age + (celebration ? Scatter(i*8) : 0), 1.0f);
			const float r = t*(0.44f + 0.55f*Scatter(i*133));
			glColor4f(1, 0.78f, 0.38f, 0.9f*(1-t));
			glVertex3f(x + r*std::cos(a), y + t*(1.0f - 0.8f*t)*Scatter(i*17),
				z + r*std::sin(a));
		}
		glEnd();
	};
	if (show >= 0 || season == Season::NewYear)
		sparkles(treeX, StarY, TreeZ, std::fmod(clock*0.78f, 1.0f), 46, clock*0.37f, true);
	else if (burst > 0)
		sparkles(characterLoaded ? CharacterGiftX : GiftX, 0.45f, characterLoaded ? CharacterGiftZ : GiftZ,
			1.0f-burst, 26, clock*0.37f, false);
	glDepthMask(GL_TRUE);
}

void AboutScene::WinterScene::DrawScreenSnow(int width, int height) const
{
	if (!snow && settledSnow <= 0.0f) return;
	glPushAttrib(GL_ENABLE_BIT | GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_CURRENT_BIT | GL_POINT_BIT);
	glDisable(GL_DEPTH_TEST);
	glDisable(GL_LIGHTING);
	glDisable(GL_TEXTURE_2D);
	glDisable(GL_CULL_FACE);
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	glDepthMask(GL_FALSE);
	glMatrixMode(GL_PROJECTION);
	glPushMatrix();
	glLoadIdentity();
	glOrtho(0, width, 0, height, -1, 1);
	glMatrixMode(GL_MODELVIEW);
	glPushMatrix();
	glLoadIdentity();

	const float scale = std::clamp(height/450.0f, 0.45f, 2.0f);
	const bool reducedEffects = frameAverage > 0.036f;
	if (snow)
	{
		// A foreground layer stays in the viewport when the world-space flakes recede.
		const unsigned count = reducedEffects ? 46u : 111u;
		const float extraOpacity = storm.Wind();
		const unsigned extraCount = extraOpacity > 0 ? (reducedEffects ? 72u : 310u) : 0u;
		glEnable(GL_POINT_SMOOTH);
		for (unsigned group = 0; group < 3; ++group)
		{
			glPointSize((1.0f + group*0.68f)*scale);
			glBegin(GL_POINTS);
			for (unsigned i = group + 1; i <= count + extraCount; i += 3)
			{
				const float fall = Scatter(i*269) + snowFallTime*(0.075f + 0.12f*Scatter(i*283));
				const float gust = clock*2.6f + std::fmod(fall, 1.0f)*7 + Scatter(i*331)*2*Pi;
				const float y = 1.0f - std::fmod(1.0f + fall + 0.018f*extraOpacity*std::cos(gust), 1.0f);
				const float x = std::fmod(1.0f + Scatter(i*307) + 0.028f*snowFallTime + snowDrift/8.4f +
					0.055f*extraOpacity*std::sin(gust), 1.0f);
				const float edge = (std::min)({x, 1.0f-x, y, 1.0f-y});
				const float alpha = (0.25f + 0.35f*Scatter(i*313)) *
					(std::min)(1.0f, 24.0f*edge) * (i <= count ? 1.0f : extraOpacity);
				glColor4f(0.82f, 0.92f, 1.0f, alpha);
				glVertex2f(x*width, y*height);
			}
			glEnd();
		}
	}

	const unsigned count = settledSnow > 0.0f ? (reducedEffects ? 22u : 60u) : 0u;
	for (unsigned i = 1; i <= count; ++i)
	{
		const float age = std::clamp((settledSnow - 0.82f*Scatter(i*271))*4.0f, 0.0f, 1.0f);
		if (age == 0) continue;
		float x = Scatter(i*47), y = Scatter(i*79);
		// Bias most deposits towards the edge and leave a clearer centre.
		if (i % 3 != 0)
		{
			if (i % 2 == 0) x = x < 0.5f ? x*0.43f : 1.0f - (1.0f-x)*0.43f;
			else y = y < 0.5f ? y*0.43f : 1.0f - (1.0f-y)*0.43f;
		}
		x *= width; y *= height;
		const float radius = (2.1f + 7.5f*Scatter(i*139))*scale;
		const float alpha = age*(0.30f + 0.30f*Scatter(i*29));
		glBegin(GL_TRIANGLE_FAN);
		glColor4f(0.86f, 0.95f, 1.0f, alpha);
		glVertex2f(x, y);
		glColor4f(0.86f, 0.95f, 1.0f, 0);
		for (int edge = 0; edge <= 12; ++edge)
		{
			const float angle = edge*(2*Pi/12);
			const float reach = (edge % 2 ? 0.62f : 1.0f)*radius;
			glVertex2f(x + reach*std::cos(angle), y + reach*std::sin(angle));
		}
		glEnd();
	}
	glPopMatrix();
	glMatrixMode(GL_PROJECTION);
	glPopMatrix();
	glMatrixMode(GL_MODELVIEW);
	glPopAttrib();
}

struct AboutScene::WinterScene::FrostJob
{
	std::atomic_bool cancelled{false}, ready{false};
	FrostPattern map;
	bool success = false;
	double extent = FrostReferenceExtent;
	unsigned milliseconds = 0;
	int width = 0, height = 0;
	unsigned cycle = 0;
	double notBefore = 0;
};

void AboutScene::WinterScene::ResetFrost()
{
	if (frostJob) frostJob->cancelled.store(true, std::memory_order_relaxed);
	frostJob.reset();
	frost = {};
	frostDrawn = frostDisabled = false;
	frostResumeTime = frostReadyTime = -1;
	frostTextureDirty = true;
	frostFirstSeen = false;
	++frostCycle;
	frostPreparationMilliseconds = frostEstimationMilliseconds = 0;
	frostFullGenerations = frostAlphaPasses = frostUploads = 0;
	frostFirstCoverage = frostMaxGrowthIncrease = frostFirstMilliseconds = frostPreviousCoverage = 0;
	frostDiscarded = frostAdoptions = frostUncovered = 0;
}

void AboutScene::WinterScene::PrepareFrost(int width, int height)
{
	if (frostDisabled) return;
	if (frost.Empty() && storm.elapsed > FrostLatestReady)
	{
		// With less than two seconds of growth left, skip this layer rather
		// than reveal an almost completed pattern. Wind and thaw are unaffected.
		if (frostJob) frostJob->cancelled.store(true, std::memory_order_relaxed);
		frostJob.reset();
		frostDisabled = true;
		return;
	}
	const double aspect = static_cast<double>(width)/height;
	if (!frostTextureLimit) glGetIntegerv(GL_MAX_TEXTURE_SIZE, &frostTextureLimit);
	if (frostTextureLimit < 64) { frostDisabled = true; return; }
	const int shortLimit = frostReduced ? 450 : FrostReferenceHeight;
	int allowedPowerOfTwo = 1;
	while (allowedPowerOfTwo <= frostTextureLimit/2) allowedPowerOfTwo *= 2;
	const int longLimit = (std::min)(allowedPowerOfTwo, frostReduced ? 800 : FrostReferenceWidth);
	const double scale = (std::min)(static_cast<double>(shortLimit)/(std::min)(width, height),
		static_cast<double>(longLimit)/(std::max)(width, height));
	const int w = (std::max)(1, static_cast<int>(std::lround(width*scale)));
	const int h = (std::max)(1, static_cast<int>(std::lround(height*scale)));
	if (frostJob)
	{
		const bool requested = frostJob->cycle == frostCycle && frostJob->width == w && frostJob->height == h;
		if (!requested) frostJob->cancelled.store(true, std::memory_order_relaxed);
		if (!frostJob->ready.load(std::memory_order_acquire)) return;
		const bool current = requested && !frostJob->cancelled.load(std::memory_order_relaxed);
		if (current && clock < frostJob->notBefore) return;
		frostFullGenerations += frostJob->map.FullGenerations();
		if (current && frostJob->success)
		{
			const bool firstMap = frost.Empty();
			frost = std::move(frostJob->map);
			frostExtent = frostJob->extent;
			frostPreparationMilliseconds = frostJob->milliseconds;
			frostEstimationMilliseconds += frost.EstimationMilliseconds();
			if (firstMap) frostReadyTime = (std::max)(static_cast<double>(FrostStartSeconds), storm.elapsed);
			if (frostResumeTime >= 0) frost.Resume(frostResumeTime);
			frostTextureDirty = true;
			++frostAdoptions;
		}
		else if (current && frost.Empty()) frostDisabled = true;
		else if (!current) ++frostDiscarded;
		frostJob.reset();
	}
	if (frostDisabled || (!frost.Empty() && frost.Width() == w && frost.Height() == h)) return;

	try
	{
		auto job = std::make_shared<FrostJob>();
		job->extent = frostExtent;
		job->width = w; job->height = h; job->cycle = frostCycle;
		job->notBefore = clock+testFrostDelay/1000.0;
		const auto seed = frostSeed;
		const bool calibrate = frost.Empty() && frostCalibrate && aspect >= 1.15 && aspect <= 2.1;
		// The worker owns its result, never the window or any OpenGL object. A
		// cancelled resize or closed About window cannot publish a stale map.
		std::thread([job, seed, w, h, calibrate]() {
			const auto start = std::chrono::steady_clock::now();
			try
			{
				job->success = calibrate ? job->map.GenerateVariable(seed, w, h, job->extent, &job->cancelled) :
					job->map.Generate(seed, w, h, job->extent, &job->cancelled);
			}
			catch (const std::bad_alloc&) { job->success = false; }
			job->milliseconds = static_cast<unsigned>(std::chrono::duration_cast<std::chrono::milliseconds>(
				std::chrono::steady_clock::now()-start).count());
			job->ready.store(true, std::memory_order_release);
		}).detach();
		frostJob = std::move(job);
	}
	catch (const std::exception&) { if (frost.Empty()) frostDisabled = true; }
}

void AboutScene::WinterScene::DrawFrost(int width, int height, float seconds)
{
	frostDrawn = false;
	if (storm.Clean() || frostDisabled) return;
	if (seconds > 0) PrepareFrost(width, height);
	if (frost.Empty()) return;
	if (frost.Draw(FrostGrowthTime(storm.elapsed, frostReadyTime)))
	{
		++frostAlphaPasses;
		frostTextureDirty = true;
	}
	if (!frost.Visible()) return;
	glPushAttrib(GL_ENABLE_BIT | GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_CURRENT_BIT | GL_TRANSFORM_BIT | GL_TEXTURE_BIT);
	glPushClientAttrib(GL_CLIENT_PIXEL_STORE_BIT);
	glDisable(GL_DEPTH_TEST);
	glDisable(GL_LIGHTING);
	glDisable(GL_CULL_FACE);
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	glDepthMask(GL_FALSE);
	glEnable(GL_TEXTURE_2D);
	if (!frostTexture) glGenTextures(1, &frostTexture);
	glBindTexture(GL_TEXTURE_2D, frostTexture);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP);
	glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
	const auto powerOfTwo = [](int value) { int n = 1; while (n < value) n *= 2; return n; };
	const int tw = powerOfTwo(frost.Width()), th = powerOfTwo(frost.Height());
	if (tw != frostTextureWidth || th != frostTextureHeight)
	{
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, tw, th, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
		frostTextureWidth = tw; frostTextureHeight = th;
		frostTextureDirty = true;
	}
	if (frostTextureDirty)
	{
		glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
		glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
		glPixelStorei(GL_UNPACK_SKIP_ROWS, 0);
		glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
		glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, frost.Width(), frost.Height(), GL_RGBA, GL_UNSIGNED_BYTE, frost.Pixels().data());
		frostTextureDirty = false;
		++frostUploads;
	}
	if (frostTexture && glGetError() == GL_NO_ERROR)
	{
		glMatrixMode(GL_PROJECTION);
		glPushMatrix(); glLoadIdentity(); glOrtho(0, width, 0, height, -1, 1);
		glMatrixMode(GL_MODELVIEW);
		glPushMatrix(); glLoadIdentity();
		const float u0 = 0.5f/tw, v0 = 0.5f/th;
		const float u1 = (frost.Width()-0.5f)/tw, v1 = (frost.Height()-0.5f)/th;
		// Uniform cover scaling clips the old texture at the viewport boundary.
		// The pending map must never expose an unpainted strip or stretch a plume.
		const auto quad = FrostCoverQuad(width, height, frost.Width(), frost.Height());
		const float x0 = static_cast<float>(quad.left), x1 = static_cast<float>(quad.right);
		const float y0 = static_cast<float>(quad.bottom), y1 = static_cast<float>(quad.top);
		frostUncovered = static_cast<unsigned>(100*std::ceil((std::max)({0.0, quad.left, quad.bottom,
			width-quad.right, height-quad.top})));
		glColor4f(1, 1, 1, 1);
		glBegin(GL_QUADS);
		glTexCoord2f(u0, v1); glVertex2f(x0, y0);
		glTexCoord2f(u1, v1); glVertex2f(x1, y0);
		glTexCoord2f(u1, v0); glVertex2f(x1, y1);
		glTexCoord2f(u0, v0); glVertex2f(x0, y1);
		glEnd();
		glPopMatrix(); glMatrixMode(GL_PROJECTION); glPopMatrix();
		frostDrawn = true;
		const unsigned coverage = static_cast<unsigned>(frost.Coverage()*100+0.5);
		if (!frostFirstSeen)
		{
			frostFirstSeen = true;
			frostFirstCoverage = coverage;
			frostFirstMilliseconds = StormMilliseconds();
		}
		if (storm.elapsed <= FrostFullSeconds && coverage > frostPreviousCoverage)
			frostMaxGrowthIncrease = (std::max)(frostMaxGrowthIncrease, coverage-frostPreviousCoverage);
		frostPreviousCoverage = coverage;
	}
	else frostDisabled = true;
	glPopClientAttrib();
	glPopAttrib();
}

void AboutScene::WinterScene::Draw(int width, int height, GLuint logo, float seconds, int pickX, int pickY)
{
	idle += seconds;
	clock += seconds;
	const float wind = storm.Wind();
	snowFallTime += seconds*(1.0f + 2.1f*wind);
	snowDrift = std::fmod(snowDrift + seconds*4.5f*wind, 8.4f);
	settledSnow = std::clamp(settledSnow + seconds*(storm.Active() ? 1.0f : -0.95f), 0.0f, 1.0f);
	// The hosted input checks hold only the storm phase. Camera movement,
	// frame presentation and background work still run normally.
	storm.Advance(seconds, testHoldFrostPeak);
	if (storm.Clean() && (frostJob || !frost.Empty() || frostDrawn)) ResetFrost();
	react = (std::max)(0.0f, react - 0.8f*seconds);
	burst = (std::max)(0.0f, burst - 0.65f*seconds);
	page = (std::max)(0.0f, page - 1.4f*seconds);
	magic = AdvanceStaffGlow(magic, seconds);
	if (seconds > 0) frameAverage += (seconds - frameAverage)*0.025f;
	if (show >= 0)
	{
		show += seconds;
		if (show > 8.8f) show = -1.0f;
	}
	const float slow = show >= 0 ? std::clamp(std::abs(show - 4.0f)*0.29f, 0.12f, 1.0f) : 1.0f;
	logoAngle = std::fmod(logoAngle + 29.0f*slow*seconds, 360.0f);
	if (orbit && idle > 5.0f) yaw = std::fmod(yaw + 4.0f*seconds, 360.0f);
	distance += (zoomTarget - distance)*(1.0f - std::exp(-12.0f*seconds));

	glPushAttrib(GL_ALL_ATTRIB_BITS);
	glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
	if (pickX >= 0 && pickY >= 0 && pickX < width && pickY < height)
	{
		// Render the same opaque and alpha-tested geometry into one depth pixel.
		// Landscape and logo participate in occlusion. Glows and snow do not.
		PickPixel pick{pickX, height - 1 - pickY};
		glPushAttrib(GL_ALL_ATTRIB_BITS);
		glEnable(GL_SCISSOR_TEST);
		glScissor(pick.x, pick.y, 1, 1);
		glDepthMask(GL_TRUE);
		glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
		glClear(GL_DEPTH_BUFFER_BIT);
		SetCamera(width, height);
		DrawWorld(logo, width, height, &pick);
		glPopAttrib();
		Click(pick.object);
	}
	glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
	DrawBackdrop(width, height);
	SetCamera(width, height);
	DrawWorld(logo, width, height);
	DrawSnow();
	DrawScreenSnow(width, height);
	DrawFrost(width, height, seconds);
	glPopAttrib();
}

void AboutScene::WinterScene::Click(Object object)
{
	idle = 0;
	lastPicked = object;
	switch (lastPicked)
	{
	case Tree: lights = (lights + 1) % 3; break;
	case Snowman: react = 1.0f; break;
	case Book: page = 1.0f; break;
	case Gift: burst = 1.0f; break;
	case Star: show = 0.0f; break;
	case Character:
	case Staff:
		if (snow && !storm.Active())
		{
			if (storm.Clean())
			{
				frostSeed = testFrostSeed ? testFrostSeed : GetTickCount() ^ (++launchCount*0x9e3779b9u) ^ GetCurrentProcessId();
				ResetFrost();
				frostCalibrate = !testFrostSeed || testFrostVariable;
				frostExtent = frostCalibrate ? FrostExtent(frostSeed) : FrostReferenceExtent;
				frostReduced = softwareFrost || frameAverage > 0.036f;
			}
			else
			{
				frostResumeTime = frost.Empty() ? storm.elapsed : frost.LastTime();
				if (!frost.Empty()) frost.ResumeVisible();
				frostReadyTime = FrostStartSeconds;
				frostTextureDirty = true;
			}
			storm.Start();
		}
		if (magic == 0) magic = 1;
		break;
	default: break;
	}
}

float AboutScene::WinterScene::GreetingOpacity() const
{
	return std::clamp((std::min)(show - 2.0f, 8.75f - show), 0.0f, 1.0f);
}

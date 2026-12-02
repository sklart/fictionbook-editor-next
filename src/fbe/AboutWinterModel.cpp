#include "stdafx.h"
#include <gl/gl.h>
#include <gl/glu.h>
#include <gdiplus.h>
#include <zlib.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include "AboutWinterModel.h"

namespace
{
	constexpr size_t MaxModelBytes = 8*1024*1024;
	constexpr uint32_t CompressedModel = 0x315A5741; // AWZ1
	constexpr uint32_t LightSignature = 0x314C5741; // AWL1
	constexpr GLfloat BulbColors[][3] = {{1, 0.19f, 0.12f}, {1, 0.73f, 0.28f},
		{0.20f, 0.71f, 1}, {0.24f, 1, 0.45f}};
	static_assert(sizeof(AboutScene::TreeLight) == 16);

	struct Vertex
	{
		float position[3], normal[3], uv[2];
		GLubyte rgba[4];
	};
	static_assert(sizeof(Vertex) == 36);

	struct MeshPart
	{
		uint32_t vertices, indices, texture, flags;
		float cutoff;
	};
	static_assert(sizeof(MeshPart) == 20);

	enum MeshFlags : uint32_t
	{
		Mask = 1, DoubleSided = 2, Bulb = 4, Scarf = 8, Head = 16, LeftArm = 32, RightArm = 64,
		CharacterObjectMask = 1536, LegacyMotion = 2048
	};

	struct Bytes
	{
		const unsigned char* data;
		size_t size;
	};

	class ImageDecoderSession
	{
	public:
		ImageDecoderSession()
		{
			Gdiplus::GdiplusStartupInput input;
			if (Gdiplus::GdiplusStartup(&token, &input, nullptr) != Gdiplus::Ok) token = 0;
		}
		~ImageDecoderSession() { if (token) Gdiplus::GdiplusShutdown(token); }
		explicit operator bool() const { return token != 0; }
	private:
		ULONG_PTR token = 0;
	};

	class Reader
	{
	public:
		Reader(const void* bytes, size_t size) : remaining{static_cast<const unsigned char*>(bytes), size} {}
		Bytes Take(size_t size)
		{
			if (size > remaining.size) return {};
			const Bytes result{remaining.data, size};
			remaining.data += size;
			remaining.size -= size;
			return result;
		}
		template<typename T> bool Read(T& value)
		{
			const auto bytes = Take(sizeof(value));
			if (!bytes.data) return false;
			std::memcpy(&value, bytes.data, sizeof(value));
			return true;
		}
		bool Empty() const { return remaining.size == 0; }
	private:
		Bytes remaining;
	};

	bool ReadHeader(Reader& reader, uint32_t& images, uint32_t& parts)
	{
		uint32_t signature = 0;
		return reader.Read(signature) && signature == 0x314D5741 &&
			reader.Read(images) && images <= 8 &&
			reader.Read(parts) && parts > 0 && parts <= 32;
	}

	bool ReadLights(Reader& reader, std::vector<AboutScene::TreeLight>* lights)
	{
		if (reader.Empty()) return true;
		uint32_t signature = 0, count = 0;
		if (!reader.Read(signature) || signature != LightSignature || !reader.Read(count) || count > 512 || !count)
			return false;
		for (uint32_t i = 0; i < count; ++i)
		{
			AboutScene::TreeLight light{};
			if (!reader.Read(light) || light.color >= _countof(BulbColors)) return false;
			for (const float position : light.position)
				if (!std::isfinite(position) || std::abs(position) > 20.0f) return false;
			if (lights) lights->push_back(light);
		}
		return reader.Empty();
	}

	Bytes ReadImage(Reader& reader)
	{
		uint32_t length = 0;
		if (!reader.Read(length) || length < 33 || length > 4*1024*1024) return {};
		const auto image = reader.Take(length);
		const unsigned char pngSignature[] = {137, 80, 78, 71, 13, 10, 26, 10};
		if (!image.data || std::memcmp(image.data, pngSignature, sizeof(pngSignature)) != 0)
			return {};
		return image;
	}

	bool ReadPart(Reader& reader, uint32_t textures, MeshPart& part, Bytes& vertices, Bytes& indices)
	{
		if (!reader.Read(part) || part.vertices < 3 || part.vertices > 65535 ||
			part.indices < 3 || part.indices > 300000 || part.indices % 3 ||
			part.texture > textures || (part.flags & ~4095u) ||
			(part.flags & CharacterObjectMask) == CharacterObjectMask ||
			((part.flags & LegacyMotion) && (part.flags & CharacterObjectMask)) ||
			!std::isfinite(part.cutoff) || part.cutoff < 0 || part.cutoff > 1)
			return false;
		vertices = reader.Take(part.vertices * sizeof(Vertex));
		indices = reader.Take(part.indices * sizeof(uint16_t));
		return vertices.data && indices.data;
	}

	bool UploadTexture(Bytes image, GLuint& texture)
	{
		CComPtr<IStream> stream;
		if (FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &stream))) return false;
		ULONG written = 0;
		const auto length = static_cast<ULONG>(image.size);
		if (FAILED(stream->Write(image.data, length, &written)) || written != length ||
			FAILED(stream->Seek(LARGE_INTEGER{}, STREAM_SEEK_SET, nullptr))) return false;
		Gdiplus::Bitmap bitmap(stream, FALSE);
		const auto width = static_cast<int>(bitmap.GetWidth());
		const auto height = static_cast<int>(bitmap.GetHeight());
		if (bitmap.GetLastStatus() != Gdiplus::Ok || width < 1 || height < 1 ||
			width > 2048 || height > 2048 || (width & (width - 1)) || (height & (height - 1)))
			return false;
		std::vector<GLubyte> rgba(static_cast<size_t>(width)*height*4);
		Gdiplus::BitmapData pixels{};
		const Gdiplus::Rect area(0, 0, width, height);
		if (bitmap.LockBits(&area, Gdiplus::ImageLockModeRead, PixelFormat32bppARGB, &pixels) != Gdiplus::Ok)
			return false;
		for (int y = 0; y < height; ++y)
		{
			const auto* row = static_cast<const GLubyte*>(pixels.Scan0) + y*pixels.Stride;
			auto* dst = rgba.data() + static_cast<size_t>(width)*y*4;
			for (int x = 0; x < width; ++x, row += 4, dst += 4)
			{
				dst[0] = row[2]; dst[1] = row[1]; dst[2] = row[0]; dst[3] = row[3];
			}
		}
		bitmap.UnlockBits(&pixels);
		glGenTextures(1, &texture);
		if (!texture) return false;
		glBindTexture(GL_TEXTURE_2D, texture);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		return gluBuild2DMipmaps(GL_TEXTURE_2D, GL_RGBA, width, height, GL_RGBA,
			GL_UNSIGNED_BYTE, rgba.data()) == 0 && glGetError() == GL_NO_ERROR;
	}

	void DrawMesh(const std::vector<Vertex>& vertices, const std::vector<uint16_t>& indices)
	{
		glPushClientAttrib(GL_CLIENT_VERTEX_ARRAY_BIT);
		glEnableClientState(GL_VERTEX_ARRAY);
		glEnableClientState(GL_NORMAL_ARRAY);
		glEnableClientState(GL_TEXTURE_COORD_ARRAY);
		glEnableClientState(GL_COLOR_ARRAY);
		const auto& vertex = vertices.front();
		glVertexPointer(3, GL_FLOAT, sizeof(Vertex), vertex.position);
		glNormalPointer(GL_FLOAT, sizeof(Vertex), vertex.normal);
		glTexCoordPointer(2, GL_FLOAT, sizeof(Vertex), vertex.uv);
		glColorPointer(4, GL_UNSIGNED_BYTE, sizeof(Vertex), vertex.rgba);
		glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(indices.size()), GL_UNSIGNED_SHORT, indices.data());
		glPopClientAttrib();
	}

}

bool AboutScene::WinterModel::Validate(const void* bytes, size_t size)
{
	if (!bytes || size < 12 || size > MaxModelBytes) return false;
	Reader reader(bytes, size);
	uint32_t images = 0, partCount = 0;
	if (!ReadHeader(reader, images, partCount)) return false;
	for (uint32_t i = 0; i < images; ++i)
		if (!ReadImage(reader).data) return false;
	for (uint32_t i = 0; i < partCount; ++i)
	{
		MeshPart part{};
		Bytes vertices{}, indices{};
		if (!ReadPart(reader, images, part, vertices, indices)) return false;
		Reader vertexReader(vertices.data, vertices.size);
		Reader indexReader(indices.data, indices.size);
		Vertex vertex{};
		uint16_t index = 0;
		while (vertexReader.Read(vertex))
		{
			for (float value : vertex.position)
				if (!std::isfinite(value) || std::abs(value) > 20.0f) return false;
			for (float value : vertex.normal)
				if (!std::isfinite(value) || std::abs(value) > 1.01f) return false;
			for (float value : vertex.uv)
				if (!std::isfinite(value) || std::abs(value) > 100.0f) return false;
		}
		while (indexReader.Read(index))
			if (index >= part.vertices) return false;
	}
	return ReadLights(reader, nullptr);
}

bool AboutScene::WinterModel::Load(HINSTANCE instance, int resourceId)
{
	const HRSRC resource = FindResourceW(instance, MAKEINTRESOURCEW(resourceId), RT_RCDATA);
	if (!resource) return false;
	const auto size = SizeofResource(instance, resource);
	const auto* bytes = LockResource(LoadResource(instance, resource));
	if (!bytes || size < 12 || size > MaxModelBytes) return false;
	Reader packaged(bytes, size);
	uint32_t signature = 0;
	packaged.Read(signature);
	std::vector<unsigned char> unpacked;
	if (signature == CompressedModel)
	{
		uint32_t unpackedSize = 0;
		if (!packaged.Read(unpackedSize) || unpackedSize < 12 || unpackedSize > MaxModelBytes) return false;
		uLong sourceSize = size - 8;
		const auto compressed = packaged.Take(sourceSize);
		unpacked.resize(unpackedSize);
		uLongf outputSize = unpackedSize;
		if (uncompress2(unpacked.data(), &outputSize, compressed.data, &sourceSize) != Z_OK ||
			outputSize != unpackedSize || sourceSize != compressed.size)
			return false;
	}
	const auto* model = unpacked.empty() ? bytes : unpacked.data();
	const auto modelSize = unpacked.empty() ? size : unpacked.size();
	if (!Validate(model, modelSize)) return false;

	Reader reader(model, modelSize);
	uint32_t images = 0, partCount = 0;
	ReadHeader(reader, images, partCount);
	const ImageDecoderSession decoder;
	if (images && !decoder) return false;
	for (uint32_t i = 0; i < images; ++i)
		if (!UploadTexture(ReadImage(reader), textures[i])) return false;

	parts.reserve(partCount);
	bool success = true;
	for (uint32_t i = 0; i < partCount; ++i)
	{
		MeshPart part{};
		Bytes vertexBytes{}, indexBytes{};
		ReadPart(reader, images, part, vertexBytes, indexBytes);
		// The RC payload is byte-aligned; copy into arrays before handing it to the GL driver.
		std::vector<Vertex> vertices(part.vertices);
		std::vector<uint16_t> indices(part.indices);
		std::memcpy(vertices.data(), vertexBytes.data, vertexBytes.size);
		std::memcpy(indices.data(), indexBytes.data, indexBytes.size);
		const GLuint texture = part.texture ? textures[part.texture - 1] : 0;
		const auto geometry = glGenLists(1);
		if (!geometry)
		{
			success = false;
			break;
		}
		glNewList(geometry, GL_COMPILE);
		DrawMesh(vertices, indices);
		glEndList();
		parts.push_back({geometry, texture, part.flags, part.cutoff});
	}
	return success && ReadLights(reader, &lights) && glGetError() == GL_NO_ERROR;
}

void AboutScene::WinterModel::Draw(float scarfAngle, float bulbGlow, float headAngle, float armAngle) const
{
	DrawParts(scarfAngle, bulbGlow, headAngle, armAngle, nullptr);
}

void AboutScene::WinterModel::DrawCharacter(CharacterPart object, float glow) const
{
	DrawParts(0, glow, 0, 0, &object);
}

void AboutScene::WinterModel::DrawParts(float scarfAngle, float bulbGlow, float headAngle, float armAngle,
	const CharacterPart* object) const
{
	glPushAttrib(GL_ENABLE_BIT | GL_LIGHTING_BIT | GL_TEXTURE_BIT | GL_COLOR_BUFFER_BIT | GL_CURRENT_BIT);
	glEnable(GL_COLOR_MATERIAL);
	glColorMaterial(GL_FRONT_AND_BACK, GL_AMBIENT_AND_DIFFUSE);
	for (const auto& part : parts)
	{
		if (object && (part.flags & CharacterObjectMask) != static_cast<uint32_t>(*object)) continue;
		if (part.texture)
		{
			glEnable(GL_TEXTURE_2D);
			glBindTexture(GL_TEXTURE_2D, part.texture);
		}
		else glDisable(GL_TEXTURE_2D);
		if (part.flags & Mask)
		{
			glEnable(GL_ALPHA_TEST);
			glAlphaFunc(GL_GEQUAL, part.cutoff);
		}
		else glDisable(GL_ALPHA_TEST);
		if (part.flags & DoubleSided) glDisable(GL_CULL_FACE);
		else glEnable(GL_CULL_FACE);
		glLightModeli(GL_LIGHT_MODEL_TWO_SIDE, (part.flags & DoubleSided) ? GL_TRUE : GL_FALSE);
		const float glow = (part.flags & Bulb) ? bulbGlow : 0.0f;
		const auto& color = BulbColors[(part.flags >> 7) & 3];
		const GLfloat emission[] = {glow*color[0], glow*color[1], glow*color[2], 1};
		glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, emission);
		if (object)
		{
			// AWM shares the atlas between the body and sack. The staff faces
			// use the colour slot for the fixed-function metallic and ice finishes.
			const unsigned finish = (part.flags >> 7) & 3;
			constexpr GLfloat gloss[] = {0.06f, 0.34f, 0.21f, 0.18f};
			constexpr GLfloat shininess[] = {12, 46, 58, 25};
			const GLfloat specular[] = {gloss[finish]*0.79f, gloss[finish]*0.91f, gloss[finish], 1};
			const float icyGlow = finish == 2 ? bulbGlow : 0.0f;
			const GLfloat ice[] = {0.28f*icyGlow, 0.60f*icyGlow, icyGlow, 1};
			glMaterialfv(GL_FRONT_AND_BACK, GL_SPECULAR, specular);
			glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, ice);
			glMaterialf(GL_FRONT_AND_BACK, GL_SHININESS, shininess[finish]);
		}
		const bool moves = (part.flags & (Scarf | Head | RightArm)) != 0;
		if (moves) glPushMatrix();
		if (part.flags & Scarf)
		{
			glTranslatef(0, 0.9f, 0);
			glRotatef(scarfAngle, 0, 0, 1);
			glTranslatef(0, -0.9f, 0);
		}
		if (part.flags & Head)
		{
			glTranslatef(0, 1.15f, 0);
			glRotatef(headAngle, 1, 0, 0);
			glTranslatef(0, -1.15f, 0);
		}
		if (part.flags & RightArm)
		{
			glTranslatef(0.203f, 0.924f, -0.012f);
			glRotatef(armAngle, 1, 0, 0);
			glTranslatef(-0.203f, -0.924f, 0.012f);
		}
		glCallList(part.geometry);
		if (moves) glPopMatrix();
	}
	glPopAttrib();
}

void AboutScene::WinterModel::DrawLights(float brightness, float clock, unsigned mode, int width, int height) const
{
	if (lights.empty()) return;
	GLfloat view[16]{};
	glGetFloatv(GL_MODELVIEW_MATRIX, view);
	// Bias the glow toward the camera just enough to clear the lamp's own surface.
	// The tree still occludes bulbs on the opposite side.
	constexpr float bias = 0.019f;
	const float diameter = std::clamp(static_cast<float>((std::min)(width, height))*0.0085f, 1.7f, 6.0f);
	float intensity[4]{};
	for (unsigned group = 0; group < _countof(intensity); ++group)
	{
		const float pulse = 0.5f + 0.5f*std::sin(clock*4.5f + group*1.5708f);
		intensity[group] = mode == 2 ? 0.10f + 0.90f*pulse*pulse : brightness;
	}
	glPushAttrib(GL_ENABLE_BIT | GL_DEPTH_BUFFER_BIT | GL_COLOR_BUFFER_BIT | GL_POINT_BIT | GL_CURRENT_BIT);
	glDisable(GL_TEXTURE_2D);
	glDisable(GL_LIGHTING);
	glDisable(GL_ALPHA_TEST);
	glEnable(GL_BLEND);
	glEnable(GL_POINT_SMOOTH);
	glDepthMask(GL_FALSE);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE);
	for (int layer = 0; layer < 2; ++layer)
	{
		glPointSize(diameter*(layer == 0 ? 1.65f : 0.60f));
		glBegin(GL_POINTS);
		for (const auto& light : lights)
		{
			const auto& color = BulbColors[light.color];
			glColor4f(color[0], color[1], color[2], intensity[light.color]*(layer == 0 ? 0.16f : 0.74f));
			glVertex3f(light.position[0] + bias*view[2], light.position[1] + bias*view[6], light.position[2] + bias*view[10]);
		}
		glEnd();
	}
	glPopAttrib();
}

void AboutScene::WinterModel::Release()
{
	for (const auto& part : parts)
		if (part.geometry) glDeleteLists(part.geometry, 1);
	glDeleteTextures(static_cast<GLsizei>(textures.size()), textures.data());
	Forget();
}

void AboutScene::WinterModel::Forget()
{
	parts.clear();
	lights.clear();
	textures.fill(0);
}

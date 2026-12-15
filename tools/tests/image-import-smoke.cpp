#include "../../src/fbe/stdafx.h"
#include "../../src/fbe/ImageImport.h"
#include "../../src/fbe/RuntimeLocalization.h"

#include <fstream>
#include <algorithm>
#include <iostream>
#include <cmath>
#include <icm.h>
#include <webp/decode.h>
#include <webp/encode.h>
#include <webp/mux.h>
#define OPJ_STATIC
#include <openjpeg-2.5/openjpeg.h>
#define LIBHEIF_STATIC_BUILD
#include <libheif/heif.h>

CAppModule _Module;

// The importer only uses this API to obtain a translated diagnostic string.
// The smoke binary intentionally exercises the English fallback path.
int FbeLoadRuntimeString(UINT, wchar_t*, int) { return 0; }
CString FbeLoadRuntimeString(UINT, LPCWSTR fallback) { return CString(fallback ? fallback : L""); }
CString FbeLoadRuntimeStringByKey(LPCWSTR, LPCWSTR fallback) { return CString(fallback ? fallback : L""); }
bool FbeIsRuntimeLocaleInstalled(LPCWSTR) { return false; }
void FbePublishRuntimeLocaleName(LPCWSTR) {}
void FbeResetRuntimeLocalization() {}

namespace StartupTrace {
void Event(const wchar_t*, const wchar_t*, const wchar_t*) {}
void HResult(const wchar_t*, const wchar_t*, HRESULT, const wchar_t*) {}
}

static bool ReadFile(const wchar_t* path, std::vector<BYTE>& bytes)
{
	std::ifstream stream(path, std::ios::binary);
	if (!stream) return false;
	bytes.assign(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
	return true;
}

static bool HasPngMagic(const std::vector<BYTE>& bytes)
{
	static const BYTE magic[] = { 0x89, 'P', 'N', 'G', 0x0d, 0x0a, 0x1a, 0x0a };
	return bytes.size() >= sizeof(magic) && memcmp(bytes.data(), magic, sizeof(magic)) == 0;
}

static bool HasJpegMagic(const std::vector<BYTE>& bytes)
{
	return bytes.size() >= 3 && bytes[0] == 0xff && bytes[1] == 0xd8 && bytes[2] == 0xff;
}

static bool OutputHasTransparentPixel(const std::vector<BYTE>& bytes)
{
	HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes.size());
	if (!memory) return false;
	void* raw = GlobalLock(memory);
	if (!raw) { GlobalFree(memory); return false; }
	memcpy(raw, bytes.data(), bytes.size()); GlobalUnlock(memory);
	CComPtr<IStream> stream;
	if (FAILED(CreateStreamOnHGlobal(memory, TRUE, &stream))) { GlobalFree(memory); return false; }
	Gdiplus::Image image(stream);
	if (image.GetLastStatus() != Gdiplus::Ok) return false;
	Gdiplus::Bitmap bitmap(image.GetWidth(), image.GetHeight(), PixelFormat32bppARGB);
	Gdiplus::Graphics graphics(&bitmap);
	if (graphics.DrawImage(&image, 0, 0, image.GetWidth(), image.GetHeight()) != Gdiplus::Ok) return false;
	Gdiplus::Rect area(0, 0, bitmap.GetWidth(), bitmap.GetHeight()); Gdiplus::BitmapData locked = {};
	if (bitmap.LockBits(&area, Gdiplus::ImageLockModeRead, PixelFormat32bppARGB, &locked) != Gdiplus::Ok) return false;
	bool transparent = false;
	for (UINT y = 0; y < bitmap.GetHeight() && !transparent; ++y) {
		const BYTE* row = static_cast<const BYTE*>(locked.Scan0) + static_cast<ptrdiff_t>(y) * static_cast<ptrdiff_t>(locked.Stride);
		for (UINT x = 0; x < bitmap.GetWidth(); ++x) if (row[x * 4 + 3] != 255) { transparent = true; break; }
	}
	bitmap.UnlockBits(&locked);
	return transparent;
}

static bool OutputHasColorPixel(const std::vector<BYTE>& bytes)
{
	HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes.size()); if (!memory) return false;
	void* raw = GlobalLock(memory); if (!raw) { GlobalFree(memory); return false; }
	memcpy(raw, bytes.data(), bytes.size()); GlobalUnlock(memory); CComPtr<IStream> stream;
	if (FAILED(CreateStreamOnHGlobal(memory, TRUE, &stream))) { GlobalFree(memory); return false; }
	Gdiplus::Image image(stream); if (image.GetLastStatus() != Gdiplus::Ok) return false;
	Gdiplus::Bitmap bitmap(image.GetWidth(), image.GetHeight(), PixelFormat32bppARGB); Gdiplus::Graphics graphics(&bitmap);
	if (graphics.DrawImage(&image, 0, 0, image.GetWidth(), image.GetHeight()) != Gdiplus::Ok) return false;
	Gdiplus::Rect area(0, 0, bitmap.GetWidth(), bitmap.GetHeight()); Gdiplus::BitmapData locked = {};
	if (bitmap.LockBits(&area, Gdiplus::ImageLockModeRead, PixelFormat32bppARGB, &locked) != Gdiplus::Ok) return false;
	bool color = false; for (UINT y = 0; y < bitmap.GetHeight() && !color; ++y) { const BYTE* row = static_cast<const BYTE*>(locked.Scan0) + static_cast<ptrdiff_t>(y) * static_cast<ptrdiff_t>(locked.Stride); for (UINT x = 0; x < bitmap.GetWidth(); ++x) if (abs(int(row[x*4])-int(row[x*4+1])) > 12 || abs(int(row[x*4+1])-int(row[x*4+2])) > 12) { color=true; break; } }
	bitmap.UnlockBits(&locked); return color;
}

static bool OutputHasContrast(const std::vector<BYTE>& bytes)
{
	HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes.size()); if (!memory) return false;
	void* raw = GlobalLock(memory); if (!raw) { GlobalFree(memory); return false; }
	memcpy(raw, bytes.data(), bytes.size()); GlobalUnlock(memory); CComPtr<IStream> stream;
	if (FAILED(CreateStreamOnHGlobal(memory, TRUE, &stream))) { GlobalFree(memory); return false; }
	Gdiplus::Image image(stream); if (image.GetLastStatus() != Gdiplus::Ok) return false;
	Gdiplus::Bitmap bitmap(image.GetWidth(), image.GetHeight(), PixelFormat32bppARGB); Gdiplus::Graphics graphics(&bitmap);
	if (graphics.DrawImage(&image, 0, 0, image.GetWidth(), image.GetHeight()) != Gdiplus::Ok) return false;
	Gdiplus::Rect area(0, 0, bitmap.GetWidth(), bitmap.GetHeight()); Gdiplus::BitmapData locked = {};
	if (bitmap.LockBits(&area, Gdiplus::ImageLockModeRead, PixelFormat32bppARGB, &locked) != Gdiplus::Ok) return false;
	BYTE darkest = 255, lightest = 0;
	for (UINT y = 0; y < bitmap.GetHeight(); ++y) { const BYTE* row = static_cast<const BYTE*>(locked.Scan0) + static_cast<ptrdiff_t>(y) * static_cast<ptrdiff_t>(locked.Stride); for (UINT x = 0; x < bitmap.GetWidth(); ++x) { const BYTE value = static_cast<BYTE>((unsigned(row[x * 4]) + row[x * 4 + 1] + row[x * 4 + 2]) / 3); darkest = min(darkest, value); lightest = max(lightest, value); } }
	bitmap.UnlockBits(&locked); return lightest - darkest > 48;
}

static bool OutputPixelAt(const std::vector<BYTE>& bytes, UINT x, UINT y, Gdiplus::Color& color)
{
	HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes.size()); if (!memory) return false;
	void* raw = GlobalLock(memory); if (!raw) { GlobalFree(memory); return false; }
	memcpy(raw, bytes.data(), bytes.size()); GlobalUnlock(memory); CComPtr<IStream> stream;
	if (FAILED(CreateStreamOnHGlobal(memory, TRUE, &stream))) { GlobalFree(memory); return false; }
	Gdiplus::Image image(stream); if (image.GetLastStatus() != Gdiplus::Ok || x >= image.GetWidth() || y >= image.GetHeight()) return false;
	Gdiplus::Bitmap bitmap(image.GetWidth(), image.GetHeight(), PixelFormat32bppARGB); Gdiplus::Graphics graphics(&bitmap);
	if (graphics.DrawImage(&image, 0, 0, image.GetWidth(), image.GetHeight()) != Gdiplus::Ok) return false;
	return bitmap.GetPixel(x, y, &color) == Gdiplus::Ok;
}

static bool TestAnimatedWebpRejection()
{
	const BYTE pixels[] = { 0, 0, 255, 255 };
	uint8_t* encoded = NULL;
	const size_t encodedSize = WebPEncodeRGBA(pixels, 1, 1, 4, 75.0f, &encoded);
	if (!encodedSize || !encoded) return false;
	WebPMux* mux = WebPMuxNew();
	if (!mux) { WebPFree(encoded); return false; }
	WebPMuxAnimParams animation = {};
	const WebPMuxError setup = WebPMuxSetAnimationParams(mux, &animation);
	WebPMuxFrameInfo frame = {};
	frame.bitstream.bytes = encoded; frame.bitstream.size = encodedSize;
	frame.id = WEBP_CHUNK_ANMF; frame.duration = 100;
	frame.dispose_method = WEBP_MUX_DISPOSE_NONE; frame.blend_method = WEBP_MUX_BLEND;
	const WebPMuxError first = setup == WEBP_MUX_OK ? WebPMuxPushFrame(mux, &frame, 1) : setup;
	const WebPMuxError second = first == WEBP_MUX_OK ? WebPMuxPushFrame(mux, &frame, 1) : first;
	WebPFree(encoded);
	WebPData data = {};
	const WebPMuxError assembled = second == WEBP_MUX_OK ? WebPMuxAssemble(mux, &data) : second;
	WebPMuxDelete(mux);
	WebPBitstreamFeatures features = {};
	if (assembled != WEBP_MUX_OK || !data.bytes || !data.size || WebPGetFeatures(data.bytes, data.size, &features) != VP8_STATUS_OK || !features.has_animation) { WebPDataClear(&data); return false; }
	wchar_t temporaryPath[MAX_PATH] = {};
	if (!GetTempPathW(_countof(temporaryPath), temporaryPath) || !GetTempFileNameW(temporaryPath, L"fbe", 0, temporaryPath)) { WebPDataClear(&data); return false; }
	const CString path(temporaryPath);
	std::ofstream stream(path, std::ios::binary);
	stream.write(reinterpret_cast<const char*>(data.bytes), static_cast<std::streamsize>(data.size));
	stream.close(); WebPDataClear(&data);
	ImageImportOptions options;
	ImageImportResult result;
	CString error;
	const HRESULT hr = ImportImageForFb2(path, options, result, error);
	DeleteFileW(path);
	return hr == E_NOTIMPL;
}

static bool TestTransparentWebp()
{
	const BYTE pixels[] = { 0, 0, 255, 64 };
	uint8_t* encoded = NULL;
	const size_t encodedSize = WebPEncodeRGBA(pixels, 1, 1, 4, 75.0f, &encoded);
	if (!encodedSize || !encoded) return false;
	wchar_t temporaryPath[MAX_PATH] = {};
	if (!GetTempPathW(_countof(temporaryPath), temporaryPath) || !GetTempFileNameW(temporaryPath, L"fbe", 0, temporaryPath)) { WebPFree(encoded); return false; }
	const CString path(temporaryPath);
	std::ofstream stream(path, std::ios::binary); stream.write(reinterpret_cast<const char*>(encoded), static_cast<std::streamsize>(encodedSize)); stream.close(); WebPFree(encoded);
	ImageImportOptions options; ImageImportResult result; CString error;
	if (FAILED(ImportImageForFb2(path, options, result, error)) || !result.converted || !result.hasTransparency || result.mimeType != L"image/png" || !HasPngMagic(result.data)) { DeleteFileW(path); return false; }
	options.outputFormat = ImageOutputFormat::Jpeg;
	if (ImportImageForFb2(path, options, result, error) != E_ABORT) { DeleteFileW(path); return false; }
	options.flattenTransparentJpeg = true;
	const bool ok = SUCCEEDED(ImportImageForFb2(path, options, result, error)) && result.mimeType == L"image/jpeg" && HasJpegMagic(result.data);
	DeleteFileW(path);
	return ok;
}

static bool TestJpeg2000Fixture(bool jp2, bool alpha = false)
{
	opj_image_cmptparm_t components[2] = {};
	for (size_t index = 0; index < (alpha ? 2u : 1u); ++index) { components[index].dx = components[index].dy = 1; components[index].w = components[index].h = 2; components[index].prec = components[index].bpp = 8; }
	std::unique_ptr<opj_image_t, void(*)(opj_image_t*)> image(opj_image_create(alpha ? 2 : 1, components, OPJ_CLRSPC_GRAY), opj_image_destroy);
	if (!image) return false;
	image->x1 = image->y1 = 2;
	const int pixels[] = { 0, 96, 160, 255 }; for (size_t index = 0; index < _countof(pixels); ++index) image->comps[0].data[index] = pixels[index];
	if (alpha) { image->comps[1].alpha = 1; const int opacity[] = { 0, 255, 255, 255 }; for (size_t index = 0; index < _countof(opacity); ++index) image->comps[1].data[index] = opacity[index]; }
	wchar_t temporaryPath[MAX_PATH] = {};
	if (!GetTempPathW(_countof(temporaryPath), temporaryPath) || !GetTempFileNameW(temporaryPath, L"fbe", 0, temporaryPath)) return false;
	DeleteFileW(temporaryPath); CStringA outputPath(temporaryPath);
	opj_cparameters_t parameters; opj_set_default_encoder_parameters(&parameters);
	parameters.cod_format = jp2 ? 1 : 0; parameters.tcp_numlayers = 1; parameters.cp_disto_alloc = 1; parameters.tcp_rates[0] = 0; parameters.numresolution = 1;
	std::unique_ptr<opj_codec_t, void(*)(opj_codec_t*)> codec(opj_create_compress(jp2 ? OPJ_CODEC_JP2 : OPJ_CODEC_J2K), opj_destroy_codec);
	std::unique_ptr<opj_stream_t, void(*)(opj_stream_t*)> stream(opj_stream_create_default_file_stream(outputPath, OPJ_FALSE), opj_stream_destroy);
	if (!codec || !stream || !opj_setup_encoder(codec.get(), &parameters, image.get()) || !opj_start_compress(codec.get(), image.get(), stream.get()) || !opj_encode(codec.get(), stream.get()) || !opj_end_compress(codec.get(), stream.get())) { DeleteFileW(temporaryPath); return false; }
	stream.reset();
	ImageImportOptions options; ImageImportResult result; CString error;
	const HRESULT hr = ImportImageForFb2(temporaryPath, options, result, error); DeleteFileW(temporaryPath);
	return SUCCEEDED(hr) && result.converted && result.mimeType == (alpha ? L"image/png" : L"image/jpeg") && result.width == 2 && result.height == 2 && result.hasTransparency == alpha && (alpha ? HasPngMagic(result.data) : HasJpegMagic(result.data));
}

static bool WriteJpeg2000Fixture(const wchar_t* destination)
{
	opj_image_cmptparm_t component = {};
	component.dx = component.dy = 1;
	component.w = component.h = 2;
	component.prec = component.bpp = 8;
	std::unique_ptr<opj_image_t, void(*)(opj_image_t*)> image(opj_image_create(1, &component, OPJ_CLRSPC_GRAY), opj_image_destroy);
	if (!image) return false;
	image->x1 = image->y1 = 2;
	const int pixels[] = { 0, 96, 160, 255 };
	for (size_t index = 0; index < _countof(pixels); ++index) image->comps[0].data[index] = pixels[index];

	CStringA outputPath(destination);
	opj_cparameters_t parameters;
	opj_set_default_encoder_parameters(&parameters);
	parameters.cod_format = 1;
	parameters.tcp_numlayers = 1;
	parameters.cp_disto_alloc = 1;
	parameters.tcp_rates[0] = 0;
	parameters.numresolution = 1;
	std::unique_ptr<opj_codec_t, void(*)(opj_codec_t*)> codec(opj_create_compress(OPJ_CODEC_JP2), opj_destroy_codec);
	std::unique_ptr<opj_stream_t, void(*)(opj_stream_t*)> stream(opj_stream_create_default_file_stream(outputPath, OPJ_FALSE), opj_stream_destroy);
	return codec && stream && opj_setup_encoder(codec.get(), &parameters, image.get()) &&
		opj_start_compress(codec.get(), image.get(), stream.get()) && opj_encode(codec.get(), stream.get()) &&
		opj_end_compress(codec.get(), stream.get());
}

static bool TestJpeg2000SyccSubsampled()
{
	opj_image_cmptparm_t components[3] = {};
	components[0].dx = components[0].dy = 1; components[0].w = components[0].h = 4; components[0].prec = components[0].bpp = 8;
	for (size_t index = 1; index < _countof(components); ++index) { components[index].dx = components[index].dy = 2; components[index].w = components[index].h = 2; components[index].prec = components[index].bpp = 8; }
	std::unique_ptr<opj_image_t, void(*)(opj_image_t*)> image(opj_image_create(3, components, OPJ_CLRSPC_SYCC), opj_image_destroy);
	if (!image) return false;
	image->x1 = image->y1 = 4;
	const int luma[] = { 32, 64, 96, 128, 48, 80, 112, 144, 64, 96, 128, 160, 80, 112, 144, 176 };
	const int cb[] = { 96, 160, 112, 144 }, cr[] = { 144, 96, 128, 176 };
	for (size_t index = 0; index < _countof(luma); ++index) image->comps[0].data[index] = luma[index];
	for (size_t index = 0; index < _countof(cb); ++index) { image->comps[1].data[index] = cb[index]; image->comps[2].data[index] = cr[index]; }
	wchar_t temporaryPath[MAX_PATH] = {};
	if (!GetTempPathW(_countof(temporaryPath), temporaryPath) || !GetTempFileNameW(temporaryPath, L"fbe", 0, temporaryPath)) return false;
	DeleteFileW(temporaryPath); CStringA outputPath(temporaryPath);
	opj_cparameters_t parameters; opj_set_default_encoder_parameters(&parameters);
	parameters.cod_format = 1; parameters.tcp_numlayers = 1; parameters.cp_disto_alloc = 1; parameters.tcp_rates[0] = 0; parameters.numresolution = 1;
	std::unique_ptr<opj_codec_t, void(*)(opj_codec_t*)> codec(opj_create_compress(OPJ_CODEC_JP2), opj_destroy_codec);
	std::unique_ptr<opj_stream_t, void(*)(opj_stream_t*)> stream(opj_stream_create_default_file_stream(outputPath, OPJ_FALSE), opj_stream_destroy);
	if (!codec || !stream || !opj_setup_encoder(codec.get(), &parameters, image.get()) || !opj_start_compress(codec.get(), image.get(), stream.get()) || !opj_encode(codec.get(), stream.get()) || !opj_end_compress(codec.get(), stream.get())) { DeleteFileW(temporaryPath); return false; }
	stream.reset();
	ImageImportOptions options; ImageImportResult result; CString error;
	const HRESULT hr = ImportImageForFb2(temporaryPath, options, result, error); DeleteFileW(temporaryPath);
	return SUCCEEDED(hr) && result.converted && result.mimeType == L"image/jpeg" && result.width == 4 && result.height == 4 && HasJpegMagic(result.data);
}

static bool TestJpeg2000OriginSampling()
{
	opj_image_cmptparm_t components[3] = {};
	components[0].dx = components[0].dy = 1; components[0].x0 = 10; components[0].y0 = 20; components[0].w = components[0].h = 4; components[0].prec = components[0].bpp = 8;
	for (size_t index = 1; index < _countof(components); ++index) { components[index].dx = components[index].dy = 2; components[index].x0 = 10; components[index].y0 = 20; components[index].w = components[index].h = 2; components[index].prec = components[index].bpp = 8; }
	std::unique_ptr<opj_image_t, void(*)(opj_image_t*)> image(opj_image_create(3, components, OPJ_CLRSPC_SYCC), opj_image_destroy);
	if (!image) return false;
	image->x0 = 10; image->y0 = 20; image->x1 = 14; image->y1 = 24;
	for (size_t index = 0; index < 16; ++index) image->comps[0].data[index] = 128;
	const int cb[] = { 128, 20, 230, 128 }, cr[] = { 230, 20, 128, 128 };
	for (size_t index = 0; index < _countof(cb); ++index) { image->comps[1].data[index] = cb[index]; image->comps[2].data[index] = cr[index]; }
	wchar_t temporaryPath[MAX_PATH] = {};
	if (!GetTempPathW(_countof(temporaryPath), temporaryPath) || !GetTempFileNameW(temporaryPath, L"fbe", 0, temporaryPath)) return false;
	DeleteFileW(temporaryPath); CStringA outputPath(temporaryPath); opj_cparameters_t parameters; opj_set_default_encoder_parameters(&parameters);
	parameters.cod_format = 1; parameters.tcp_numlayers = 1; parameters.cp_disto_alloc = 1; parameters.tcp_rates[0] = 0; parameters.numresolution = 1; parameters.image_offset_x0 = 10; parameters.image_offset_y0 = 20;
	std::unique_ptr<opj_codec_t, void(*)(opj_codec_t*)> codec(opj_create_compress(OPJ_CODEC_JP2), opj_destroy_codec);
	std::unique_ptr<opj_stream_t, void(*)(opj_stream_t*)> stream(opj_stream_create_default_file_stream(outputPath, OPJ_FALSE), opj_stream_destroy);
	if (!codec || !stream || !opj_setup_encoder(codec.get(), &parameters, image.get()) || !opj_start_compress(codec.get(), image.get(), stream.get()) || !opj_encode(codec.get(), stream.get()) || !opj_end_compress(codec.get(), stream.get())) { DeleteFileW(temporaryPath); return false; }
	stream.reset(); ImageImportOptions options; ImageImportResult result; CString error;
	const HRESULT hr = ImportImageForFb2(temporaryPath, options, result, error); DeleteFileW(temporaryPath);
	Gdiplus::Color topLeft, topRight, bottomLeft, bottomRight;
	const bool ok = SUCCEEDED(hr) && result.converted && result.width == 4 && result.height == 4 && HasJpegMagic(result.data) && OutputPixelAt(result.data, 0, 0, topLeft) && OutputPixelAt(result.data, 3, 0, topRight) && OutputPixelAt(result.data, 0, 3, bottomLeft) && OutputPixelAt(result.data, 3, 3, bottomRight) && topLeft.GetRed() > topLeft.GetBlue() + 50 && topRight.GetGreen() > topRight.GetRed() + 50 && bottomLeft.GetBlue() > bottomLeft.GetRed() + 50 && abs(int(bottomRight.GetRed()) - int(bottomRight.GetGreen())) < 32 && abs(int(bottomRight.GetGreen()) - int(bottomRight.GetBlue())) < 32;
	if (!ok) std::wcerr << L"JPEG 2000 origin: hr=" << std::hex << hr << L" dimensions=" << std::dec << result.width << L"x" << result.height << L" error=" << error.GetString() << L" pixels=" << topLeft.GetRed() << L"," << topLeft.GetGreen() << L"," << topLeft.GetBlue() << L" / " << topRight.GetRed() << L"," << topRight.GetGreen() << L"," << topRight.GetBlue() << L" / " << bottomLeft.GetRed() << L"," << bottomLeft.GetGreen() << L"," << bottomLeft.GetBlue() << std::endl;
	return ok;
}

static bool TestImageReadRefusal(const wchar_t* path)
{
	ImageImportOptions options;
	ImageImportResult result;
	CString error;
	if (FAILED(ImportImageForFb2(path, options, result, error)) || result.data.empty()) return false;
	const auto expected = result.data;
	const HANDLE lock = CreateFileW(path, GENERIC_READ, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (lock == INVALID_HANDLE_VALUE) return false;
	const HRESULT refused = ImportImageForFb2(path, options, result, error);
	CloseHandle(lock);
	if (refused != HRESULT_FROM_WIN32(ERROR_SHARING_VIOLATION) || !result.data.empty() || !result.mimeType.IsEmpty() || error.IsEmpty()) return false;
	return SUCCEEDED(ImportImageForFb2(path, options, result, error)) && result.data == expected && error.IsEmpty();
}

static bool TestCorruptImages()
{
	static const BYTE jpeg[] = { 0xff, 0xd8, 0xff };
	static const BYTE png[] = { 0x89, 'P', 'N', 'G', 0x0d, 0x0a, 0x1a, 0x0a };
	static const BYTE webp[] = { 'R', 'I', 'F', 'F', 4, 0, 0, 0, 'W', 'E', 'B', 'P' };
	static const BYTE jp2[] = { 0, 0, 0, 12, 'j', 'P', ' ', ' ', 0x0d, 0x0a, 0x87, 0x0a };
	static const BYTE j2k[] = { 0xff, 0x4f, 0xff, 0x51 };
	static const BYTE tiff[] = { 'I', 'I', 42, 0 };
	static const BYTE bmp[] = { 'B', 'M' };
	static const BYTE gif[] = { 'G', 'I', 'F', '8', '9', 'a' };
	static const BYTE avif[] = { 0, 0, 0, 16, 'f', 't', 'y', 'p', 'a', 'v', 'i', 'f', 0, 0, 0, 0 };
	static const BYTE heif[] = { 0, 0, 0, 16, 'f', 't', 'y', 'p', 'h', 'e', 'i', 'c', 0, 0, 0, 0 };
	struct Fixture { const BYTE* bytes; size_t size; } fixtures[] = {
		{ jpeg, sizeof(jpeg) }, { png, sizeof(png) }, { webp, sizeof(webp) }, { jp2, sizeof(jp2) }, { j2k, sizeof(j2k) },
		{ tiff, sizeof(tiff) }, { bmp, sizeof(bmp) }, { gif, sizeof(gif) }, { avif, sizeof(avif) }, { heif, sizeof(heif) }
	};
	for (const Fixture& fixture : fixtures) {
		wchar_t temporaryPath[MAX_PATH] = {};
		if (!GetTempPathW(_countof(temporaryPath), temporaryPath) || !GetTempFileNameW(temporaryPath, L"fbe", 0, temporaryPath)) return false;
		std::ofstream stream(temporaryPath, std::ios::binary); stream.write(reinterpret_cast<const char*>(fixture.bytes), static_cast<std::streamsize>(fixture.size)); stream.close();
		ImageImportOptions options; ImageImportResult result; CString error;
		const HRESULT hr = ImportImageForFb2(temporaryPath, options, result, error); DeleteFileW(temporaryPath);
		if (SUCCEEDED(hr) || !result.data.empty()) return false;
	}
	return true;
}

static bool TestBmffFiletypeClassification()
{
	const BYTE compatibleHeif[] = { 0,0,0,24, 'f','t','y','p', 'm','i','f','3', 0,0,0,0, 'a','v','i','f', 'm','i','f','1' };
	const BYTE genericHeif[] = { 0,0,0,24, 'f','t','y','p', 'i','s','o','m', 0,0,0,0, 'a','v','i','f', 'm','i','f','1' };
	const BYTE video[] = { 0,0,0,24, 'f','t','y','p', 'm','p','4','2', 0,0,0,0, 'm','p','4','1', 'i','s','o','m' };
	const BYTE generic[] = { 0,0,0,24, 'f','t','y','p', 'i','s','o','6', 0,0,0,0, 'm','p','4','1', 'i','s','o','m' };
	const BYTE malformed[] = { 0,0,0,8, 'f','t','y','p', 'a','v','i','f', 0,0,0,0 };
	struct Fixture { const BYTE* bytes; size_t size; bool heif; } fixtures[] = { { compatibleHeif, sizeof(compatibleHeif), true }, { genericHeif, sizeof(genericHeif), true }, { video, sizeof(video), false }, { generic, sizeof(generic), false }, { malformed, sizeof(malformed), false } };
	for (const Fixture& fixture : fixtures) {
		wchar_t path[MAX_PATH] = {}; if (!GetTempPathW(_countof(path), path) || !GetTempFileNameW(path, L"fbe", 0, path)) return false;
		std::ofstream stream(path, std::ios::binary); stream.write(reinterpret_cast<const char*>(fixture.bytes), static_cast<std::streamsize>(fixture.size)); stream.close();
		ImageImportOptions options; ImageImportResult result; CString error;
		const HRESULT hr = ImportImageForFb2(path, options, result, error); DeleteFileW(path);
		if (fixture.heif) { if (SUCCEEDED(hr) || error != L"Corrupt or unsupported AVIF/HEIF image.") return false; }
		else if (SUCCEEDED(hr) || !result.data.empty()) return false;
	}
	return true;
}

static bool TestHeif(const wchar_t* path, UINT expectedWidth = 0, UINT expectedHeight = 0, bool requireColor = false)
{
	ImageImportOptions options;
	ImageImportResult result;
	CString error;
	if (FAILED(ImportImageForFb2(path, options, result, error))) { std::wcerr << error.GetString() << std::endl; return false; }
	return result.converted && (result.mimeType == L"image/jpeg" || result.mimeType == L"image/png") && !result.data.empty() && result.width && result.height && (!expectedWidth || (result.width == expectedWidth && result.height == expectedHeight)) && (!requireColor || OutputHasColorPixel(result.data));
}

static bool TestHeif10Bit(const wchar_t* path)
{
	std::unique_ptr<heif_context, void(*)(heif_context*)> context(heif_context_alloc(), heif_context_free); if (!context) return false;
	if (heif_context_read_from_file(context.get(), CStringA(path), NULL).code != heif_error_Ok) return false;
	heif_image_handle* raw = NULL; if (heif_context_get_primary_image_handle(context.get(), &raw).code != heif_error_Ok || !raw) return false;
	std::unique_ptr<heif_image_handle, void(*)(const heif_image_handle*)> handle(raw, heif_image_handle_release);
	return heif_image_handle_get_luma_bits_per_pixel(handle.get()) >= 10 && TestHeif(path);
}

static bool TransformIccControlPixel(const std::vector<BYTE>& profile, const BYTE* rgba, BYTE* bgra)
{
	if (!rgba || !bgra || profile.size() < 128) return false;
	PROFILE sourceProfile = { PROFILE_MEMBUFFER, const_cast<BYTE*>(profile.data()), static_cast<DWORD>(profile.size()) };
	HPROFILE source = OpenColorProfileW(&sourceProfile, PROFILE_READ, FILE_SHARE_READ, OPEN_EXISTING); if (!source) return false;
	DWORD pathChars = 0;
	if (GetStandardColorSpaceProfileW(NULL, LCS_sRGB, NULL, &pathChars) || GetLastError() != ERROR_INSUFFICIENT_BUFFER || !pathChars) { CloseColorProfile(source); return false; }
	std::vector<wchar_t> pathBuffer(pathChars); if (!GetStandardColorSpaceProfileW(NULL, LCS_sRGB, pathBuffer.data(), &pathChars)) { CloseColorProfile(source); return false; }
	PROFILE destinationProfile = { PROFILE_FILENAME, pathBuffer.data(), static_cast<DWORD>(pathBuffer.size() * sizeof(wchar_t)) };
	HPROFILE destination = OpenColorProfileW(&destinationProfile, PROFILE_READ, FILE_SHARE_READ, OPEN_EXISTING); if (!destination) { CloseColorProfile(source); return false; }
	HPROFILE profiles[] = { source, destination }; DWORD intent[] = { INTENT_PERCEPTUAL, INTENT_PERCEPTUAL };
	HTRANSFORM transform = CreateMultiProfileTransform(profiles, _countof(profiles), intent, _countof(intent), BEST_MODE, 0);
	BYTE input[] = { rgba[2], rgba[1], rgba[0], 0 }; const BOOL ok = transform && TranslateBitmapBits(transform, input, BM_xBGRQUADS, 1, 1, 4, bgra, BM_xBGRQUADS, 4, NULL, 0);
	if (transform) DeleteColorTransform(transform); CloseColorProfile(destination); CloseColorProfile(source); return ok == TRUE;
}

static bool TestHeifIcc(const wchar_t* path)
{
	std::unique_ptr<heif_context, void(*)(heif_context*)> context(heif_context_alloc(), heif_context_free); if (!context) return false;
	if (heif_context_read_from_file(context.get(), CStringA(path), NULL).code != heif_error_Ok) return false;
	heif_image_handle* raw = NULL; if (heif_context_get_primary_image_handle(context.get(), &raw).code != heif_error_Ok || !raw) return false;
	std::unique_ptr<heif_image_handle, void(*)(const heif_image_handle*)> handle(raw, heif_image_handle_release);
	const size_t profileSize = heif_image_handle_get_raw_color_profile_size(handle.get()); std::vector<BYTE> profile(profileSize);
	if (profileSize < 128 || heif_image_handle_get_raw_color_profile(handle.get(), profile.data()).code != heif_error_Ok) return false;
	heif_decoding_options* rawOptions = heif_decoding_options_alloc(); std::unique_ptr<heif_decoding_options, void(*)(heif_decoding_options*)> options(rawOptions, heif_decoding_options_free);
	if (!options) return false; options->strict_decoding = 1; options->ignore_transformations = 0; options->output_image_nclx_profile_passthrough = 1;
	heif_image* rawImage = NULL; if (heif_decode_image(handle.get(), &rawImage, heif_colorspace_RGB, heif_chroma_interleaved_RGBA, options.get()).code != heif_error_Ok || !rawImage) return false;
	std::unique_ptr<heif_image, void(*)(const heif_image*)> image(rawImage, heif_image_release); int stride = 0; const uint8_t* plane = heif_image_get_plane_readonly(image.get(), heif_channel_interleaved, &stride); if (!plane) return false;
	UINT controlX = 0, controlY = 0; bool found = false;
	for (UINT y = 0; y < static_cast<UINT>(heif_image_get_primary_height(image.get())) && !found; ++y) for (UINT x = 0; x < static_cast<UINT>(heif_image_get_primary_width(image.get())); ++x) { const BYTE* p = plane + size_t(y) * stride + x * 4; if (max(abs(int(p[0]) - int(p[1])), max(abs(int(p[1]) - int(p[2])), abs(int(p[2]) - int(p[0])))) > 80) { controlX = x; controlY = y; found = true; break; } }
	BYTE expected[4] = {}; if (!found || !TransformIccControlPixel(profile, plane + size_t(controlY) * stride + controlX * 4, expected)) return false;
	ImageImportOptions importOptions; ImageImportResult result; CString error; Gdiplus::Color output;
	return SUCCEEDED(ImportImageForFb2(path, importOptions, result, error)) && result.width == 451 && result.height == 461 && OutputPixelAt(result.data, controlX, controlY, output) && abs(int(output.GetBlue()) - expected[0]) <= 32 && abs(int(output.GetGreen()) - expected[1]) <= 32 && abs(int(output.GetRed()) - expected[2]) <= 32;
}

static bool TestNclxP3WithAlpha(const wchar_t* path)
{
	std::unique_ptr<heif_context, void(*)(heif_context*)> context(heif_context_alloc(), heif_context_free); if (!context) return false;
	if (heif_context_read_from_file(context.get(), CStringA(path), NULL).code != heif_error_Ok) return false;
	heif_image_handle* raw = NULL; if (heif_context_get_primary_image_handle(context.get(), &raw).code != heif_error_Ok || !raw) return false;
	std::unique_ptr<heif_image_handle, void(*)(const heif_image_handle*)> handle(raw, heif_image_handle_release);
	heif_color_profile_nclx* rawNclx = NULL;
	const heif_error profile = heif_image_handle_get_nclx_color_profile(handle.get(), &rawNclx);
	std::unique_ptr<heif_color_profile_nclx, void(*)(heif_color_profile_nclx*)> nclx(profile.code == heif_error_Ok ? rawNclx : NULL, heif_nclx_color_profile_free);
	if (!nclx || nclx->color_primaries != heif_color_primaries_SMPTE_EG_432_1 || nclx->transfer_characteristics != heif_transfer_characteristic_IEC_61966_2_1) return false;
	ImageImportOptions options; ImageImportResult result; CString error;
	const bool ok = SUCCEEDED(ImportImageForFb2(path, options, result, error)) && result.hasTransparency && result.mimeType == L"image/png" && OutputHasTransparentPixel(result.data) && OutputHasContrast(result.data);
	if (!ok) std::wcerr << L"Display-P3/NCLX: " << error.GetString() << L"; alpha=" << result.hasTransparency << L"; mime=" << result.mimeType.GetString() << L"; bytes=" << result.data.size() << std::endl;
	return ok;
}

static bool TestNclxP3(const wchar_t* path)
{
	std::unique_ptr<heif_context, void(*)(heif_context*)> context(heif_context_alloc(), heif_context_free); if (!context) return false;
	if (heif_context_read_from_file(context.get(), CStringA(path), NULL).code != heif_error_Ok) return false;
	heif_image_handle* raw = NULL; if (heif_context_get_primary_image_handle(context.get(), &raw).code != heif_error_Ok || !raw) return false;
	std::unique_ptr<heif_image_handle, void(*)(const heif_image_handle*)> handle(raw, heif_image_handle_release);
	heif_color_profile_nclx* rawNclx = NULL; const heif_error profile = heif_image_handle_get_nclx_color_profile(handle.get(), &rawNclx);
	std::unique_ptr<heif_color_profile_nclx, void(*)(heif_color_profile_nclx*)> nclx(profile.code == heif_error_Ok ? rawNclx : NULL, heif_nclx_color_profile_free);
	if (!nclx || nclx->color_primaries != heif_color_primaries_SMPTE_EG_432_1 || nclx->transfer_characteristics != heif_transfer_characteristic_IEC_61966_2_1) return false;
	heif_decoding_options* rawOptions = heif_decoding_options_alloc(); std::unique_ptr<heif_decoding_options, void(*)(heif_decoding_options*)> options(rawOptions, heif_decoding_options_free);
	if (!options) return false; options->strict_decoding = 1; options->ignore_transformations = 0; options->output_image_nclx_profile_passthrough = 1;
	heif_image* rawImage = NULL; if (heif_decode_image(handle.get(), &rawImage, heif_colorspace_RGB, heif_chroma_interleaved_RGBA, options.get()).code != heif_error_Ok || !rawImage) return false;
	std::unique_ptr<heif_image, void(*)(const heif_image*)> image(rawImage, heif_image_release);
	int stride = 0; const uint8_t* plane = heif_image_get_plane_readonly(image.get(), heif_channel_interleaved, &stride);
	if (!plane) return false;
	UINT controlX = 0, controlY = 0; bool found = false;
	for (UINT y = 0; y < static_cast<UINT>(heif_image_get_primary_height(image.get())) && !found; ++y) for (UINT x = 0; x < static_cast<UINT>(heif_image_get_primary_width(image.get())); ++x) { const BYTE* p = plane + size_t(y) * stride + x * 4; if (p[3] == 255 && max(abs(int(p[0]) - int(p[1])), max(abs(int(p[1]) - int(p[2])), abs(int(p[2]) - int(p[0])))) > 80) { controlX = x; controlY = y; found = true; break; } }
	if (!found) return false;
	const BYTE* source = plane + size_t(controlY) * stride + controlX * 4;
	auto linear = [](double value) { value /= 255.0; return value <= 0.04045 ? value / 12.92 : pow((value + 0.055) / 1.055, 2.4); };
	auto encoded = [](double value) { value = max(0.0, value); value = value <= 0.0031308 ? value * 12.92 : 1.055 * pow(value, 1.0 / 2.4) - 0.055; return int(max(0.0, min(255.0, floor(value * 255.0 + 0.5)))); };
	const double sourceRed = linear(source[0]), sourceGreen = linear(source[1]), sourceBlue = linear(source[2]);
	const int expectedRed = encoded(1.2247455 * sourceRed - 0.2249044 * sourceGreen), expectedGreen = encoded(-0.0420581 * sourceRed + 1.0420810 * sourceGreen - 0.0000790 * sourceBlue), expectedBlue = encoded(-0.0196423 * sourceRed - 0.0786549 * sourceGreen + 1.0985372 * sourceBlue);
	ImageImportOptions importOptions; ImageImportResult result; CString error; Gdiplus::Color output;
	return SUCCEEDED(ImportImageForFb2(path, importOptions, result, error)) && result.width == 800 && result.height == 533 && OutputHasColorPixel(result.data) && OutputPixelAt(result.data, controlX, controlY, output) && abs(int(output.GetRed()) - expectedRed) <= 28 && abs(int(output.GetGreen()) - expectedGreen) <= 28 && abs(int(output.GetBlue()) - expectedBlue) <= 28;
}

static bool TestHdrHeif(const wchar_t* path, heif_transfer_characteristics transfer)
{
	std::unique_ptr<heif_context, void(*)(heif_context*)> context(heif_context_alloc(), heif_context_free); if (!context) return false;
	if (heif_context_read_from_file(context.get(), CStringA(path), NULL).code != heif_error_Ok) return false;
	heif_image_handle* raw = NULL; if (heif_context_get_primary_image_handle(context.get(), &raw).code != heif_error_Ok || !raw) return false;
	std::unique_ptr<heif_image_handle, void(*)(const heif_image_handle*)> handle(raw, heif_image_handle_release);
	heif_color_profile_nclx* rawNclx = NULL; const heif_error profile = heif_image_handle_get_nclx_color_profile(handle.get(), &rawNclx);
	std::unique_ptr<heif_color_profile_nclx, void(*)(heif_color_profile_nclx*)> nclx(profile.code == heif_error_Ok ? rawNclx : NULL, heif_nclx_color_profile_free);
	if (!nclx || nclx->color_primaries != heif_color_primaries_ITU_R_BT_2020_2_and_2100_0 || nclx->transfer_characteristics != transfer) return false;
	heif_decoding_options* rawOptions = heif_decoding_options_alloc(); std::unique_ptr<heif_decoding_options, void(*)(heif_decoding_options*)> decodeOptions(rawOptions, heif_decoding_options_free);
	if (!decodeOptions) return false; decodeOptions->strict_decoding = 1; decodeOptions->ignore_transformations = 0; decodeOptions->output_image_nclx_profile_passthrough = 1;
	heif_image* rawImage = NULL; if (heif_decode_image(handle.get(), &rawImage, heif_colorspace_RGB, heif_chroma_interleaved_RGBA, decodeOptions.get()).code != heif_error_Ok || !rawImage) return false;
	std::unique_ptr<heif_image, void(*)(const heif_image*)> image(rawImage, heif_image_release); int stride = 0; const uint8_t* plane = heif_image_get_plane_readonly(image.get(), heif_channel_interleaved, &stride); if (!plane) return false;
	UINT controlX = 0, controlY = 0; bool found = false;
	for (UINT y = 0; y < static_cast<UINT>(heif_image_get_primary_height(image.get())) && !found; ++y) for (UINT x = 0; x < static_cast<UINT>(heif_image_get_primary_width(image.get())); ++x) { const BYTE* p = plane + size_t(y) * stride + x * 4; if (p[3] > 0 && p[0] > 32 && p[0] < 250) { controlX = x; controlY = y; found = true; break; } }
	if (!found) return false;
	const BYTE* source = plane + size_t(controlY) * stride + controlX * 4;
	auto pq = [](double value) { const double power = pow(value / 255.0, 32.0 / 2523.0), n = max(0.0, power - 3424.0 / 4096.0), d = max(0.000001, 2413.0 / 128.0 - 2392.0 / 128.0 * power); return 100.0 * pow(n / d, 16384.0 / 2610.0); };
	auto hlg = [](double value) { value /= 255.0; return (value <= 0.5 ? value * value / 3.0 : (exp((value - 0.55991073) / 0.17883277) + 0.28466892) / 12.0) * 10.0; };
	double red = transfer == heif_transfer_characteristic_ITU_R_BT_2100_0_PQ ? pq(source[0]) : hlg(source[0]);
	double green = transfer == heif_transfer_characteristic_ITU_R_BT_2100_0_PQ ? pq(source[1]) : hlg(source[1]);
	double blue = transfer == heif_transfer_characteristic_ITU_R_BT_2100_0_PQ ? pq(source[2]) : hlg(source[2]);
	const double sourceRed = red, sourceGreen = green, sourceBlue = blue;
	red = 1.6604910 * sourceRed - 0.5876411 * sourceGreen - 0.0728499 * sourceBlue; green = -0.1245505 * sourceRed + 1.1328999 * sourceGreen - 0.0083494 * sourceBlue; blue = -0.0181508 * sourceRed - 0.1005789 * sourceGreen + 1.1187297 * sourceBlue;
	const double luma = max(0.000001, 0.2126 * red + 0.7152 * green + 0.0722 * blue), scale = FbeToneMapHdrForRegressionTest(luma) / luma;
	auto encoded = [](double value) { value = max(0.0, value); value = value <= 0.0031308 ? value * 12.92 : 1.055 * pow(value, 1.0 / 2.4) - 0.055; return int(max(0.0, min(255.0, floor(value * 255.0 + 0.5)))); };
	const int expectedRed = encoded(red * scale), expectedGreen = encoded(green * scale), expectedBlue = encoded(blue * scale);
	ImageImportOptions options; ImageImportResult result; CString error; Gdiplus::Color output;
	const bool ok = SUCCEEDED(ImportImageForFb2(path, options, result, error)) && result.mimeType == L"image/png" && OutputHasContrast(result.data) && OutputPixelAt(result.data, controlX, controlY, output) && abs(int(output.GetRed()) - expectedRed) <= 2 && abs(int(output.GetGreen()) - expectedGreen) <= 2 && abs(int(output.GetBlue()) - expectedBlue) <= 2;
	if (!ok) std::wcerr << L"HDR control: expected=" << expectedRed << L"," << expectedGreen << L"," << expectedBlue << L" actual=" << output.GetRed() << L"," << output.GetGreen() << L"," << output.GetBlue() << L"; " << error.GetString() << std::endl;
	return ok;
}

static bool TestHdrUnspecifiedPrimariesRejected(const wchar_t* path)
{
	ImageImportOptions options; ImageImportResult result; CString error;
	return ImportImageForFb2(path, options, result, error) == E_NOTIMPL && error == L"HDR AVIF/HEIF without ICC and colour primaries cannot be converted safely to sRGB." && result.data.empty();
}

static bool TestHdrToneMapReferenceLevels()
{
	// These reference values deliberately live in the test, not in the production
	// formula.  They protect shadow/midtone preservation and the highlight knee.
	struct Sample { double input; double expected; };
	const Sample samples[] = {
		{ 0.1, 0.1000 }, { 0.5, 0.5000 }, { 1.0, 0.9000 },
		{ 2.0, 0.9714 }, { 10.0, 0.9957 }
	};
	double previous = -1.0;
	for (const Sample& sample : samples) {
		const double actual = FbeToneMapHdrForRegressionTest(sample.input);
		if (actual < 0.0 || actual > 1.0 || actual <= previous || fabs(actual - sample.expected) > 0.003) return false;
		previous = actual;
	}
	return FbeToneMapHdrForRegressionTest(1000000.0) < 1.0;
}

static bool TestHeifHighDepth(const wchar_t* path)
{
	std::unique_ptr<heif_context, void(*)(heif_context*)> context(heif_context_alloc(), heif_context_free); if (!context) return false;
	if (heif_context_read_from_file(context.get(), CStringA(path), NULL).code != heif_error_Ok) return false;
	heif_image_handle* raw = NULL; if (heif_context_get_primary_image_handle(context.get(), &raw).code != heif_error_Ok || !raw) return false;
	std::unique_ptr<heif_image_handle, void(*)(const heif_image_handle*)> handle(raw, heif_image_handle_release);
	return heif_image_handle_get_luma_bits_per_pixel(handle.get()) > 8 && TestHeif(path);
}

static bool TestTransformedHeif(const wchar_t* path)
{
	ImageImportOptions options;
	ImageImportResult result;
	CString error;
	const HRESULT hr = ImportImageForFb2(path, options, result, error);
	Gdiplus::Color markerA, markerB, markerC;
	// Three known dark source pixels from the asymmetric "abc" layout map to
	// distinct positions after irot.  Together they reject no rotation, either
	// wrong quarter-turn, a double rotation and a mirror.
	const bool darkA = OutputPixelAt(result.data, 105, 394, markerA) && markerA.GetRed() < 96 && markerA.GetGreen() < 96 && markerA.GetBlue() < 96;
	const bool darkB = OutputPixelAt(result.data, 73, 301, markerB) && markerB.GetRed() < 96 && markerB.GetGreen() < 96 && markerB.GetBlue() < 96;
	const bool darkC = OutputPixelAt(result.data, 104, 159, markerC) && markerC.GetRed() < 96 && markerC.GetGreen() < 96 && markerC.GetBlue() < 96;
	const bool ok = SUCCEEDED(hr) && result.converted && result.width == 256 && result.height == 512 && OutputHasContrast(result.data) && darkA && darkB && darkC;
	if (!ok) std::wcerr << L"Transformed HEIF: " << result.width << L"x" << result.height << L"; markers=" << markerA.GetRed() << L"," << markerB.GetRed() << L"," << markerC.GetRed() << L"; " << error.GetString() << std::endl;
	return ok;
}

static bool TestFb2BinaryRoundTrip(const wchar_t* path)
{
	ImageImportOptions options;
	ImageImportResult imported;
	CString error;
	if (FAILED(ImportImageForFb2(path, options, imported, error)) || imported.data.empty()) return false;

	const HRESULT initialized = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
	if (FAILED(initialized) && initialized != RPC_E_CHANGED_MODE) return false;
	bool ok = false;
	try {
		MSXML2::IXMLDOMDocument2Ptr document;
		if (FAILED(document.CreateInstance(__uuidof(MSXML2::DOMDocument60)))) throw _com_error(E_FAIL);
		MSXML2::IXMLDOMElementPtr root = document->createElement(_bstr_t(L"FictionBook"));
		if (!root) throw _com_error(E_FAIL);
		document->appendChild(root);
		MSXML2::IXMLDOMElementPtr binary = document->createElement(_bstr_t(L"binary"));
		if (!binary) throw _com_error(E_FAIL);
		binary->setAttribute(_bstr_t(L"id"), _variant_t(L"cover-image"));
		binary->setAttribute(_bstr_t(L"content-type"), _variant_t((LPCWSTR)imported.mimeType));
		SAFEARRAY* bytes = SafeArrayCreateVector(VT_UI1, 0, static_cast<ULONG>(imported.data.size()));
		if (!bytes) throw _com_error(E_OUTOFMEMORY);
		void* raw = NULL;
		if (FAILED(SafeArrayAccessData(bytes, &raw))) { SafeArrayDestroy(bytes); throw _com_error(E_FAIL); }
		memcpy(raw, imported.data.data(), imported.data.size());
		SafeArrayUnaccessData(bytes);
		_variant_t value;
		V_VT(&value) = VT_ARRAY | VT_UI1;
		V_ARRAY(&value) = bytes;
		MSXML2::IXMLDOMNodePtr binaryNode = binary;
		binaryNode->PutdataType(_bstr_t(L"bin.base64"));
		binaryNode->PutnodeTypedValue(value);
		root->appendChild(binary);

		wchar_t temporaryPath[MAX_PATH] = {};
		if (!GetTempPathW(_countof(temporaryPath), temporaryPath) || !GetTempFileNameW(temporaryPath, L"fbe", 0, temporaryPath)) throw _com_error(E_FAIL);
		const CString savedPath(temporaryPath);
		document->save(_variant_t((LPCWSTR)savedPath));
		MSXML2::IXMLDOMDocument2Ptr reopened;
		if (FAILED(reopened.CreateInstance(__uuidof(MSXML2::DOMDocument60))) || reopened->load(_variant_t((LPCWSTR)savedPath)) != VARIANT_TRUE) { DeleteFileW(savedPath); throw _com_error(E_FAIL); }
		MSXML2::IXMLDOMNodePtr stored = reopened->selectSingleNode(_bstr_t(L"/FictionBook/binary"));
		if (!stored || _bstr_t(stored->attributes->getNamedItem(_bstr_t(L"id"))->text) != _bstr_t(L"cover-image") || _bstr_t(stored->attributes->getNamedItem(_bstr_t(L"content-type"))->text) != _bstr_t((LPCWSTR)imported.mimeType)) { DeleteFileW(savedPath); throw _com_error(E_FAIL); }
		stored->PutdataType(_bstr_t(L"bin.base64"));
		_variant_t restored = stored->GetnodeTypedValue();
		if ((V_VT(&restored) & VT_ARRAY) == 0 || (V_VT(&restored) & VT_TYPEMASK) != VT_UI1) { DeleteFileW(savedPath); throw _com_error(E_FAIL); }
		LONG lower = 0, upper = -1;
		SafeArrayGetLBound(V_ARRAY(&restored), 1, &lower); SafeArrayGetUBound(V_ARRAY(&restored), 1, &upper);
		void* restoredRaw = NULL;
		if (upper - lower + 1 != static_cast<LONG>(imported.data.size()) || FAILED(SafeArrayAccessData(V_ARRAY(&restored), &restoredRaw)) || memcmp(restoredRaw, imported.data.data(), imported.data.size()) != 0) { if (restoredRaw) SafeArrayUnaccessData(V_ARRAY(&restored)); DeleteFileW(savedPath); throw _com_error(E_FAIL); }
		SafeArrayUnaccessData(V_ARRAY(&restored));
		DeleteFileW(savedPath);
		ok = true;
	}
	catch (const _com_error&) { ok = false; }
	if (SUCCEEDED(initialized)) CoUninitialize();
	return ok;
}

static HRESULT ImportHeifBytes(const std::vector<BYTE>& bytes, ImageImportResult& result, CString& error)
{
	wchar_t path[MAX_PATH] = {};
	if (!GetTempPathW(_countof(path), path) || !GetTempFileNameW(path, L"fbe", 0, path)) return E_FAIL;
	std::ofstream stream(path, std::ios::binary);
	stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
	stream.close();
	ImageImportOptions options;
	const HRESULT hr = ImportImageForFb2(path, options, result, error);
	DeleteFileW(path);
	return hr;
}

static bool RejectedHeifBytes(const std::vector<BYTE>& bytes, const wchar_t* expectedError = NULL)
{
	ImageImportResult result; CString error;
	const HRESULT hr = ImportHeifBytes(bytes, result, error);
	return FAILED(hr) && !error.IsEmpty() && (!expectedError || error == expectedError) && result.data.empty();
}

static bool TestHeifProfileLimit(const std::vector<BYTE>& original)
{
	std::vector<BYTE> bytes(original);
	auto boxOffset = [&](const char* type) -> size_t {
		auto found = std::search(bytes.begin(), bytes.end(), type, type + 4);
		return found == bytes.end() ? bytes.size() : static_cast<size_t>(found - bytes.begin()) - 4;
	};
	const size_t colr = boxOffset("colr");
	if (colr >= bytes.size() || bytes.size() - colr < 12) return false;
	auto readSize = [&](size_t at) { return (uint32_t(bytes[at]) << 24) | (uint32_t(bytes[at + 1]) << 16) | (uint32_t(bytes[at + 2]) << 8) | bytes[at + 3]; };
	auto writeSize = [&](size_t at, uint32_t size) {
		for (int i = 3; i >= 0; --i) { bytes[at + i] = static_cast<BYTE>(size); size >>= 8; }
	};
	const uint32_t oldSize = readSize(colr), profileSize = 4 * 1024 * 1024 + 1;
	const uint32_t newSize = 12 + profileSize;
	if (oldSize < 12 || oldSize > bytes.size() - colr) return false;
	for (const char* parent : { "meta", "iprp", "ipco" }) {
		const size_t at = boxOffset(parent);
		if (at >= colr) return false;
		writeSize(at, readSize(at) + newSize - oldSize);
	}
	bytes.erase(bytes.begin() + colr + 8, bytes.begin() + colr + oldSize);
	bytes.insert(bytes.begin() + colr + 8, newSize - 8, 0);
	writeSize(colr, newSize);
	memcpy(bytes.data() + colr + 8, "prof", 4);
	// Upstream defaults permit this profile. The importer must reject it while
	// parsing, before reading ICC data or following the unchanged media offsets.
	std::unique_ptr<heif_context, void(*)(heif_context*)> context(heif_context_alloc(), heif_context_free);
	if (!context || heif_context_read_from_memory_without_copy(context.get(), bytes.data(), bytes.size(), NULL).code != heif_error_Ok) return false;
	heif_image_handle* raw = NULL;
	if (heif_context_get_primary_image_handle(context.get(), &raw).code != heif_error_Ok || !raw) return false;
	std::unique_ptr<heif_image_handle, void(*)(const heif_image_handle*)> handle(raw, heif_image_handle_release);
	return heif_image_handle_get_raw_color_profile_size(handle.get()) == profileSize &&
		RejectedHeifBytes(bytes, L"Corrupt or unsupported AVIF/HEIF image.");
}

static bool TestHeifSecurity(const wchar_t* fixture)
{
	std::vector<BYTE> original;
	if (!ReadFile(fixture, original)) return false;
	if (!TestHeifProfileLimit(original)) return false;
	// The existing marker test covers 90 degrees. Rotate the shared property
	// on generated copies for 180/270, checking three asymmetric source pixels.
	for (BYTE angle : { BYTE(2), BYTE(3) }) {
		std::vector<BYTE> rotated(original);
		const char irot[] = "irot";
		auto property = std::search(rotated.begin(), rotated.end(), irot, irot + 4);
		if (property == rotated.end() || rotated.end() - property < 5) return false;
		property[4] = angle;
		ImageImportResult result; CString error;
		if (FAILED(ImportHeifBytes(rotated, result, error)) || result.width != (angle == 2 ? 512U : 256U) || result.height != (angle == 2 ? 256U : 512U)) return false;
		const UINT sourceX[] = { 117, 210, 352 }, sourceY[] = { 105, 73, 104 };
		for (size_t i = 0; i < _countof(sourceX); ++i) {
			const UINT x = angle == 2 ? 511 - sourceX[i] : 255 - sourceY[i];
			const UINT y = angle == 2 ? 255 - sourceY[i] : sourceX[i];
			Gdiplus::Color pixel;
			if (!OutputPixelAt(result.data, x, y, pixel) || pixel.GetRed() >= 96 || pixel.GetGreen() >= 96 || pixel.GetBlue() >= 96) return false;
		}
	}
	// This valid fixture shares irot property 5 between *different* items.
	// Replace item 1's colr association with a second irot association, without
	// changing any box size or bitstream offset. This is forbidden by HEIF.
	const BYTE associations[] = { 0, 1, 5, 1, 2, 0x83, 4, 0x85 };
	std::vector<BYTE> duplicate(original);
	auto association = std::search(duplicate.begin(), duplicate.end(), std::begin(associations), std::end(associations));
	if (association == duplicate.end()) return false;
	association[6] = 0x85;
	if (!RejectedHeifBytes(duplicate)) return false;

	// The container is still small; reject its huge declared extent before
	// allocating/decompressing a raster. The source fixture remains untouched.
	std::vector<BYTE> oversized(original);
	const char ispe[] = "ispe";
	auto dimensions = std::search(oversized.begin(), oversized.end(), ispe, ispe + 4);
	if (dimensions == oversized.end() || oversized.end() - dimensions < 16) return false;
	for (int offset : { 8, 12 }) {
		dimensions[offset] = 0; dimensions[offset + 1] = 0;
		dimensions[offset + 2] = 0x80; dimensions[offset + 3] = 0;
	}
	if (!RejectedHeifBytes(oversized)) return false;
	std::cout << "HEIF 90/180/270 rotations, profile/extent limits and duplicate-irot rejection passed\n";
	return true;
}

int wmain(int argc, wchar_t** argv)
{
	if (heif_get_version_number() != LIBHEIF_NUMERIC_VERSION) return 48;
	std::cout << "Linked libheif: " << heif_get_version() << "\n";
	if (argc == 3 && wcscmp(argv[1], L"--retry-locked") == 0)
		return TestImageReadRefusal(argv[2]) ? 0 : 50;
	if (argc == 3 && wcscmp(argv[1], L"--make-jp2") == 0)
		return WriteJpeg2000Fixture(argv[2]) ? 0 : 42;
	if ((argc == 4 || argc == 5) && wcscmp(argv[1], L"--export") == 0) {
		ImageImportOptions options; ImageImportResult imported; CString error;
		if (FAILED(ImportImageForFb2(argv[2], options, imported, error)) || imported.data.empty()) return 40;
		HANDLE output = CreateFileW(argv[3], GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
		DWORD written = 0;
		const bool ok = output != INVALID_HANDLE_VALUE && WriteFile(output, imported.data.data(), static_cast<DWORD>(imported.data.size()), &written, NULL) && written == imported.data.size();
		if (output != INVALID_HANDLE_VALUE) CloseHandle(output);
		if (!ok) return 41;
		if (argc == 5) {
			CStringA mime(CW2A(imported.mimeType, CP_UTF8));
			CStringA metadata;
			metadata.Format("mime=%s\r\nconverted=%d\r\nlength=%I64u\r\n", mime.GetString(), imported.converted ? 1 : 0,
				static_cast<unsigned __int64>(imported.data.size()));
			HANDLE metadataOutput = CreateFileW(argv[4], GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
			written = 0;
			const DWORD metadataLength = static_cast<DWORD>(metadata.GetLength());
			const bool metadataOk = metadataOutput != INVALID_HANDLE_VALUE &&
				WriteFile(metadataOutput, metadata.GetString(), metadataLength, &written, NULL) && written == metadataLength;
			if (metadataOutput != INVALID_HANDLE_VALUE) CloseHandle(metadataOutput);
			if (!metadataOk) return 43;
		}
		return 0;
	}
	if (argc != 30) return 2;
	std::vector<BYTE> input;
	if (!ReadFile(argv[1], input)) return 3;

	ImageImportOptions passThrough;
	ImageImportResult result;
	CString error;
	if (FAILED(ImportImageForFb2(argv[1], passThrough, result, error))) return 4;
	if (result.converted || result.mimeType != L"image/png" || result.data != input || !result.width || !result.height) return 5;

	ImageImportOptions explicitPng;
	explicitPng.outputFormat = ImageOutputFormat::Png;
	if(FAILED(ImportImageForFb2(argv[10], explicitPng, result, error)) || result.mimeType != L"image/png" || !HasPngMagic(result.data) || !result.converted) return 101;
	if(FAILED(ImportImageForFb2(argv[1], explicitPng, result, error)) || result.data != input || result.converted) return 102;
	ImageImportOptions explicitJpeg;
	explicitJpeg.outputFormat = ImageOutputFormat::Jpeg;
	explicitJpeg.flattenTransparentJpeg = true;
	if(FAILED(ImportImageForFb2(argv[1], explicitJpeg, result, error)) || result.mimeType != L"image/jpeg" || !HasJpegMagic(result.data) || !result.converted) return 103;
	explicitJpeg.flattenTransparentJpeg = false;
	if(ImportImageForFb2(argv[13], explicitJpeg, result, error) != E_ABORT) return 104;
	explicitJpeg.flattenTransparentJpeg = true;
	if(FAILED(ImportImageForFb2(argv[13], explicitJpeg, result, error)) || !HasJpegMagic(result.data)) return 105;

	ImageImportOptions forcePng;
	forcePng.keepSupportedImages = false;
	forcePng.outputFormat = ImageOutputFormat::Png;
	if (FAILED(ImportImageForFb2(argv[1], forcePng, result, error))) return 6;
	if (!result.converted || result.mimeType != L"image/png" || !HasPngMagic(result.data) || result.logicalFileName.Right(4).CompareNoCase(L".png") != 0) return 7;

	if (SUCCEEDED(ImportImageForFb2(argv[2], passThrough, result, error))) return 8;
	if (!TestHeif(argv[3])) return 9;
	if (!TestHeif(argv[4])) return 10;

	// Actual alpha, rather than an alpha-channel flag, must select PNG in Auto.
	if (FAILED(ImportImageForFb2(argv[5], passThrough, result, error)) || !result.converted || !result.hasTransparency || result.mimeType != L"image/png" || !HasPngMagic(result.data) || !OutputHasTransparentPixel(result.data)) return 11;
	ImageImportOptions forceJpeg;
	forceJpeg.outputFormat = ImageOutputFormat::Jpeg;
	if (ImportImageForFb2(argv[5], forceJpeg, result, error) != E_ABORT) return 12;
	forceJpeg.flattenTransparentJpeg = true;
	if (FAILED(ImportImageForFb2(argv[5], forceJpeg, result, error)) || result.mimeType != L"image/jpeg" || !HasJpegMagic(result.data)) return 13;

	// GDI source formats must also use the common JPEG/PNG output pipeline.
	if (FAILED(ImportImageForFb2(argv[6], passThrough, result, error)) || !result.converted || result.mimeType != L"image/jpeg" || !HasJpegMagic(result.data)) return 14;
	// Detection uses actual bytes, never only the extension.
	if (!TestHeif(argv[7])) return 15;
	if (SUCCEEDED(ImportImageForFb2(argv[8], passThrough, result, error))) return 16;
	if (!TestFb2BinaryRoundTrip(argv[3])) return 17;
	if (!TestHeif(argv[9])) return 18;
	ImageImportOptions forceConvertedPng;
	forceConvertedPng.outputFormat = ImageOutputFormat::Png;
	if (FAILED(ImportImageForFb2(argv[9], forceConvertedPng, result, error)) || !result.converted || result.mimeType != L"image/png" || !HasPngMagic(result.data)) return 19;
	ImageImportOptions jpegPipeline;
	jpegPipeline.keepSupportedImages = false;
	if (FAILED(ImportImageForFb2(argv[10], jpegPipeline, result, error)) || !result.converted || result.mimeType != L"image/jpeg" || !HasJpegMagic(result.data) || result.width != 2 || result.height != 2) return 20;
	if (!TestHeif(argv[11], 2, 2)) return 21;
	if (ImportImageForFb2(argv[12], passThrough, result, error) != E_NOTIMPL) return 22;
	std::vector<BYTE> transparentPng;
	if (!ReadFile(argv[13], transparentPng) || FAILED(ImportImageForFb2(argv[13], passThrough, result, error)) || result.converted || !result.hasTransparency || result.mimeType != L"image/png" || result.data != transparentPng) return 23;
	forceJpeg.keepSupportedImages = false;
	forceJpeg.flattenTransparentJpeg = false;
	if (ImportImageForFb2(argv[13], forceJpeg, result, error) != E_ABORT) return 24;
	forceJpeg.flattenTransparentJpeg = true;
	if (FAILED(ImportImageForFb2(argv[13], forceJpeg, result, error)) || result.mimeType != L"image/jpeg" || !HasJpegMagic(result.data) || result.width != 2 || result.height != 2) return 25;
	if (ImportImageForFb2(argv[14], passThrough, result, error) != E_NOTIMPL) return 26;
	std::vector<BYTE> pngWithWrongExtension;
	if (!ReadFile(argv[15], pngWithWrongExtension) || FAILED(ImportImageForFb2(argv[15], passThrough, result, error)) || result.mimeType != L"image/png" || result.data != pngWithWrongExtension || result.logicalFileName.Right(4).CompareNoCase(L".png") != 0) return 27;
	if (ImportImageForFb2(argv[16], passThrough, result, error) != E_NOTIMPL) return 28;
	if (!TestAnimatedWebpRejection()) return 29;
	std::vector<BYTE> jpegPassThrough;
	if (!ReadFile(argv[17], jpegPassThrough) || FAILED(ImportImageForFb2(argv[17], passThrough, result, error)) || result.converted || result.mimeType != L"image/jpeg" || result.data != jpegPassThrough || result.logicalFileName.CompareNoCase(L"original.jpeg") != 0) return 30;
	if (!TestTransparentWebp()) return 31;
	if (!TestImageReadRefusal(argv[1])) return 50;
	if (!TestCorruptImages()) return 32;
	if (!TestBmffFiletypeClassification()) return 36;
	if (!TestJpeg2000Fixture(true) || !TestJpeg2000Fixture(false) || !TestJpeg2000Fixture(true, true) || !TestJpeg2000SyccSubsampled() || !TestJpeg2000OriginSampling()) return 33;
	if (ImportImageForFb2(argv[18], passThrough, result, error) != HRESULT_FROM_WIN32(ERROR_FILE_TOO_LARGE)) return 34;
	if (FAILED(ImportImageForFb2(argv[19], passThrough, result, error)) || !result.converted || result.mimeType != L"image/jpeg" || !HasJpegMagic(result.data) || result.width != 2 || result.height != 2) return 35;
	// The fixture has a 452x462 coded extent and a 451x461 displayed crop.
	if (!TestHeif(argv[20], 451, 461, true)) return 37;
	if (!TestHeif10Bit(argv[21])) return 38;
	if (!TestTransformedHeif(argv[22])) return 39;
	if (!TestHeifSecurity(argv[22])) return 49;
	// Metadata is deliberately changed only in copies created by the runner:
	// the regression still decodes real AVIF pixels while covering P3/NCLX,
	// PQ, HLG and alpha without adding binary fixtures to the repository.
	if (!TestNclxP3(argv[23])) return 40;
	if (!TestNclxP3WithAlpha(argv[24])) return 41;
	if (!TestHeifIcc(argv[25])) return 42;
	if (!TestHdrHeif(argv[26], heif_transfer_characteristic_ITU_R_BT_2100_0_PQ)) return 43;
	if (!TestHdrHeif(argv[27], heif_transfer_characteristic_ITU_R_BT_2100_0_HLG)) return 44;
	if (!TestHdrUnspecifiedPrimariesRejected(argv[28])) return 45;
	if (!TestHeifHighDepth(argv[29])) return 46;
	if (!TestHdrToneMapReferenceLevels()) return 47;
	return 0;
}

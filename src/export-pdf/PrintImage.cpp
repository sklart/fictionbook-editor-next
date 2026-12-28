#include "PrintImage.h"
#include "../common/fb2/Fb2BinaryInspector.h"

#include <atlbase.h>
#include <wincodec.h>

#include <algorithm>
#include <cmath>
#include <string_view>

namespace FbePrint {
namespace {

constexpr std::size_t MaxBase64Characters = 32U << 20;
constexpr UINT MaxDimension = 16384;
constexpr std::uint64_t MaxSourcePixels = 16000000;

HRESULT ImageResult(HRESULT hr)
{
    return hr == E_OUTOFMEMORY ? hr : HRESULT_FROM_WIN32(ERROR_BAD_FORMAT);
}

struct ImageFrame {
    ATL::CComPtr<IWICStream> stream;
    ATL::CComPtr<IWICBitmapDecoder> decoder;
    ATL::CComPtr<IWICBitmapFrameDecode> frame;
};

HRESULT OpenFrame(std::vector<std::uint8_t>& bytes, REFCLSID codec, IWICImagingFactory& factory, ImageFrame& image)
{
    auto hr = factory.CreateStream(&image.stream);
    if (SUCCEEDED(hr))
        hr = image.stream->InitializeFromMemory(bytes.data(), static_cast<DWORD>(bytes.size()));
    if (SUCCEEDED(hr))
        hr = image.decoder.CoCreateInstance(codec, nullptr, CLSCTX_INPROC_SERVER);
    if (SUCCEEDED(hr))
        hr = image.decoder->Initialize(image.stream, WICDecodeMetadataCacheOnDemand);
    UINT frames = 0;
    if (SUCCEEDED(hr))
        hr = image.decoder->GetFrameCount(&frames);
    if (FAILED(hr) || frames == 0)
        return FAILED(hr) ? ImageResult(hr) : HRESULT_FROM_WIN32(ERROR_BAD_FORMAT);
    if (frames > 1)
        return codec == CLSID_WICGifDecoder ? AnimatedPrintImage : HRESULT_FROM_WIN32(ERROR_BAD_FORMAT);
    hr = image.decoder->GetFrame(0, &image.frame);
    return FAILED(hr) ? ImageResult(hr) : S_OK;
}

UINT TargetPixels(UINT source, double points, double dpi)
{
    if (dpi == 0 || points * dpi / 72.0 >= source)
        return source;
    return (std::max)(1U, static_cast<UINT>(std::floor(points * dpi / 72.0)));
}

void ApplyColorOptions(std::vector<std::uint8_t>& pixels, const PrintImageOptions& options)
{
    if (!options.grayscale && !options.whiteBackground)
        return;
    for (std::size_t i = 0; i < pixels.size(); i += 4) {
        if (options.grayscale) {
            const auto gray = static_cast<std::uint8_t>(
                (29U * pixels[i] + 150U * pixels[i + 1] + 77U * pixels[i + 2] + 128U) / 256U);
            pixels[i] = pixels[i + 1] = pixels[i + 2] = gray;
        }
        if (options.whiteBackground) {
            const unsigned white = 255U - pixels[i + 3];
            for (std::size_t channel = 0; channel < 3; ++channel)
                pixels[i + channel] = static_cast<std::uint8_t>(pixels[i + channel] + white);
            pixels[i + 3] = 255;
        }
    }
}

}

HRESULT DecodePrintImage(const PrintNode& binary, std::wstring_view declaredMime,
    const PrintImageOptions& options, double maxWidth, double maxHeight, bool cover,
    std::size_t memoryLimit, PrintImage& image)
{
    const auto mime = FbeFb2Binary::NormalizeMimeType(std::wstring(declaredMime));
    const bool jpeg = mime == L"image/jpeg";
    const CLSID* codec = nullptr;
    if (jpeg) codec = &CLSID_WICJpegDecoder;
    else if (mime == L"image/png") codec = &CLSID_WICPngDecoder;
    else if (mime == L"image/gif") codec = &CLSID_WICGifDecoder;
    else if (mime == L"image/bmp") codec = &CLSID_WICBmpDecoder;
    else
        return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
    std::wstring encoded;
    for (const auto& text : binary.children) {
        if (text.kind != PrintNodeKind::Text)
            return HRESULT_FROM_WIN32(ERROR_BAD_FORMAT);
        if (text.text.size() > MaxBase64Characters - encoded.size())
            return HRESULT_FROM_WIN32(ERROR_FILE_TOO_LARGE);
        encoded += text.text;
    }
    std::vector<std::uint8_t> bytes;
    if (!FbeFb2Binary::DecodeBase64(encoded, bytes) || bytes.empty() ||
        FbeFb2Binary::DetectMimeType(bytes) != mime)
        return HRESULT_FROM_WIN32(ERROR_BAD_FORMAT);

    ATL::CComPtr<IWICImagingFactory> factory;
    auto hr = factory.CoCreateInstance(CLSID_WICImagingFactory1, nullptr, CLSCTX_INPROC_SERVER);
    if (FAILED(hr))
        return hr;
    ImageFrame decoded;
    hr = OpenFrame(bytes, *codec, *factory, decoded);
    if (FAILED(hr))
        return hr;
    UINT width = 0, height = 0;
    hr = decoded.frame->GetSize(&width, &height);
    if (FAILED(hr) || !width || !height)
        return FAILED(hr) ? ImageResult(hr) : HRESULT_FROM_WIN32(ERROR_BAD_FORMAT);
    if (width > MaxDimension || height > MaxDimension ||
        static_cast<std::uint64_t>(width) * height > MaxSourcePixels)
        return HRESULT_FROM_WIN32(ERROR_FILE_TOO_LARGE);

    // Body images start at 96 pixels per inch and can shrink to the page
    // box. A requested cover fills the available box at its original aspect.
    const double fit = (std::min)(maxWidth / width, maxHeight / height);
    const double scale = cover ? fit : (std::min)(72.0 / 96.0, fit);
    image.width = width * scale;
    image.height = height * scale;
    image.sourceDpi = 72.0 / scale;
    const double dpi = options.quality == PrintImageQuality::Original ? 0 :
        options.quality == PrintImageQuality::Balanced ? 180 : 300;
    image.pixelWidth = TargetPixels(width, image.width, dpi);
    image.pixelHeight = TargetPixels(height, image.height, dpi);
    const bool scaled = image.pixelWidth != width || image.pixelHeight != height;
    GUID format{};
    hr = decoded.frame->GetPixelFormat(&format);
    if (FAILED(hr))
        return ImageResult(hr);
    const bool retainJpeg = jpeg && !scaled && !options.grayscale &&
        (format == GUID_WICPixelFormat24bppBGR || format == GUID_WICPixelFormat8bppGray);
    const UINT stride = image.pixelWidth * 4U;
    const UINT length = stride * image.pixelHeight;
    if (length > memoryLimit || (retainJpeg && bytes.size() > memoryLimit - length))
        return HRESULT_FROM_WIN32(ERROR_FILE_TOO_LARGE);

    ATL::CComPtr<IWICBitmapSource> source(decoded.frame.p);
    if (scaled) {
        ATL::CComPtr<IWICBitmapScaler> scaler;
        hr = factory->CreateBitmapScaler(&scaler);
        if (SUCCEEDED(hr))
            hr = scaler->Initialize(source, image.pixelWidth, image.pixelHeight, WICBitmapInterpolationModeFant);
        if (FAILED(hr))
            return ImageResult(hr);
        source = scaler.p;
    }
    ATL::CComPtr<IWICFormatConverter> converter;
    hr = factory->CreateFormatConverter(&converter);
    if (SUCCEEDED(hr))
        hr = converter->Initialize(source, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone,
            nullptr, 0.0, WICBitmapPaletteTypeCustom);
    if (FAILED(hr))
        return ImageResult(hr);
    image.pixels.resize(length);
    hr = converter->CopyPixels(nullptr, stride, length, image.pixels.data());
    if (FAILED(hr))
        return ImageResult(hr);
    ApplyColorOptions(image.pixels, options);
    if (retainJpeg)
        image.originalJpeg = std::move(bytes);
    return S_OK;
}

}

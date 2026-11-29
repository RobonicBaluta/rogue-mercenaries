// Map pictures taken from the player's own game (map_picture.h). The game thread asks (Request) once a run's arena on a
// map with no picture is quiet; the next Present, before the overlay draws, cuts the back buffer's band to the menus'
// picture shape, shrinks it and saves it as a JPEG (WIC) in <data>\map_pictures. Nothing here touches the game's state.

#include "map_capture.h"

#include <windows.h>

#include <d3d9.h>
#include <wincodec.h>

#include <atomic>
#include <string>
#include <system_error>
#include <vector>

#include "log.h"
#include "map_picture.h"
#include "rm/common.h"

namespace rmre5::map_capture {
namespace {

std::filesystem::path g_dir;
std::atomic<int> g_request{-1};

bool WriteJpeg(const std::filesystem::path& file, const std::vector<std::uint8_t>& bgr, int width, int height) {
    const HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    IWICImagingFactory* factory = nullptr;
    IWICStream* stream = nullptr;
    IWICBitmapEncoder* encoder = nullptr;
    IWICBitmapFrameEncode* frame = nullptr;
    IPropertyBag2* props = nullptr;
    WICPixelFormatGUID format = GUID_WICPixelFormat24bppBGR;
    const bool ok =
        SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) &&
        SUCCEEDED(factory->CreateStream(&stream)) && SUCCEEDED(stream->InitializeFromFilename(file.c_str(), GENERIC_WRITE)) &&
        SUCCEEDED(factory->CreateEncoder(GUID_ContainerFormatJpeg, nullptr, &encoder)) &&
        SUCCEEDED(encoder->Initialize(stream, WICBitmapEncoderNoCache)) && SUCCEEDED(encoder->CreateNewFrame(&frame, &props)) &&
        SUCCEEDED(frame->Initialize(props)) && SUCCEEDED(frame->SetSize(static_cast<UINT>(width), static_cast<UINT>(height))) &&
        SUCCEEDED(frame->SetPixelFormat(&format)) && IsEqualGUID(format, GUID_WICPixelFormat24bppBGR) &&
        SUCCEEDED(frame->WritePixels(static_cast<UINT>(height), static_cast<UINT>(width) * 3, static_cast<UINT>(bgr.size()),
                                     const_cast<BYTE*>(bgr.data()))) &&
        SUCCEEDED(frame->Commit()) && SUCCEEDED(encoder->Commit());
    if (props) props->Release();
    if (frame) frame->Release();
    if (encoder) encoder->Release();
    if (stream) stream->Release();
    if (factory) factory->Release();
    if (SUCCEEDED(init)) CoUninitialize();
    return ok;
}

// The back buffer's picture band, shrunk, as BGR rows; empty with `why` set when it could not be read.
std::vector<std::uint8_t> ReadBand(IDirect3DDevice9* device, std::string& why) {
    std::vector<std::uint8_t> bgr;
    IDirect3DSurface9* back = nullptr;
    IDirect3DSurface9* resolved = nullptr;
    IDirect3DSurface9* copy = nullptr;
    D3DSURFACE_DESC desc{};
    if (FAILED(device->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &back)) || FAILED(back->GetDesc(&desc))) {
        why = "no back buffer";
    } else if (desc.Format != D3DFMT_X8R8G8B8 && desc.Format != D3DFMT_A8R8G8B8) {
        why = "back buffer format " + std::to_string(static_cast<int>(desc.Format));
    } else {
        IDirect3DSurface9* source = back;
        if (desc.MultiSampleType != D3DMULTISAMPLE_NONE) {
            // A multisampled frame is read through a plain copy of it.
            if (SUCCEEDED(device->CreateRenderTarget(desc.Width, desc.Height, desc.Format, D3DMULTISAMPLE_NONE, 0, FALSE, &resolved, nullptr)) &&
                SUCCEEDED(device->StretchRect(back, nullptr, resolved, nullptr, D3DTEXF_NONE))) {
                source = resolved;
            } else {
                why = "the multisampled frame could not be resolved";
            }
        }
        const auto band = map_picture::PictureBand(static_cast<int>(desc.Width), static_cast<int>(desc.Height));
        if (why.empty() && !band) why = "the frame is too small";
        if (why.empty()) {
            D3DLOCKED_RECT locked{};
            if (SUCCEEDED(device->CreateOffscreenPlainSurface(desc.Width, desc.Height, desc.Format, D3DPOOL_SYSTEMMEM, &copy, nullptr)) &&
                SUCCEEDED(device->GetRenderTargetData(source, copy)) && SUCCEEDED(copy->LockRect(&locked, nullptr, D3DLOCK_READONLY))) {
                bgr = map_picture::Shrink(static_cast<const std::uint32_t*>(locked.pBits), static_cast<int>(desc.Width),
                                          static_cast<int>(desc.Height), locked.Pitch / 4, *band, map_picture::kWidth, map_picture::kHeight);
                copy->UnlockRect();
                if (bgr.empty()) why = "the band did not fit the frame";
            } else {
                why = "the frame could not be read";
            }
        }
    }
    if (copy) copy->Release();
    if (resolved) resolved->Release();
    if (back) back->Release();
    return bgr;
}

}  // namespace

void Configure(const std::filesystem::path& dataDir) {
    g_dir = dataDir.empty() ? std::filesystem::path() : dataDir / L"map_pictures";
    // The first pictures could hold split screen's two halves and the game's rings: gone, taken again in one view.
    std::error_code ec;
    if (g_dir.empty() || !std::filesystem::is_directory(g_dir, ec)) return;
    for (const auto& entry : std::filesystem::directory_iterator(g_dir, ec)) {
        if (!entry.is_regular_file(ec) || !map_picture::OldFileName(entry.path().filename().wstring())) continue;
        std::filesystem::remove(entry.path(), ec);
        RM_LOGI("map pictures: %ls deleted (taken before split screen was left out)", entry.path().filename().c_str());
    }
}

std::filesystem::path File(int stage) { return g_dir.empty() || stage < 0 ? std::filesystem::path() : g_dir / map_picture::FileName(stage); }

bool Has(int stage) {
    const auto file = File(stage);
    std::error_code ec;
    return !file.empty() && std::filesystem::is_regular_file(file, ec) && std::filesystem::file_size(file, ec) > 0;
}

void Request(int stage) {
    if (stage >= 0) g_request = stage;
}

void TakeRequested(IDirect3DDevice9* device) {
    const int stage = g_request.exchange(-1);
    if (stage < 0 || !device || g_dir.empty()) return;
    std::string why;
    const auto bgr = ReadBand(device, why);
    if (bgr.empty()) {
        RM_LOGW("map pictures: stage %d not taken (%s)", stage, why.c_str());
        return;
    }
    std::error_code ec;
    std::filesystem::create_directories(g_dir, ec);
    const auto file = File(stage);
    auto part = file;
    part += L".part";
    const bool written = WriteJpeg(part, bgr, map_picture::kWidth, map_picture::kHeight);
    if (written) std::filesystem::rename(part, file, ec);
    else std::filesystem::remove(part, ec);
    RM_LOGI("map pictures: stage %d taken from the game's frame, %dx%d -> %s", stage, map_picture::kWidth, map_picture::kHeight,
            written && !ec ? rm::PathText(file).c_str() : "NOT saved");
}

}  // namespace rmre5::map_capture

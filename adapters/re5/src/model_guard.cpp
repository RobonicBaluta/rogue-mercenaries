// Every model checked as the game's loader is done with it, and mended when its parts point past its vertices
// (model_guard.h).
#include <windows.h>

#include <d3d9.h>
#include <MinHook.h>

#include <atomic>
#include <cstdint>

#include "engine.h"
#include "hook_create.h"
#include "hooks.h"
#include "log.h"
#include "model_guard.h"
#include "re5_layout.h"

namespace rmre5 {

namespace {

// rModel, as its loader fills it.
constexpr std::uintptr_t kModelMeshes = 0x70;
constexpr std::uintptr_t kModelMeshCount = 0x74;
constexpr std::uintptr_t kModelIndexCount = 0x94;
constexpr std::uintptr_t kModelIndexBuffer = 0xA8;   // the game's buffer object (device_lost.h: +0xC flags, +0x10 the
constexpr std::uintptr_t kModelVertexBuffer = 0xAC;  // IDirect3D*Buffer9, +0x18 its bytes)
constexpr std::uintptr_t kBufferObject = 0x10;
constexpr std::uintptr_t kBufferBytes = 0x18;
constexpr std::uint32_t kMostMeshes = 0x10000;  // the file's count is 16 bits

using ModelLoadFn = int(__thiscall*)(void* model, void* stream);  // whether it loaded in AL; EAX is handed on as it is
ModelLoadFn g_origModelLoad = nullptr;
std::atomic<int> g_mended{0};

template <class T>
T At(std::uintptr_t address) {
    return *reinterpret_cast<const T*>(address);
}

struct Outcome {
    modelguard::Report was;    // as the file had it
    modelguard::Report now;    // after the mend
    std::uint32_t vertexBytes = 0;
    HRESULT hr = D3D_OK;       // the write lock's
    bool mended = false;
    bool faulted = false;
};

// SEH: the model is the loader's own and whole here, but a model file can hold anything.
void Guard(std::uintptr_t model, Outcome& out) {
    IDirect3DIndexBuffer9* volatile locked = nullptr;  // read after a fault: kept in memory
    __try {
        auto* meshes = At<std::uint8_t*>(model + kModelMeshes);
        const auto meshCount = At<std::uint32_t>(model + kModelMeshCount);
        const auto indexBuffer = At<std::uintptr_t>(model + kModelIndexBuffer);
        const auto vertexBuffer = At<std::uintptr_t>(model + kModelVertexBuffer);
        if (!meshes || meshCount == 0 || meshCount > kMostMeshes || !indexBuffer || !vertexBuffer) return;
        auto* object = At<IDirect3DIndexBuffer9*>(indexBuffer + kBufferObject);
        if (!object) return;
        // Static, managed, 16 bits an index, or it is not the loader's: such a buffer can be read back.
        D3DINDEXBUFFER_DESC desc{};
        if (FAILED(object->GetDesc(&desc)) || desc.Format != D3DFMT_INDEX16 || desc.Pool != D3DPOOL_MANAGED ||
            (desc.Usage & (D3DUSAGE_DYNAMIC | D3DUSAGE_WRITEONLY))) {
            return;
        }
        const std::uint32_t held = desc.Size / sizeof(std::uint16_t);
        const auto counted = At<std::uint32_t>(model + kModelIndexCount);
        const std::uint32_t indexCount = counted < held ? counted : held;
        out.vertexBytes = At<std::uint32_t>(vertexBuffer + kBufferBytes);
        void* data = nullptr;
        if (FAILED(object->Lock(0, 0, &data, D3DLOCK_READONLY | D3DLOCK_NOSYSLOCK))) return;
        locked = object;
        out.was = modelguard::Check(meshes, meshCount, static_cast<const std::uint16_t*>(data), indexCount, out.vertexBytes);
        object->Unlock();
        locked = nullptr;
        if (!out.was.Broken()) return;
        data = nullptr;
        out.hr = object->Lock(0, 0, &data, D3DLOCK_NOSYSLOCK);  // the loader's own flags (0x005ED080 on a static buffer)
        if (FAILED(out.hr)) return;
        locked = object;
        modelguard::Mend(meshes, meshCount, static_cast<std::uint16_t*>(data), indexCount, out.vertexBytes);
        out.now = modelguard::Check(meshes, meshCount, static_cast<const std::uint16_t*>(data), indexCount, out.vertexBytes);
        object->Unlock();
        locked = nullptr;
        out.mended = true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out.faulted = true;
    }
    if (out.faulted && locked) {
        __try {
            locked->Unlock();
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
    }
}

void Tell(std::uintptr_t model, const Outcome& out) {
    const int n = g_mended.fetch_add(1) + 1;
    if (n > 60 && n % 50 != 0) return;  // each load of such a model says so: a character's is loaded at every arena
    try {
        const std::string path = engine::ResourcePath(model);
        if (out.faulted) {
            RM_LOGW("models: %s could not be checked (a fault); left as the file has it", path.c_str());
        } else if (!out.mended) {
            RM_LOGW("models: %s: %u of its %u parts point past its vertices, and its index buffer could not be written (0x%08lX)",
                    path.c_str(), out.was.strips, out.was.meshes, static_cast<unsigned long>(out.hr));
        } else {
            RM_LOGI("models: %s: %u of its %u parts pointed past its vertices (%u indices, up to %lld KB past its %u KB), %u vertex "
                    "ranges ended past them: mended%s (model %d this session)",
                    path.c_str(), out.was.strips, out.was.meshes, out.was.indices, static_cast<long long>(out.was.bytesPast / 1024),
                    out.vertexBytes / 1024, out.was.ranges, out.now.Broken() ? ", but NOT ALL of them" : "", n);
        }
    } catch (...) {  // nothing may leave the game's loader
    }
}

int __fastcall ModelLoadDetour(void* model, void* /*edx*/, void* stream) {
    const int loaded = g_origModelLoad(model, stream);
    if (static_cast<char>(loaded) == 0) return loaded;
    Outcome out;
    Guard(reinterpret_cast<std::uintptr_t>(model), out);
    if (out.faulted || out.was.Broken()) Tell(reinterpret_cast<std::uintptr_t>(model), out);
    return loaded;
}

}  // namespace

bool InstallModelGuard() {
    if (!engine::Caps().modelLoad) {
        RM_LOGW("models: the game's model loader is not the known code; a model is drawn as its file has it");
        return false;
    }
    MH_STATUS status = CreateHookWaiting(reinterpret_cast<void*>(re5::addr::kFnModelLoad), reinterpret_cast<void*>(&ModelLoadDetour),
                                     reinterpret_cast<void**>(&g_origModelLoad));
    if (status == MH_OK) status = MH_QueueEnableHook(reinterpret_cast<void*>(re5::addr::kFnModelLoad));
    if (status != MH_OK) {
        RM_LOGE("hook model loader at 0x%08X failed: %s", static_cast<unsigned>(re5::addr::kFnModelLoad), MH_StatusToString(status));
        return false;
    }
    RM_LOGI("hook model loader at 0x%08X queued (parts that point past their vertices are mended)",
            static_cast<unsigned>(re5::addr::kFnModelLoad));
    return true;
}

}  // namespace rmre5

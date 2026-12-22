// MGS4NoYellowFilter.asi
// Removes the yellow colour grade applied by the game's post-process filter pass
// while leaving noise, fade transitions, vignette and HDR pipeline intact.
//
// 1) Filter update hook (RVA 0x7a2e90, mgs4.exe Master Collection).
//    After the original update builds the CB0 staging block at [obj+0x310], this
//    hook overwrites the grading constants with a cooled neutral grade (grade C):
//      CB0[0] = (0.81, 0.895, 1.52, 0.00)  R/G/B gain, desaturation (0 = source saturation)
//      CB0[1] = (1, 0, 0, 0)             contrast, brightness
//      CB0[2] = (0, 0, 0, 0)             clamp min (colour 1)
//      CB0[3] = (1, 1, 1, 0)             clamp max (colour 2)
//    Everything from CB0[4] onward (noise jitter, fade colour/weight, vignette)
//    is left untouched.
//    The update may also select the noise_filter shader ([obj+0x2f0]), whose 2D
//    LUT applies an extra grading curve not controlled by CB0. The hook forces
//    the col_filter shader ([obj+0x2e8]) instead whenever it is loaded.
//
// 2) Letterbox margins. The engine composes the 16:9 picture into a centred
//    band of a window/chain sized to the display aspect (e.g. 1920x1200 on a
//    16:10 monitor) and never clears the rows outside that band, which show up
//    as garbage bars above and below the picture. The engine's own Present call
//    site is detoured so the margins are cleared right before Present. The DXGI
//    swap-chain vtable is deliberately left untouched: hooking it broke the
//    Steam overlay's own Present hook chain (infinite recursion, stack overflow
//    at launch when the overlay is active).
//
// 3) Pre-rendered cutscene (BK2) grade. Story cutscenes are 4K Bink2 movies
//    with a warm cast baked into the pixels; the realtime col_filter never
//    touches them (the GPU only converts YCbCr to RGB with the bink_ycbcr
//    shader). See the FMV section below: the per-frame plane upload thunk at
//    mgs4.exe+0x2d4a70 is detoured and story-cutscene YUV planes are
//    white-balanced in memory before upload. Non-story movies (ads, *_mv
//    clips, credits, live-action extras) are left untouched. Warm frames are
//    white-balanced first; the shared saturation setting (v3.2, kSatBoost)
//    then cancels the original 10% desaturation, so every story frame keeps
//    the pre-filter source picture's own saturation (cool frames pass through
//    unchanged).

#include <windows.h>
#include <stdint.h>
#include <string.h>
#include <wchar.h>
#include <math.h>
#include <immintrin.h>
#include <intrin.h>
#include <d3d11.h>
#include <d3d11_1.h>
#include <dxgi.h>
#include <dxgi1_2.h>

namespace
{
    const uint32_t kUpdateRva = 0x7a2e90;

    // Saturation boost on top of the neutral grade, shared by the realtime
    // col_filter (subtracted from cb[3]) and the FMV grade (subtracted from
    // kFmvDesat). desat = 0.10 - kSatBoost: 0.10 cancels grade C's original
    // 10% desaturation so the output keeps the source's own saturation
    // (natural look); larger values scale chroma by 1 + (kSatBoost - 0.10)
    // around luma (0.25 = +15%), greys stay grey (luma weights sum to 1).
    const float kSatBoost = 0.10f;

    // Decrypted first 18 bytes of the update function:
    //   mov rax, rsp            (48 8b c4)
    //   push rbp                (55)
    //   sub rsp, 0x130          (48 81 ec 30 01 00 00)
    //   cmp dword ptr [rcx+0x454], 0   (83 b9 54 04 00 00 00)
    // None of these are rip-relative, so they can be relocated verbatim.
    const uint8_t kExpectedCode[18] = {
        0x48, 0x8b, 0xc4, 0x55, 0x48, 0x81, 0xec, 0x30, 0x01, 0x00, 0x00,
        0x83, 0xb9, 0x54, 0x04, 0x00, 0x00, 0x00
    };

    const size_t kOffsetColorShader = 0x2e8;
    const size_t kOffsetNoiseShader = 0x2f0;
    const size_t kOffsetActiveShader = 0x3e8;

    typedef void(__fastcall* UpdateFn)(void* self);
    UpdateFn g_originalUpdate = nullptr;
    HMODULE g_selfModule = nullptr;

    typedef HRESULT(STDMETHODCALLTYPE* PresentFn)(IDXGISwapChain* self, UINT syncInterval, UINT flags);
    volatile LONG g_shaderForcedLogged = 0;
    volatile LONG g_loggedWidth = -1;
    volatile LONG g_loggedHeight = -1;

    void Log(const char* message)
    {
        wchar_t path[MAX_PATH] = {};
        if (g_selfModule)
        {
            DWORD len = GetModuleFileNameW(g_selfModule, path, MAX_PATH);
            if (len == 0 || len >= MAX_PATH)
                return;
            wchar_t* slash = path;
            for (wchar_t* p = path; *p; ++p)
            {
                if (*p == L'\\' || *p == L'/')
                    slash = p;
            }
            wcscpy_s(slash + 1, MAX_PATH - (slash + 1 - path), L"MGS4NoYellowFilter.log");
        }
        else
        {
            return;
        }

        HANDLE file = CreateFileW(path, FILE_APPEND_DATA, FILE_SHARE_READ, nullptr,
                                  OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE)
            return;
        DWORD written = 0;
        WriteFile(file, message, (DWORD)strlen(message), &written, nullptr);
        WriteFile(file, "\r\n", 2, &written, nullptr);
        CloseHandle(file);
    }

    void NeutralizeGrade(void* self)
    {
        float* cb = reinterpret_cast<float*>(static_cast<uint8_t*>(self) + 0x310);
        cb[0] = 0.81f; cb[1] = 0.895f; cb[2] = 1.52f; cb[3] = 0.10f - kSatBoost; // RGB gain, desaturation (negative = saturation boost)
        cb[4] = 1.0f;  cb[5] = 0.0f;  cb[6] = 0.0f;  cb[7] = 0.0f;  // contrast, brightness
        cb[8] = 0.0f;  cb[9] = 0.0f;  cb[10] = 0.0f; cb[11] = 0.0f; // clamp min (colour 1)
        cb[12] = 1.0f; cb[13] = 1.0f; cb[14] = 1.0f; cb[15] = 0.0f; // clamp max (colour 2)
    }

    void ForceColorFilter(void* self)
    {
        uint8_t* obj = static_cast<uint8_t*>(self);
        void* colorShader = *reinterpret_cast<void**>(obj + kOffsetColorShader);
        if (!colorShader)
            return;
        void** active = reinterpret_cast<void**>(obj + kOffsetActiveShader);
        if (*active != colorShader)
        {
            *active = colorShader;
            if (InterlockedExchange(&g_shaderForcedLogged, 1) == 0)
                Log("noise_filter bypassed: active shader forced to col_filter");
        }
    }

    void __fastcall HookUpdate(void* self)
    {
        g_originalUpdate(self);
        if (self)
        {
            NeutralizeGrade(self);
            ForceColorFilter(self);
        }
    }

    bool MatchBytes(const uint8_t* address)
    {
        for (size_t i = 0; i < sizeof(kExpectedCode); ++i)
        {
            if (address[i] != kExpectedCode[i])
                return false;
        }
        return true;
    }

    bool InstallHook(uint8_t* target)
    {
        const size_t copyLen = sizeof(kExpectedCode);

        uint8_t* trampoline = static_cast<uint8_t*>(
            VirtualAlloc(nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
        if (!trampoline)
            return false;

        memcpy(trampoline, target, copyLen);

        // jmp qword ptr [rip+0] ; dq target + copyLen
        const uint8_t absJmp[6] = { 0xFF, 0x25, 0x00, 0x00, 0x00, 0x00 };
        memcpy(trampoline + copyLen, absJmp, sizeof(absJmp));
        uint64_t resumeAddress = reinterpret_cast<uint64_t>(target + copyLen);
        memcpy(trampoline + copyLen + sizeof(absJmp), &resumeAddress, sizeof(resumeAddress));

        DWORD oldProtect = 0;
        if (!VirtualProtect(target, copyLen, PAGE_EXECUTE_READWRITE, &oldProtect))
            return false;

        uint8_t patch[sizeof(kExpectedCode)];
        memset(patch, 0x90, sizeof(patch));
        // jmp qword ptr [rip+0] ; dq HookUpdate
        memcpy(patch, absJmp, sizeof(absJmp));
        uint64_t hookAddress = reinterpret_cast<uint64_t>(&HookUpdate);
        memcpy(patch + sizeof(absJmp), &hookAddress, sizeof(hookAddress));

        memcpy(target, patch, sizeof(patch));
        FlushInstructionCache(GetCurrentProcess(), target, sizeof(patch));
        VirtualProtect(target, copyLen, oldProtect, &oldProtect);

        g_originalUpdate = reinterpret_cast<UpdateFn>(trampoline);
        return true;
    }

    void ClearLetterboxMargins(IDXGISwapChain* swapChain)
    {
        ID3D11Device* device = nullptr;
        if (FAILED(swapChain->GetDevice(__uuidof(ID3D11Device), reinterpret_cast<void**>(&device))) || !device)
            return;

        ID3D11Texture2D* backBuffer = nullptr;
        if (FAILED(swapChain->GetBuffer(0, __uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&backBuffer))) || !backBuffer)
        {
            device->Release();
            return;
        }

        D3D11_TEXTURE2D_DESC desc = {};
        backBuffer->GetDesc(&desc);
        const LONG w = static_cast<LONG>(desc.Width);
        const LONG h = static_cast<LONG>(desc.Height);

        D3D11_RECT rects[2] = {};
        UINT rectCount = 0;
        const int64_t diff = static_cast<int64_t>(w) * 9 - static_cast<int64_t>(h) * 16;
        if (diff < 0)
        {
            const LONG band = static_cast<LONG>(static_cast<int64_t>(w) * 9 / 16);
            const LONG top = (h - band) / 2;
            const LONG bottom = top + band;
            if (top > 0)
                rects[rectCount++] = { 0, 0, w, top };
            if (bottom < h)
                rects[rectCount++] = { 0, bottom, w, h };
        }
        else if (diff > 0)
        {
            const LONG band = static_cast<LONG>(static_cast<int64_t>(h) * 16 / 9);
            const LONG left = (w - band) / 2;
            const LONG right = left + band;
            if (left > 0)
                rects[rectCount++] = { 0, 0, left, h };
            if (right < w)
                rects[rectCount++] = { right, 0, w, h };
        }

        if (rectCount > 0)
        {
            ID3D11RenderTargetView* rtv = nullptr;
            if (SUCCEEDED(device->CreateRenderTargetView(backBuffer, nullptr, &rtv)) && rtv)
            {
                ID3D11DeviceContext* context = nullptr;
                device->GetImmediateContext(&context);
                if (context)
                {
                    // ClearRenderTargetView (base context) has no rects; ClearView does.
                    ID3D11DeviceContext1* context1 = nullptr;
                    if (SUCCEEDED(context->QueryInterface(__uuidof(ID3D11DeviceContext1),
                                                          reinterpret_cast<void**>(&context1))) && context1)
                    {
                        const FLOAT black[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
                        context1->ClearView(rtv, black, rects, rectCount);
                        context1->Release();
                    }
                    context->Release();
                }
                rtv->Release();
            }

            if (InterlockedCompareExchange(&g_loggedWidth, w, w) != w ||
                InterlockedCompareExchange(&g_loggedHeight, h, h) != h)
            {
                InterlockedExchange(&g_loggedWidth, w);
                InterlockedExchange(&g_loggedHeight, h);
                char line[96];
                wsprintfA(line, "letterbox margins cleared: backbuffer %ldx%ld", w, h);
                Log(line);
            }
        }

        backBuffer->Release();
        device->Release();
    }

    // Engine Present call site (decrypted runtime bytes at mgs4.exe+0x562fd2):
    //   call qword ptr [rax + 0x40]          (ff 50 40)   Present, vtable slot 8
    //   mov ebx, eax                         (8b d8)
    //   mov byte ptr [rdi + 0x1e0], r13b     (44 88 af e0 01 00 00)
    // followed by `jmp short +0x10` to 0x562ff0. The 12 bytes above are replaced
    // by `mov rax, imm64; jmp rax` into a generated stub that calls the hook and
    // replays the two overwritten instructions before resuming at 0x562ff0.
    const uint32_t kPresentCallRva = 0x562fd2;
    const uint32_t kPresentResumeRva = 0x562ff0;
    const uint8_t kExpectedPresentSite[12] = {
        0xff, 0x50, 0x40,
        0x8b, 0xd8,
        0x44, 0x88, 0xaf, 0xe0, 0x01, 0x00, 0x00
    };

    HRESULT STDMETHODCALLTYPE PresentSiteHook(IDXGISwapChain* self, UINT syncInterval, UINT flags)
    {
        ClearLetterboxMargins(self);
        // Call whatever Present is currently installed in the swap-chain vtable
        // (Steam overlay hook, dxgi, ...) so their chains stay intact.
        PresentFn present = reinterpret_cast<PresentFn>((*reinterpret_cast<void***>(self))[8]);
        return present(self, syncInterval, flags);
    }

    bool InstallPresentSiteHook(uint8_t* gameBase)
    {
        uint8_t* target = gameBase + kPresentCallRva;

        for (size_t i = 0; i < sizeof(kExpectedPresentSite); ++i)
        {
            if (target[i] != kExpectedPresentSite[i])
            {
                char line[128];
                wsprintfA(line, "Present call site bytes mismatch at mgs4.exe+0x%lx; hook not installed",
                          static_cast<unsigned long>(kPresentCallRva));
                Log(line);
                return false;
            }
        }

        uint8_t* stub = static_cast<uint8_t*>(
            VirtualAlloc(nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
        if (!stub)
            return false;

        size_t n = 0;
        auto emit = [&](const void* bytes, size_t len) {
            memcpy(stub + n, bytes, len);
            n += len;
        };
        auto emitU64 = [&](uint64_t value) {
            memcpy(stub + n, &value, sizeof(value));
            n += sizeof(value);
        };
        auto emitMovRax = [&](uint64_t value) {
            const uint8_t op[2] = { 0x48, 0xb8 };
            emit(op, sizeof(op));
            emitU64(value);
        };

        // sub rsp, 0x20 (shadow space; entry rsp is 16-byte aligned as before the call)
        const uint8_t subRsp[4] = { 0x48, 0x83, 0xec, 0x20 };
        emit(subRsp, sizeof(subRsp));
        emitMovRax(reinterpret_cast<uint64_t>(&PresentSiteHook));
        const uint8_t callRax[2] = { 0xff, 0xd0 };
        emit(callRax, sizeof(callRax));
        const uint8_t addRsp[4] = { 0x48, 0x83, 0xc4, 0x20 };
        emit(addRsp, sizeof(addRsp));
        // mov ebx, eax
        const uint8_t movEbxEax[2] = { 0x8b, 0xd8 };
        emit(movEbxEax, sizeof(movEbxEax));
        // mov byte ptr [rdi+0x1e0], r13b
        const uint8_t movStore[7] = { 0x44, 0x88, 0xaf, 0xe0, 0x01, 0x00, 0x00 };
        emit(movStore, sizeof(movStore));
        emitMovRax(reinterpret_cast<uint64_t>(gameBase + kPresentResumeRva));
        const uint8_t jmpRax[2] = { 0xff, 0xe0 };
        emit(jmpRax, sizeof(jmpRax));

        // Patch: mov rax, imm64 (stub) ; jmp rax
        uint8_t patch[12];
        patch[0] = 0x48;
        patch[1] = 0xb8;
        uint64_t stubAddr = reinterpret_cast<uint64_t>(stub);
        memcpy(patch + 2, &stubAddr, sizeof(stubAddr));
        patch[10] = 0xff;
        patch[11] = 0xe0;

        DWORD oldProtect = 0;
        if (!VirtualProtect(target, sizeof(patch), PAGE_EXECUTE_READWRITE, &oldProtect))
            return false;
        memcpy(target, patch, sizeof(patch));
        FlushInstructionCache(GetCurrentProcess(), target, sizeof(patch));
        VirtualProtect(target, sizeof(patch), oldProtect, &oldProtect);
        return true;
    }

    // -----------------------------------------------------------------
    // FMV (BK2 cutscene) grade
    // -----------------------------------------------------------------

    const uint32_t kFrameThunkRva = 0x2d4a70;
    const uint32_t kUploadFuncRva = 0x2d67d0;
    const uint32_t kPlayerGlobalRva = 0x1c3b700;
    const uint32_t kUploadArgGlobalRva = 0x1c3b710;
    const uint32_t kBinkOpenSlotRva = 0x10a5120;
    const uint32_t kBinkCloseSlotRva = 0x10a50e8;

    // Engine's per-frame plane upload thunk (23 bytes, decrypted runtime code):
    //   mov rdx, [rip+0x1966c99]   (48 8b 15 99 6c 96 01)  ; upload arg global
    //   movzx r8d, cx              (44 0f b7 c1)
    //   mov rcx, [rip+0x1966c7e]   (48 8b 0d 7e 6c 96 01)  ; player struct global
    //   jmp mgs4.exe+0x2d67d0      (e9 49 1d 00 00)
    const uint8_t kExpectedFrameThunk[23] = {
        0x48, 0x8b, 0x15, 0x99, 0x6c, 0x96, 0x01,
        0x44, 0x0f, 0xb7, 0xc1,
        0x48, 0x8b, 0x0d, 0x7e, 0x6c, 0x96, 0x01,
        0xe9, 0x49, 0x1d, 0x00, 0x00
    };

    // Player struct (pointed to by [mgs4.exe+0x1c3b700]) layout used here:
    //   +0x48 HBINK, +0x54 YW, +0x58 YH, +0x5c UVW, +0x60 UVH,
    //   +0x64 current frame buffer index, frame records at +0x68 stride 0x50:
    //   slot0 (Y)  ptr +0x00 pitch +0x0c
    //   slot1 (Cr) ptr +0x10 pitch +0x1c
    //   slot2 (Cb) ptr +0x20 pitch +0x2c
    const size_t kPlayerBinkHandle = 0x48;
    const size_t kPlayerYW = 0x54;
    const size_t kPlayerYH = 0x58;
    const size_t kPlayerUVW = 0x5c;
    const size_t kPlayerUVH = 0x60;
    const size_t kPlayerFrameIndex = 0x64;
    const size_t kPlayerFrames = 0x68;
    const size_t kFrameStride = 0x50;
    const size_t kFrameSlotSize = 0x10;
    const uint32_t kMaxFrameBuffers = 8;
    const uint32_t kMaxPlaneDim = 8192;

    // Adaptive grade parameters (tuned offline on the five story movies).
    // Story FMVs are full-range BT.601 YCbCr; Bink planes are 0..255 with 128
    // neutral chroma, so chroma code units below are YCbCr 8-bit units.
    const double kFmvStrength = 1.0;        // 0..1 blend towards neutral mean
    const double kFmvWarmLo = 0.0;          // 128-meanCb where cooling starts
    const double kFmvWarmHi = 4.0;          // full cooling at/above this
    const double kFmvMaxLogSpread = 0.63;   // ln(1.52/0.81): grade C gain ratio
    const double kFmvDesat = 0.10 - static_cast<double>(kSatBoost); // grade C desat minus shared saturation boost
    const double kFmvMinMean = 4.0;         // guard against near-black frames

    uint8_t* g_gameBase = nullptr;

    // Movie name -> handle table, filled by the BinkOpen hook.
    const int kMaxMovieEntries = 8;
    struct MovieEntry
    {
        volatile LONG64 handle;
        volatile LONG graded;
        volatile LONG logged;
        char name[80];
    };
    MovieEntry g_movies[kMaxMovieEntries];

    typedef void*(__fastcall* BinkOpenFn)(const char* path, unsigned int flags);
    typedef void(__fastcall* BinkCloseFn)(void* handle);
    BinkOpenFn g_originalBinkOpen = nullptr;
    BinkCloseFn g_originalBinkClose = nullptr;

    // Story cutscene naming: d<digits>_*.bk2 (d3272_pdm, d3274_pdm, d4030_pdm,
    // d5120_24d, d5130_pdm). Commercials (L*_CM_*), the short *_mv clips, the
    // credits and logan_Video1 are not matched.
    bool IsStoryMovie(const char* lowerName)
    {
        size_t len = strlen(lowerName);
        if (len < 6 || len >= 80)
            return false;
        if (lowerName[0] != 'd' || lowerName[1] < '0' || lowerName[1] > '9')
            return false;
        if (strcmp(lowerName + len - 4, ".bk2") != 0)
            return false;
        if (len >= 7 && strcmp(lowerName + len - 7, "_mv.bk2") == 0)
            return false;
        return true;
    }

    void RecordMovie(void* handle, const char* path, unsigned int flags)
    {
        if (!handle)
            return;
        const char* base = path ? path : "";
        for (const char* q = base; *q; ++q)
        {
            if (*q == '\\' || *q == '/')
                base = q + 1;
        }
        char lower[80] = {};
        size_t len = strlen(base);
        if (len >= sizeof(lower))
            len = sizeof(lower) - 1;
        for (size_t i = 0; i < len; ++i)
        {
            char c = base[i];
            if (c >= 'A' && c <= 'Z')
                c = static_cast<char>(c - 'A' + 'a');
            lower[i] = c;
        }
        const bool graded = IsStoryMovie(lower);

        const LONG64 value = static_cast<LONG64>(reinterpret_cast<uintptr_t>(handle));
        MovieEntry* slot = nullptr;
        for (int i = 0; i < kMaxMovieEntries; ++i)
        {
            if (InterlockedCompareExchange64(&g_movies[i].handle, 0, 0) == value)
            {
                slot = &g_movies[i];
                break;
            }
        }
        if (!slot)
        {
            for (int i = 0; i < kMaxMovieEntries; ++i)
            {
                if (InterlockedCompareExchange64(&g_movies[i].handle, 0, 0) == 0)
                {
                    slot = &g_movies[i];
                    break;
                }
            }
        }
        if (!slot)
            slot = &g_movies[0];
        strncpy_s(slot->name, sizeof(slot->name), lower, _TRUNCATE);
        InterlockedExchange(&slot->graded, graded ? 1 : 0);
        InterlockedExchange(&slot->logged, 0);
        InterlockedExchange64(&slot->handle, static_cast<LONG64>(reinterpret_cast<uintptr_t>(handle)));

        char line[160];
        wsprintfA(line, "FMV open: %s (flags 0x%x) -> %s", slot->name, flags, graded ? "graded" : "untouched");
        Log(line);
    }

    void ForgetMovie(void* handle)
    {
        if (!handle)
            return;
        const LONG64 value = static_cast<LONG64>(reinterpret_cast<uintptr_t>(handle));
        for (int i = 0; i < kMaxMovieEntries; ++i)
        {
            if (InterlockedCompareExchange64(&g_movies[i].handle, 0, value) == value)
                break;
        }
    }

    MovieEntry* FindMovie(void* handle)
    {
        const LONG64 value = static_cast<LONG64>(reinterpret_cast<uintptr_t>(handle));
        for (int i = 0; i < kMaxMovieEntries; ++i)
        {
            if (InterlockedCompareExchange64(&g_movies[i].handle, 0, 0) == value)
                return &g_movies[i];
        }
        return nullptr;
    }

    void* __fastcall HookBinkOpen(const char* path, unsigned int flags)
    {
        BinkOpenFn original = g_originalBinkOpen;
        void* handle = original ? original(path, flags) : nullptr;
        RecordMovie(handle, path, flags);
        return handle;
    }

    void __fastcall HookBinkClose(void* handle)
    {
        ForgetMovie(handle);
        BinkCloseFn original = g_originalBinkClose;
        if (original)
            original(handle);
    }

    // ---- YCbCr plane grade -------------------------------------------------

    uint8_t* g_crScratch = nullptr;
    uint8_t* g_cbScratch = nullptr;
    size_t g_scratchSize = 0;
    volatile LONG g_scratchFailLogged = 0;

    bool EnsureScratch(size_t need)
    {
        if (g_scratchSize >= need)
            return true;
        const size_t cap = (need + 0xFFFFF) & ~static_cast<size_t>(0xFFFFF);
        uint8_t* cr = static_cast<uint8_t*>(VirtualAlloc(nullptr, cap, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
        uint8_t* cb = static_cast<uint8_t*>(VirtualAlloc(nullptr, cap, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
        if (!cr || !cb)
        {
            if (cr)
                VirtualFree(cr, 0, MEM_RELEASE);
            if (cb)
                VirtualFree(cb, 0, MEM_RELEASE);
            if (InterlockedExchange(&g_scratchFailLogged, 1) == 0)
                Log("FMV grade: scratch allocation failed; frame left untouched");
            return false;
        }
        if (g_crScratch)
            VirtualFree(g_crScratch, 0, MEM_RELEASE);
        if (g_cbScratch)
            VirtualFree(g_cbScratch, 0, MEM_RELEASE);
        g_crScratch = cr;
        g_cbScratch = cb;
        g_scratchSize = cap;
        return true;
    }

    uint64_t SumBytes(const uint8_t* plane, uint32_t pitch, uint32_t w, uint32_t h)
    {
        uint64_t total = 0;
        const __m128i zero = _mm_setzero_si128();
        for (uint32_t y = 0; y < h; ++y)
        {
            const uint8_t* row = plane + static_cast<size_t>(y) * pitch;
            __m128i acc = _mm_setzero_si128();
            uint32_t x = 0;
            for (; x + 16 <= w; x += 16)
            {
                __m128i v = _mm_loadu_si128(reinterpret_cast<const __m128i*>(row + x));
                acc = _mm_add_epi64(acc, _mm_sad_epu8(v, zero));
            }
            total += static_cast<uint64_t>(_mm_cvtsi128_si64(acc));
            total += static_cast<uint64_t>(_mm_cvtsi128_si64(_mm_srli_si128(acc, 8)));
            for (; x < w; ++x)
                total += row[x];
        }
        return total;
    }

    void Inv3(const double m[3][3], double inv[3][3])
    {
        const double c00 = m[1][1] * m[2][2] - m[1][2] * m[2][1];
        const double c01 = m[1][2] * m[2][0] - m[1][0] * m[2][2];
        const double c02 = m[1][0] * m[2][1] - m[1][1] * m[2][0];
        const double det = m[0][0] * c00 + m[0][1] * c01 + m[0][2] * c02;
        if (det == 0.0)
            return;
        const double id = 1.0 / det;
        inv[0][0] = c00 * id;
        inv[1][0] = c01 * id;
        inv[2][0] = c02 * id;
        inv[0][1] = (m[0][2] * m[2][1] - m[0][1] * m[2][2]) * id;
        inv[1][1] = (m[0][0] * m[2][2] - m[0][2] * m[2][0]) * id;
        inv[2][1] = (m[0][1] * m[2][0] - m[0][0] * m[2][1]) * id;
        inv[0][2] = (m[0][1] * m[1][2] - m[0][2] * m[1][1]) * id;
        inv[1][2] = (m[0][2] * m[1][0] - m[0][0] * m[1][2]) * id;
        inv[2][2] = (m[0][0] * m[1][1] - m[0][1] * m[1][0]) * id;
    }

    // Per-frame grade parameters from the frame's mean Y/Cr/Cb (0..255).
    // Grey-world diagonal RGB gains (mean -> neutral, luminance preserved),
    // identical in form to grade C, gated to warm casts only and capped at
    // grade C's gain ratio. The saturation term (kFmvDesat) is applied to every
    // story frame; frames without a warm cast get the saturation boost only.
    bool ComputeGradeParams(double meanY, double meanCr, double meanCb, float T[3][3], float o[3])
    {
        const double warm = 128.0 - meanCb;
        double gate = (warm - kFmvWarmLo) / (kFmvWarmHi - kFmvWarmLo);
        if (gate > 1.0)
            gate = 1.0;

        double g2[3] = { 1.0, 1.0, 1.0 };
        if (gate > 0.0)
        {
            const double y = meanY;
            const double cr = meanCr - 128.0;
            const double cb = meanCb - 128.0;
            const double R = y + 1.402 * cr;
            const double G = y - 0.714136 * cr - 0.344136 * cb;
            const double B = y + 1.772 * cb;
            double g[3] = { y / (R > kFmvMinMean ? R : kFmvMinMean),
                            y / (G > kFmvMinMean ? G : kFmvMinMean),
                            y / (B > kFmvMinMean ? B : kFmvMinMean) };
            for (int i = 0; i < 3; ++i)
            {
                if (g[i] < 0.2) g[i] = 0.2;
                if (g[i] > 5.0) g[i] = 5.0;
            }
            double l[3] = { log(g[0]), log(g[1]), log(g[2]) };
            const double lm = 0.299 * l[0] + 0.587 * l[1] + 0.114 * l[2];
            double lmin = l[0], lmax = l[0];
            for (int i = 1; i < 3; ++i)
            {
                if (l[i] < lmin) lmin = l[i];
                if (l[i] > lmax) lmax = l[i];
            }
            const double spread = lmax - lmin;
            const double scale = spread > kFmvMaxLogSpread ? kFmvMaxLogSpread / spread : 1.0;
            const double t = kFmvStrength * gate * scale;
            for (int i = 0; i < 3; ++i)
                g2[i] = exp(lm + t * (l[i] - lm));
        }

        // RGB grade A = ((1-desat) I + desat * 1 * w^T) * diag(g2): white
        // balance first (mean -> neutral), then saturation around luma, so the
        // post-grade mean stays neutral even with negative desat (boost).
        static const double w[3] = { 0.59, 0.30, 0.11 };
        double A[3][3];
        for (int r = 0; r < 3; ++r)
        {
            for (int c = 0; c < 3; ++c)
            {
                const double m1 = (r == c ? (1.0 - kFmvDesat) : 0.0) + kFmvDesat * w[c];
                A[r][c] = m1 * g2[c];
            }
        }
        // Full-range BT.601: rgb = M * ycc + c0 (0..255 units)
        static const double M[3][3] = {
            { 1.0, 1.402, 0.0 },
            { 1.0, -0.714136, -0.344136 },
            { 1.0, 0.0, 1.772 }
        };
        double Mi[3][3] = {};
        Inv3(M, Mi);
        double c0[3];
        for (int r = 0; r < 3; ++r)
            c0[r] = M[r][1] * -128.0 + M[r][2] * -128.0;
        double AM[3][3], Ac0[3];
        for (int r = 0; r < 3; ++r)
        {
            for (int c = 0; c < 3; ++c)
                AM[r][c] = A[r][0] * M[0][c] + A[r][1] * M[1][c] + A[r][2] * M[2][c];
            Ac0[r] = A[r][0] * c0[0] + A[r][1] * c0[1] + A[r][2] * c0[2] - c0[r];
        }
        for (int r = 0; r < 3; ++r)
        {
            for (int c = 0; c < 3; ++c)
                T[r][c] = static_cast<float>(Mi[r][0] * AM[0][c] + Mi[r][1] * AM[1][c] + Mi[r][2] * AM[2][c]);
            o[r] = static_cast<float>(Mi[r][0] * Ac0[0] + Mi[r][1] * Ac0[1] + Mi[r][2] * Ac0[2]);
        }
        return true;
    }

    inline uint8_t ToByte(float v)
    {
        int i = static_cast<int>(v + 0.5f);
        if (i < 0) i = 0;
        if (i > 255) i = 255;
        return static_cast<uint8_t>(i);
    }

    // Applies the affine YCbCr transform (T, o) in place to the three planes.
    // Chroma rows use the 2x2 luma average of their sample block for the Y
    // term; Y uses nearest chroma replication, matching the bink_ycbcr shader.
    bool CpuHasAvx2()
    {
        int r[4] = {};
        __cpuid(r, 0);
        if (r[0] < 7)
            return false;
        __cpuidex(r, 1, 0);
        if ((r[2] & (1 << 27)) == 0 || (r[2] & (1 << 28)) == 0)
            return false;
        if ((_xgetbv(0) & 6) != 6)
            return false;
        __cpuidex(r, 7, 0);
        return (r[1] & (1 << 5)) != 0;
    }

    const uint32_t kMaxGradeStripes = 4;

    struct GradeJob
    {
        uint8_t* yPtr; uint32_t yPitch;
        uint8_t* crPtr; uint32_t crPitch;
        uint8_t* cbPtr; uint32_t cbPitch;
        uint32_t yw, yh, uw, uh, uvStride;
        float T[3][3];
        float o[3];
        uint32_t stripes;
    };

    GradeJob g_gradeJob;
    HANDLE g_gradeWorkerEvent[kMaxGradeStripes] = {};
    HANDLE g_gradeDoneEvent = nullptr;
    volatile LONG g_gradePending = 0;
    volatile LONG g_gradePoolInit = 0;
    uint32_t g_gradeStripes = 1;

    inline __m128i PackFloats16(__m256 lo, __m256 hi)
    {
        const __m256i ilo = _mm256_cvtps_epi32(lo);
        const __m256i ihi = _mm256_cvtps_epi32(hi);
        const __m128i w0 = _mm_packs_epi32(_mm256_castsi256_si128(ilo), _mm256_extracti128_si256(ilo, 1));
        const __m128i w1 = _mm_packs_epi32(_mm256_castsi256_si128(ihi), _mm256_extracti128_si256(ihi, 1));
        return _mm_packus_epi16(w0, w1);
    }

    // Grades one horizontal stripe; stripes only touch their own rows (Y rows
    // 2*cyBegin..2*cyEnd-1, chroma rows cyBegin..cyEnd-1) so they run in parallel.
    void GradeStripeAvx2(const GradeJob& job, uint32_t stripe, uint32_t stripes)
    {
        uint8_t* const yPtr = job.yPtr;
        const uint32_t yPitch = job.yPitch;
        uint8_t* const crPtr = job.crPtr;
        const uint32_t crPitch = job.crPitch;
        uint8_t* const cbPtr = job.cbPtr;
        const uint32_t cbPitch = job.cbPitch;
        const uint32_t yw = job.yw, yh = job.yh, uw = job.uw, uh = job.uh;
        const uint32_t uvStride = job.uvStride;
        const float (*T)[3] = job.T;
        const float* o = job.o;
        const uint32_t cyBegin = static_cast<uint32_t>(static_cast<uint64_t>(uh) * stripe / stripes);
        const uint32_t cyEnd = static_cast<uint32_t>(static_cast<uint64_t>(uh) * (stripe + 1) / stripes);
        const uint32_t yBegin = cyBegin * 2;
        const uint32_t yEnd = (stripe + 1 == stripes) ? yh : cyEnd * 2;
        const __m256 t00 = _mm256_set1_ps(T[0][0]), t01 = _mm256_set1_ps(T[0][1]), t02 = _mm256_set1_ps(T[0][2]);
        const __m256 t10 = _mm256_set1_ps(T[1][0]), t11 = _mm256_set1_ps(T[1][1]), t12 = _mm256_set1_ps(T[1][2]);
        const __m256 t20 = _mm256_set1_ps(T[2][0]), t21 = _mm256_set1_ps(T[2][1]), t22 = _mm256_set1_ps(T[2][2]);
        const __m256 o0 = _mm256_set1_ps(o[0]), o1 = _mm256_set1_ps(o[1]), o2 = _mm256_set1_ps(o[2]);
        const __m256i maskEven = _mm256_set1_epi16(0x00FF);

        // Chroma planes -> scratch (needs original Y and original Cr/Cb).
        for (uint32_t cy = cyBegin; cy < cyEnd; ++cy)
        {
            const uint8_t* y0 = yPtr + static_cast<size_t>(cy * 2) * yPitch;
            const uint8_t* y1 = y0 + yPitch;
            const uint8_t* crRow = crPtr + static_cast<size_t>(cy) * crPitch;
            const uint8_t* cbRow = cbPtr + static_cast<size_t>(cy) * cbPitch;
            uint8_t* crOut = g_crScratch + static_cast<size_t>(cy) * uvStride;
            uint8_t* cbOut = g_cbScratch + static_cast<size_t>(cy) * uvStride;
            uint32_t cx = 0;
            for (; cx + 16 <= uw; cx += 16)
            {
                const __m256i a = _mm256_avg_epu8(_mm256_loadu_si256(reinterpret_cast<const __m256i*>(y0 + 2 * cx)),
                                                   _mm256_loadu_si256(reinterpret_cast<const __m256i*>(y1 + 2 * cx)));
                const __m256i yavg = _mm256_srli_epi16(_mm256_add_epi16(_mm256_and_si256(a, maskEven), _mm256_srli_epi16(a, 8)), 1);
                const __m256 ylo = _mm256_cvtepi32_ps(_mm256_cvtepu16_epi32(_mm256_castsi256_si128(yavg)));
                const __m256 yhi = _mm256_cvtepi32_ps(_mm256_cvtepu16_epi32(_mm256_extracti128_si256(yavg, 1)));

                const __m128i crB = _mm_loadu_si128(reinterpret_cast<const __m128i*>(crRow + cx));
                const __m128i cbB = _mm_loadu_si128(reinterpret_cast<const __m128i*>(cbRow + cx));
                const __m256 crlo = _mm256_cvtepi32_ps(_mm256_cvtepu8_epi32(crB));
                const __m256 crhi = _mm256_cvtepi32_ps(_mm256_cvtepu8_epi32(_mm_srli_si128(crB, 8)));
                const __m256 cblo = _mm256_cvtepi32_ps(_mm256_cvtepu8_epi32(cbB));
                const __m256 cbhi = _mm256_cvtepi32_ps(_mm256_cvtepu8_epi32(_mm_srli_si128(cbB, 8)));

                const __m256 rLo = _mm256_add_ps(_mm256_add_ps(_mm256_mul_ps(t10, ylo), _mm256_mul_ps(t11, crlo)), _mm256_add_ps(_mm256_mul_ps(t12, cblo), o1));
                const __m256 rHi = _mm256_add_ps(_mm256_add_ps(_mm256_mul_ps(t10, yhi), _mm256_mul_ps(t11, crhi)), _mm256_add_ps(_mm256_mul_ps(t12, cbhi), o1));
                const __m256 bLo = _mm256_add_ps(_mm256_add_ps(_mm256_mul_ps(t20, ylo), _mm256_mul_ps(t21, crlo)), _mm256_add_ps(_mm256_mul_ps(t22, cblo), o2));
                const __m256 bHi = _mm256_add_ps(_mm256_add_ps(_mm256_mul_ps(t20, yhi), _mm256_mul_ps(t21, crhi)), _mm256_add_ps(_mm256_mul_ps(t22, cbhi), o2));
                _mm_storeu_si128(reinterpret_cast<__m128i*>(crOut + cx), PackFloats16(rLo, rHi));
                _mm_storeu_si128(reinterpret_cast<__m128i*>(cbOut + cx), PackFloats16(bLo, bHi));
            }
            for (; cx < uw; ++cx)
            {
                const float yv = 0.25f * (y0[2 * cx] + y0[2 * cx + 1] + y1[2 * cx] + y1[2 * cx + 1]);
                const float crv = static_cast<float>(crRow[cx]);
                const float cbv = static_cast<float>(cbRow[cx]);
                crOut[cx] = ToByte(T[1][0] * yv + T[1][1] * crv + T[1][2] * cbv + o[1]);
                cbOut[cx] = ToByte(T[2][0] * yv + T[2][1] * crv + T[2][2] * cbv + o[2]);
            }
        }

        // Luma plane in place (needs original chroma).
        for (uint32_t y = yBegin; y < yEnd; ++y)
        {
            uint8_t* yRow = yPtr + static_cast<size_t>(y) * yPitch;
            const uint32_t cRow = (y >> 1) < uh ? (y >> 1) : (uh - 1);
            const uint8_t* crRow = crPtr + static_cast<size_t>(cRow) * crPitch;
            const uint8_t* cbRow = cbPtr + static_cast<size_t>(cRow) * cbPitch;
            uint32_t x = 0;
            for (; x + 16 <= yw && (x >> 1) + 8 <= uw; x += 16)
            {
                const __m128i cr8 = _mm_loadl_epi64(reinterpret_cast<const __m128i*>(crRow + (x >> 1)));
                const __m128i cb8 = _mm_loadl_epi64(reinterpret_cast<const __m128i*>(cbRow + (x >> 1)));
                const __m128i crDup = _mm_unpacklo_epi8(cr8, cr8);
                const __m128i cbDup = _mm_unpacklo_epi8(cb8, cb8);
                const __m256 crlo = _mm256_cvtepi32_ps(_mm256_cvtepu8_epi32(crDup));
                const __m256 crhi = _mm256_cvtepi32_ps(_mm256_cvtepu8_epi32(_mm_srli_si128(crDup, 8)));
                const __m256 cblo = _mm256_cvtepi32_ps(_mm256_cvtepu8_epi32(cbDup));
                const __m256 cbhi = _mm256_cvtepi32_ps(_mm256_cvtepu8_epi32(_mm_srli_si128(cbDup, 8)));
                const __m128i yB = _mm_loadu_si128(reinterpret_cast<const __m128i*>(yRow + x));
                const __m256 ylo = _mm256_cvtepi32_ps(_mm256_cvtepu8_epi32(yB));
                const __m256 yhi = _mm256_cvtepi32_ps(_mm256_cvtepu8_epi32(_mm_srli_si128(yB, 8)));
                const __m256 vLo = _mm256_add_ps(_mm256_add_ps(_mm256_mul_ps(t00, ylo), _mm256_mul_ps(t01, crlo)), _mm256_add_ps(_mm256_mul_ps(t02, cblo), o0));
                const __m256 vHi = _mm256_add_ps(_mm256_add_ps(_mm256_mul_ps(t00, yhi), _mm256_mul_ps(t01, crhi)), _mm256_add_ps(_mm256_mul_ps(t02, cbhi), o0));
                _mm_storeu_si128(reinterpret_cast<__m128i*>(yRow + x), PackFloats16(vLo, vHi));
            }
            for (; x < yw; ++x)
            {
                const float yv = static_cast<float>(yRow[x]);
                const float crv = static_cast<float>(crRow[x >> 1]);
                const float cbv = static_cast<float>(cbRow[x >> 1]);
                yRow[x] = ToByte(T[0][0] * yv + T[0][1] * crv + T[0][2] * cbv + o[0]);
            }
        }

        // Publish graded chroma planes.
        for (uint32_t cy = cyBegin; cy < cyEnd; ++cy)
        {
            memcpy(crPtr + static_cast<size_t>(cy) * crPitch, g_crScratch + static_cast<size_t>(cy) * uvStride, uw);
            memcpy(cbPtr + static_cast<size_t>(cy) * cbPitch, g_cbScratch + static_cast<size_t>(cy) * uvStride, uw);
        }
        _mm256_zeroupper();
    }

    DWORD WINAPI GradeWorkerProc(LPVOID param)
    {
        const uint32_t index = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(param));
        const HANDLE wake = g_gradeWorkerEvent[index];
        for (;;)
        {
            WaitForSingleObject(wake, INFINITE);
            const GradeJob* job = &g_gradeJob;
            GradeStripeAvx2(*job, index, job->stripes);
            if (InterlockedDecrement(&g_gradePending) == 0)
                SetEvent(g_gradeDoneEvent);
        }
    }

    void EnsureGradeThreads()
    {
        if (InterlockedCompareExchange(&g_gradePoolInit, 1, 0) != 0)
            return;
        SYSTEM_INFO si = {};
        GetSystemInfo(&si);
        const uint32_t n = si.dwNumberOfProcessors;
        uint32_t stripes = n >= 8 ? kMaxGradeStripes : (n >= 4 ? 3 : (n >= 2 ? 2 : 1));
        g_gradeDoneEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        if (!g_gradeDoneEvent)
            stripes = 1;
        for (uint32_t i = 1; i < stripes; ++i)
        {
            g_gradeWorkerEvent[i] = CreateEventW(nullptr, FALSE, FALSE, nullptr);
            HANDLE thread = nullptr;
            if (g_gradeWorkerEvent[i])
                thread = CreateThread(nullptr, 0, GradeWorkerProc, reinterpret_cast<LPVOID>(static_cast<uintptr_t>(i)), 0, nullptr);
            if (thread)
                CloseHandle(thread);
            else
            {
                stripes = i;
                break;
            }
        }
        g_gradeStripes = stripes;
        InterlockedExchange(&g_gradePoolInit, 2);
    }

    bool GradePlanesAvx2(uint8_t* yPtr, uint32_t yPitch,
                         uint8_t* crPtr, uint32_t crPitch,
                         uint8_t* cbPtr, uint32_t cbPitch,
                         uint32_t yw, uint32_t yh, uint32_t uw, uint32_t uh,
                         const float T[3][3], const float o[3])
    {
        EnsureGradeThreads();
        GradeJob& job = g_gradeJob;
        job.yPtr = yPtr; job.yPitch = yPitch;
        job.crPtr = crPtr; job.crPitch = crPitch;
        job.cbPtr = cbPtr; job.cbPitch = cbPitch;
        job.yw = yw; job.yh = yh; job.uw = uw; job.uh = uh;
        job.uvStride = (uw + 15u) & ~15u;
        memcpy(job.T, T, sizeof(job.T));
        memcpy(job.o, o, sizeof(job.o));
        const uint32_t stripes = g_gradeStripes;
        job.stripes = stripes;
        if (stripes <= 1)
        {
            GradeStripeAvx2(job, 0, 1);
            return true;
        }
        InterlockedExchange(&g_gradePending, static_cast<LONG>(stripes));
        for (uint32_t i = 1; i < stripes; ++i)
            SetEvent(g_gradeWorkerEvent[i]);
        GradeStripeAvx2(job, 0, stripes);
        if (InterlockedDecrement(&g_gradePending) != 0)
            WaitForSingleObject(g_gradeDoneEvent, INFINITE);
        return true;
    }

    bool GradePlanesSse2(uint8_t* yPtr, uint32_t yPitch,
                         uint8_t* crPtr, uint32_t crPitch,
                         uint8_t* cbPtr, uint32_t cbPitch,
                         uint32_t yw, uint32_t yh, uint32_t uw, uint32_t uh,
                         const float T[3][3], const float o[3])
    {
        const uint32_t uvStride = (uw + 15u) & ~15u;

        const __m128 t00 = _mm_set1_ps(T[0][0]), t01 = _mm_set1_ps(T[0][1]), t02 = _mm_set1_ps(T[0][2]);
        const __m128 t10 = _mm_set1_ps(T[1][0]), t11 = _mm_set1_ps(T[1][1]), t12 = _mm_set1_ps(T[1][2]);
        const __m128 t20 = _mm_set1_ps(T[2][0]), t21 = _mm_set1_ps(T[2][1]), t22 = _mm_set1_ps(T[2][2]);
        const __m128 o0 = _mm_set1_ps(o[0]), o1 = _mm_set1_ps(o[1]), o2 = _mm_set1_ps(o[2]);
        const __m128i zero = _mm_setzero_si128();
        const __m128i maskEven = _mm_set1_epi16(0x00FF);

        // Chroma planes -> scratch (needs original Y and original Cr/Cb).
        for (uint32_t cy = 0; cy < uh; ++cy)
        {
            const uint8_t* y0 = yPtr + static_cast<size_t>(cy * 2) * yPitch;
            const uint8_t* y1 = y0 + yPitch;
            const uint8_t* crRow = crPtr + static_cast<size_t>(cy) * crPitch;
            const uint8_t* cbRow = cbPtr + static_cast<size_t>(cy) * cbPitch;
            uint8_t* crOut = g_crScratch + static_cast<size_t>(cy) * uvStride;
            uint8_t* cbOut = g_cbScratch + static_cast<size_t>(cy) * uvStride;
            uint32_t cx = 0;
            for (; cx + 8 <= uw; cx += 8)
            {
                __m128i a = _mm_avg_epu8(_mm_loadu_si128(reinterpret_cast<const __m128i*>(y0 + 2 * cx)),
                                         _mm_loadu_si128(reinterpret_cast<const __m128i*>(y1 + 2 * cx)));
                __m128i yavg = _mm_srli_epi16(_mm_add_epi16(_mm_and_si128(a, maskEven), _mm_srli_epi16(a, 8)), 1);
                __m128 ylo = _mm_cvtepi32_ps(_mm_unpacklo_epi16(yavg, zero));
                __m128 yhi = _mm_cvtepi32_ps(_mm_unpackhi_epi16(yavg, zero));

                __m128i crW = _mm_unpacklo_epi8(_mm_loadl_epi64(reinterpret_cast<const __m128i*>(crRow + cx)), zero);
                __m128i cbW = _mm_unpacklo_epi8(_mm_loadl_epi64(reinterpret_cast<const __m128i*>(cbRow + cx)), zero);
                __m128 crlo = _mm_cvtepi32_ps(_mm_unpacklo_epi16(crW, zero));
                __m128 crhi = _mm_cvtepi32_ps(_mm_unpackhi_epi16(crW, zero));
                __m128 cblo = _mm_cvtepi32_ps(_mm_unpacklo_epi16(cbW, zero));
                __m128 cbhi = _mm_cvtepi32_ps(_mm_unpackhi_epi16(cbW, zero));

                __m128 rLo = _mm_add_ps(_mm_add_ps(_mm_mul_ps(t10, ylo), _mm_mul_ps(t11, crlo)), _mm_add_ps(_mm_mul_ps(t12, cblo), o1));
                __m128 rHi = _mm_add_ps(_mm_add_ps(_mm_mul_ps(t10, yhi), _mm_mul_ps(t11, crhi)), _mm_add_ps(_mm_mul_ps(t12, cbhi), o1));
                __m128 bLo = _mm_add_ps(_mm_add_ps(_mm_mul_ps(t20, ylo), _mm_mul_ps(t21, crlo)), _mm_add_ps(_mm_mul_ps(t22, cblo), o2));
                __m128 bHi = _mm_add_ps(_mm_add_ps(_mm_mul_ps(t20, yhi), _mm_mul_ps(t21, crhi)), _mm_add_ps(_mm_mul_ps(t22, cbhi), o2));
                __m128i r8 = _mm_packus_epi16(_mm_packs_epi32(_mm_cvtps_epi32(rLo), _mm_cvtps_epi32(rHi)), zero);
                __m128i b8 = _mm_packus_epi16(_mm_packs_epi32(_mm_cvtps_epi32(bLo), _mm_cvtps_epi32(bHi)), zero);
                _mm_storel_epi64(reinterpret_cast<__m128i*>(crOut + cx), r8);
                _mm_storel_epi64(reinterpret_cast<__m128i*>(cbOut + cx), b8);
            }
            for (; cx < uw; ++cx)
            {
                const float yv = 0.25f * (y0[2 * cx] + y0[2 * cx + 1] + y1[2 * cx] + y1[2 * cx + 1]);
                const float crv = static_cast<float>(crRow[cx]);
                const float cbv = static_cast<float>(cbRow[cx]);
                crOut[cx] = ToByte(T[1][0] * yv + T[1][1] * crv + T[1][2] * cbv + o[1]);
                cbOut[cx] = ToByte(T[2][0] * yv + T[2][1] * crv + T[2][2] * cbv + o[2]);
            }
        }

        // Luma plane in place (needs original chroma).
        for (uint32_t y = 0; y < yh; ++y)
        {
            uint8_t* yRow = yPtr + static_cast<size_t>(y) * yPitch;
            const uint8_t* crRow = crPtr + static_cast<size_t>(y >> 1) * crPitch;
            const uint8_t* cbRow = cbPtr + static_cast<size_t>(y >> 1) * cbPitch;
            uint32_t x = 0;
            for (; x + 8 <= yw && (x >> 1) + 4 <= uw; x += 8)
            {
                int crv = 0, cbv = 0;
                memcpy(&crv, crRow + (x >> 1), 4);
                memcpy(&cbv, cbRow + (x >> 1), 4);
                __m128i crW = _mm_unpacklo_epi8(_mm_cvtsi32_si128(crv), zero);
                __m128i cbW = _mm_unpacklo_epi8(_mm_cvtsi32_si128(cbv), zero);
                __m128i crDup = _mm_unpacklo_epi16(crW, crW);
                __m128i cbDup = _mm_unpacklo_epi16(cbW, cbW);
                __m128 crlo = _mm_cvtepi32_ps(_mm_unpacklo_epi16(crDup, zero));
                __m128 crhi = _mm_cvtepi32_ps(_mm_unpackhi_epi16(crDup, zero));
                __m128 cblo = _mm_cvtepi32_ps(_mm_unpacklo_epi16(cbDup, zero));
                __m128 cbhi = _mm_cvtepi32_ps(_mm_unpackhi_epi16(cbDup, zero));
                __m128i yW = _mm_unpacklo_epi8(_mm_loadl_epi64(reinterpret_cast<const __m128i*>(yRow + x)), zero);
                __m128 ylo = _mm_cvtepi32_ps(_mm_unpacklo_epi16(yW, zero));
                __m128 yhi = _mm_cvtepi32_ps(_mm_unpackhi_epi16(yW, zero));
                __m128 vLo = _mm_add_ps(_mm_add_ps(_mm_mul_ps(t00, ylo), _mm_mul_ps(t01, crlo)), _mm_add_ps(_mm_mul_ps(t02, cblo), o0));
                __m128 vHi = _mm_add_ps(_mm_add_ps(_mm_mul_ps(t00, yhi), _mm_mul_ps(t01, crhi)), _mm_add_ps(_mm_mul_ps(t02, cbhi), o0));
                __m128i out8 = _mm_packus_epi16(_mm_packs_epi32(_mm_cvtps_epi32(vLo), _mm_cvtps_epi32(vHi)), zero);
                _mm_storel_epi64(reinterpret_cast<__m128i*>(yRow + x), out8);
            }
            for (; x < yw; ++x)
            {
                const float yv = static_cast<float>(yRow[x]);
                const float crv = static_cast<float>(crRow[x >> 1]);
                const float cbv = static_cast<float>(cbRow[x >> 1]);
                yRow[x] = ToByte(T[0][0] * yv + T[0][1] * crv + T[0][2] * cbv + o[0]);
            }
        }

        // Publish graded chroma planes.
        for (uint32_t cy = 0; cy < uh; ++cy)
        {
            memcpy(crPtr + static_cast<size_t>(cy) * crPitch, g_crScratch + static_cast<size_t>(cy) * uvStride, uw);
            memcpy(cbPtr + static_cast<size_t>(cy) * cbPitch, g_cbScratch + static_cast<size_t>(cy) * uvStride, uw);
        }
        return true;
    }

    bool GradePlanes(uint8_t* yPtr, uint32_t yPitch,
                     uint8_t* crPtr, uint32_t crPitch,
                     uint8_t* cbPtr, uint32_t cbPitch,
                     uint32_t yw, uint32_t yh, uint32_t uw, uint32_t uh,
                     const float T[3][3], const float o[3])
    {
        const uint32_t uvStride = (uw + 15u) & ~15u;
        if (!EnsureScratch(static_cast<size_t>(uvStride) * uh))
            return false;
        static const bool s_avx2 = CpuHasAvx2();
        if (s_avx2)
            return GradePlanesAvx2(yPtr, yPitch, crPtr, crPitch, cbPtr, cbPitch, yw, yh, uw, uh, T, o);
        return GradePlanesSse2(yPtr, yPitch, crPtr, crPitch, cbPtr, cbPitch, yw, yh, uw, uh, T, o);
    }

    void GradePlayerFrame(uint8_t* player)
    {
        void* handle = *reinterpret_cast<void**>(player + kPlayerBinkHandle);
        if (!handle)
            return;
        MovieEntry* entry = FindMovie(handle);
        if (!entry || !entry->graded)
            return;

        const uint32_t index = *reinterpret_cast<uint32_t*>(player + kPlayerFrameIndex);
        if (index >= kMaxFrameBuffers)
            return;
        uint8_t* frame = player + kPlayerFrames + static_cast<size_t>(index) * kFrameStride;
        uint8_t* yPtr = *reinterpret_cast<uint8_t**>(frame + 0 * kFrameSlotSize);
        const uint32_t yPitch = *reinterpret_cast<uint32_t*>(frame + 0 * kFrameSlotSize + 0x0c);
        uint8_t* crPtr = *reinterpret_cast<uint8_t**>(frame + 1 * kFrameSlotSize);
        const uint32_t crPitch = *reinterpret_cast<uint32_t*>(frame + 1 * kFrameSlotSize + 0x0c);
        uint8_t* cbPtr = *reinterpret_cast<uint8_t**>(frame + 2 * kFrameSlotSize);
        const uint32_t cbPitch = *reinterpret_cast<uint32_t*>(frame + 2 * kFrameSlotSize + 0x0c);
        const uint32_t yw = *reinterpret_cast<uint32_t*>(player + kPlayerYW);
        const uint32_t yh = *reinterpret_cast<uint32_t*>(player + kPlayerYH);
        const uint32_t uw = *reinterpret_cast<uint32_t*>(player + kPlayerUVW);
        const uint32_t uh = *reinterpret_cast<uint32_t*>(player + kPlayerUVH);
        if (!yPtr || !crPtr || !cbPtr)
            return;
        if (yw == 0 || yh == 0 || uw == 0 || uh == 0 || yw > kMaxPlaneDim || yh > kMaxPlaneDim || uw > kMaxPlaneDim || uh > kMaxPlaneDim)
            return;
        if (yPitch < yw || crPitch < uw || cbPitch < uw)
            return;
        if (uw * 2 > yw || uh * 2 > yh)
            return;

        const double meanY = static_cast<double>(SumBytes(yPtr, yPitch, yw, yh)) / (static_cast<double>(yw) * yh);
        const double meanCr = static_cast<double>(SumBytes(crPtr, crPitch, uw, uh)) / (static_cast<double>(uw) * uh);
        const double meanCb = static_cast<double>(SumBytes(cbPtr, cbPitch, uw, uh)) / (static_cast<double>(uw) * uh);

        float T[3][3], o[3];
        if (!ComputeGradeParams(meanY, meanCr, meanCb, T, o))
            return;
        if (!GradePlanes(yPtr, yPitch, crPtr, crPitch, cbPtr, cbPitch, yw, yh, uw, uh, T, o))
            return;

        if (InterlockedExchange(&entry->logged, 1) == 0)
        {
            char line[160];
            wsprintfA(line, "FMV grade active: %s %lux%lu (mean Y=%.1f Cr=%.1f Cb=%.1f)",
                      entry->name, static_cast<unsigned long>(yw), static_cast<unsigned long>(yh), meanY, meanCr, meanCb);
            Log(line);
        }
    }

    void* __fastcall HookFrameUpload(unsigned int slotWord)
    {
        uint8_t* base = g_gameBase;
        uint8_t* player = nullptr;
        void* arg = nullptr;
        if (base)
        {
            player = *reinterpret_cast<uint8_t**>(base + kPlayerGlobalRva);
            arg = *reinterpret_cast<void**>(base + kUploadArgGlobalRva);
            if (player)
                GradePlayerFrame(player);
        }
        typedef void*(__fastcall* UploadFn)(void* player, void* arg, unsigned int slotWord);
        UploadFn upload = reinterpret_cast<UploadFn>(base + kUploadFuncRva);
        return upload(player, arg, slotWord & 0xFFFFu);
    }

    bool InstallFrameThunkHook(uint8_t* gameBase)
    {
        uint8_t* target = gameBase + kFrameThunkRva;
        for (size_t i = 0; i < sizeof(kExpectedFrameThunk); ++i)
        {
            if (target[i] != kExpectedFrameThunk[i])
            {
                char line[128];
                wsprintfA(line, "FMV frame thunk bytes mismatch at mgs4.exe+0x%lx; hook not installed",
                          static_cast<unsigned long>(kFrameThunkRva));
                Log(line);
                return false;
            }
        }
        const size_t patchLen = 12;
        uint8_t patch[patchLen];
        memset(patch, 0x90, sizeof(patch));
        patch[0] = 0x48;
        patch[1] = 0xb8;
        const uint64_t hookAddress = reinterpret_cast<uint64_t>(&HookFrameUpload);
        memcpy(patch + 2, &hookAddress, sizeof(hookAddress));
        patch[10] = 0xff;
        patch[11] = 0xe0;

        DWORD oldProtect = 0;
        if (!VirtualProtect(target, patchLen, PAGE_EXECUTE_READWRITE, &oldProtect))
            return false;
        memcpy(target, patch, patchLen);
        FlushInstructionCache(GetCurrentProcess(), target, patchLen);
        VirtualProtect(target, patchLen, oldProtect, &oldProtect);
        return true;
    }

    bool PatchPointerSlot(uint8_t* gameBase, uint32_t slotRva, void* hook, void** original)
    {
        void** slot = reinterpret_cast<void**>(gameBase + slotRva);
        void* current = *slot;
        if (current == hook)
            return true;
        if (!current)
            return false;
        DWORD oldProtect = 0;
        if (!VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &oldProtect))
            return false;
        *original = current;
        InterlockedExchangePointer(slot, hook);
        VirtualProtect(slot, sizeof(void*), oldProtect, &oldProtect);
        FlushInstructionCache(GetCurrentProcess(), slot, sizeof(void*));
        return true;
    }

    DWORD WINAPI InstallThread(LPVOID)
    {
        HMODULE game = nullptr;
        for (int i = 0; i < 1200 && !game; ++i)
        {
            game = GetModuleHandleW(L"mgs4.exe");
            if (!game)
            {
                game = GetModuleHandleW(nullptr);
                if (game)
                {
                    wchar_t name[MAX_PATH] = {};
                    GetModuleFileNameW(game, name, MAX_PATH);
                    const wchar_t* base = wcsrchr(name, L'\\');
                    base = base ? base + 1 : name;
                    if (_wcsicmp(base, L"mgs4.exe") != 0)
                        game = nullptr;
                }
            }
            if (!game)
                Sleep(50);
        }
        if (!game)
        {
            Log("mgs4.exe module not found");
            return 0;
        }

        uint8_t* target = reinterpret_cast<uint8_t*>(game) + kUpdateRva;
        g_gameBase = reinterpret_cast<uint8_t*>(game);

        // .text is encrypted on disk and decrypted in memory shortly after start.
        bool ready = false;
        for (int i = 0; i < 2400; ++i)
        {
            if (MatchBytes(target))
            {
                ready = true;
                break;
            }
            Sleep(50);
        }
        if (!ready)
        {
            Log("target bytes did not match decrypted pattern; hook not installed");
            return 0;
        }

        if (InstallHook(target))
            Log("hook installed at mgs4.exe+0x7a2e90");
        else
            Log("InstallHook failed");

        if (InstallPresentSiteHook(reinterpret_cast<uint8_t*>(game)))
            Log("Present call site hook installed at mgs4.exe+0x562fd2");
        else
            Log("Present call site hook failed");

        if (InstallFrameThunkHook(reinterpret_cast<uint8_t*>(game)))
            Log("FMV frame thunk hook installed at mgs4.exe+0x2d4a70");
        else
            Log("FMV frame thunk hook failed");

        // The engine resolves bink2w64 exports into its rdata pointer table at
        // startup; wait until the BinkOpen/BinkClose slots are populated, then
        // redirect them (checked for up to ~30 minutes after launch).
        bool openHooked = false;
        bool closeHooked = false;
        for (int i = 0; i < 18000 && !(openHooked && closeHooked); ++i)
        {
            if (!openHooked)
                openHooked = PatchPointerSlot(reinterpret_cast<uint8_t*>(game), kBinkOpenSlotRva,
                                              reinterpret_cast<void*>(&HookBinkOpen),
                                              reinterpret_cast<void**>(&g_originalBinkOpen));
            if (!closeHooked)
                closeHooked = PatchPointerSlot(reinterpret_cast<uint8_t*>(game), kBinkCloseSlotRva,
                                               reinterpret_cast<void*>(&HookBinkClose),
                                               reinterpret_cast<void**>(&g_originalBinkClose));
            if (!(openHooked && closeHooked))
                Sleep(100);
        }
        if (openHooked && closeHooked)
            Log("FMV BinkOpen/BinkClose pointer hooks installed");
        else
            Log("FMV BinkOpen/BinkClose pointer hooks not installed: bink2w64 slots not found");

        return 0;
    }
}

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_ATTACH)
    {
        g_selfModule = module;
        DisableThreadLibraryCalls(module);
        HANDLE thread = CreateThread(nullptr, 0, InstallThread, nullptr, 0, nullptr);
        if (thread)
            CloseHandle(thread);
    }
    return TRUE;
}

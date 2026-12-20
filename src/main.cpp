// MGS4NoYellowFilter.asi
// Removes the yellow colour grade applied by the game's post-process filter pass
// while leaving noise, fade transitions, vignette and HDR pipeline intact.
//
// 1) Filter update hook (RVA 0x7a2e90, mgs4.exe Master Collection).
//    After the original update builds the CB0 staging block at [obj+0x310], this
//    hook overwrites the grading constants with a cooled neutral grade (grade C):
//      CB0[0] = (0.81, 0.895, 1.52, 0.10)  R/G/B gain, desaturation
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

#include <windows.h>
#include <stdint.h>
#include <string.h>
#include <wchar.h>
#include <d3d11.h>
#include <d3d11_1.h>
#include <dxgi.h>
#include <dxgi1_2.h>

namespace
{
    const uint32_t kUpdateRva = 0x7a2e90;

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
        cb[0] = 0.81f; cb[1] = 0.895f; cb[2] = 1.52f; cb[3] = 0.10f; // RGB gain, desaturation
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

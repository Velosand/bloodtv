// Windows playback for bloodtv.player: Media Foundation's media engine decodes, DirectComposition
// shows the picture under BloodTV's own controls.
//
// Blood draws each window in the DirectComposition tree above the window's children (the topmost
// one). Windows allows a second tree on the same window, below it, and the video goes there: a black
// backdrop with the picture letterboxed on it. That is what AVPlayerLayer under UiMetalView does on
// the Mac.
//
// Media Foundation is loaded on the first play, so starting BloodTV costs nothing, and Windows N
// editions, which come without it, still open and can say what is missing.
//
// Blood calls everything here from the window thread. The engine reports events on its own threads,
// and those only touch the counters in `Ear`.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef COBJMACROS
#define COBJMACROS
#endif
#ifndef UNICODE
#define UNICODE
#endif
#include <windows.h>
#include <initguid.h>
#include <objbase.h>
#include <oleauto.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mferror.h>
#include <mfmediaengine.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

// --- DirectComposition ---------------------------------------------------------------------------
// dcomp.h is C++ only. These are the methods used here, at their slots in the x64 vtables; where a
// method is overloaded, MSVC puts the overload declared last first.

typedef struct DcDevice DcDevice;
typedef struct DcTarget DcTarget;
typedef struct DcVisual DcVisual;
typedef struct DcSurface DcSurface;

typedef struct {
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(DcDevice *, REFIID, void **);
    ULONG (STDMETHODCALLTYPE *AddRef)(DcDevice *);
    ULONG (STDMETHODCALLTYPE *Release)(DcDevice *);
    HRESULT (STDMETHODCALLTYPE *Commit)(DcDevice *);
    void *wait_for_commit;
    void *frame_statistics;
    HRESULT (STDMETHODCALLTYPE *CreateTargetForHwnd)(DcDevice *, HWND, BOOL, DcTarget **);
    HRESULT (STDMETHODCALLTYPE *CreateVisual)(DcDevice *, DcVisual **);
    HRESULT (STDMETHODCALLTYPE *CreateSurface)(DcDevice *, UINT, UINT, DXGI_FORMAT, DXGI_ALPHA_MODE, DcSurface **);
    void *create_virtual_surface;
    HRESULT (STDMETHODCALLTYPE *CreateSurfaceFromHandle)(DcDevice *, HANDLE, IUnknown **);
} DcDeviceVtbl;
struct DcDevice { const DcDeviceVtbl *v; };

typedef struct {
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(DcTarget *, REFIID, void **);
    ULONG (STDMETHODCALLTYPE *AddRef)(DcTarget *);
    ULONG (STDMETHODCALLTYPE *Release)(DcTarget *);
    HRESULT (STDMETHODCALLTYPE *SetRoot)(DcTarget *, DcVisual *);
} DcTargetVtbl;
struct DcTarget { const DcTargetVtbl *v; };

typedef struct { float m11, m12, m21, m22, dx, dy; } DcMatrix;

typedef struct {
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(DcVisual *, REFIID, void **);
    ULONG (STDMETHODCALLTYPE *AddRef)(DcVisual *);
    ULONG (STDMETHODCALLTYPE *Release)(DcVisual *);
    void *offset_x_animation;
    HRESULT (STDMETHODCALLTYPE *SetOffsetX)(DcVisual *, float);
    void *offset_y_animation;
    HRESULT (STDMETHODCALLTYPE *SetOffsetY)(DcVisual *, float);
    void *transform_object;
    HRESULT (STDMETHODCALLTYPE *SetTransform)(DcVisual *, const DcMatrix *);
    void *transform_parent;
    void *effect;
    void *interpolation;
    void *border;
    void *clip_object;
    void *clip_rect;
    HRESULT (STDMETHODCALLTYPE *SetContent)(DcVisual *, IUnknown *);
    HRESULT (STDMETHODCALLTYPE *AddVisual)(DcVisual *, DcVisual *, BOOL, DcVisual *);
    HRESULT (STDMETHODCALLTYPE *RemoveVisual)(DcVisual *, DcVisual *);
    HRESULT (STDMETHODCALLTYPE *RemoveAllVisuals)(DcVisual *);
} DcVisualVtbl;
struct DcVisual { const DcVisualVtbl *v; };

typedef struct {
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(DcSurface *, REFIID, void **);
    ULONG (STDMETHODCALLTYPE *AddRef)(DcSurface *);
    ULONG (STDMETHODCALLTYPE *Release)(DcSurface *);
    HRESULT (STDMETHODCALLTYPE *BeginDraw)(DcSurface *, const RECT *, REFIID, void **, POINT *);
    HRESULT (STDMETHODCALLTYPE *EndDraw)(DcSurface *);
} DcSurfaceVtbl;
struct DcSurface { const DcSurfaceVtbl *v; };

static const GUID IID_DcDevice = { 0xC37EA93Au, 0xE7AAu, 0x450Du, { 0xB1, 0x6F, 0x97, 0x46, 0xCB, 0x04, 0x07, 0xF3 } };

STDAPI DCompositionCreateDevice(IUnknown *dxgi_device, REFIID iid, void **out);

#define BLACK_SIDE 16u

// --- What every channel shares -------------------------------------------------------------------

typedef HRESULT (WINAPI *StartupFn)(ULONG, DWORD);
typedef HRESULT (WINAPI *AttributesFn)(IMFAttributes **, UINT32);
typedef HRESULT (WINAPI *ManagerFn)(UINT *, IMFDXGIDeviceManager **);

static struct {
    INIT_ONCE once;
    BOOL ready;
    AttributesFn attributes;
    ID3D11Device *gpu;
    IMFDXGIDeviceManager *manager;
    IMFMediaEngineClassFactory *factory;
    DcDevice *dc;
    DcSurface *black;
} shared = { .once = INIT_ONCE_STATIC_INIT };

static void join_com(void) {
    // Media Foundation works in either kind of apartment, so a thread already in one is fine.
    (void)CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
}

static HRESULT open_gpu(ID3D11Device **out) {
    static const D3D_DRIVER_TYPE kinds[] = { D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP };
    static const UINT flags[] = { D3D11_CREATE_DEVICE_BGRA_SUPPORT | D3D11_CREATE_DEVICE_VIDEO_SUPPORT, D3D11_CREATE_DEVICE_BGRA_SUPPORT };
    HRESULT hr = E_FAIL;
    for (int k = 0; k < 2; k++) {
        for (int f = 0; f < 2; f++) {
            hr = D3D11CreateDevice(NULL, kinds[k], NULL, flags[f], NULL, 0, D3D11_SDK_VERSION, out, NULL, NULL);
            if (SUCCEEDED(hr)) return hr;
        }
    }
    return hr;
}

// A small opaque black tile, stretched over the window behind the picture.
static DcSurface *paint_black(DcDevice *dc, ID3D11Device *gpu) {
    DcSurface *tile = NULL;
    if (FAILED(dc->v->CreateSurface(dc, BLACK_SIDE, BLACK_SIDE, DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_ALPHA_MODE_IGNORE, &tile))) return NULL;
    ID3D11Texture2D *tex = NULL;
    POINT at = { 0, 0 };
    BOOL done = FALSE;
    if (SUCCEEDED(tile->v->BeginDraw(tile, NULL, &IID_ID3D11Texture2D, (void **)&tex, &at))) {
        ID3D11RenderTargetView *view = NULL;
        ID3D11DeviceContext *ctx = NULL;
        ID3D11Device_GetImmediateContext(gpu, &ctx);
        if (SUCCEEDED(ID3D11Device_CreateRenderTargetView(gpu, (ID3D11Resource *)tex, NULL, &view))) {
            const FLOAT black[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
            ID3D11DeviceContext_ClearRenderTargetView(ctx, view, black);
            ID3D11RenderTargetView_Release(view);
            done = TRUE;
        }
        ID3D11DeviceContext_Release(ctx);
        ID3D11Texture2D_Release(tex);
        if (FAILED(tile->v->EndDraw(tile))) done = FALSE;
    }
    if (done) return tile;
    tile->v->Release(tile);
    return NULL;
}

static BOOL CALLBACK start_shared(PINIT_ONCE once, PVOID arg, PVOID *ctx) {
    (void)once; (void)arg; (void)ctx;
    join_com();
    HMODULE plat = LoadLibraryExW(L"mfplat.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!plat) return TRUE;
    StartupFn startup = (StartupFn)(void *)GetProcAddress(plat, "MFStartup");
    ManagerFn manager = (ManagerFn)(void *)GetProcAddress(plat, "MFCreateDXGIDeviceManager");
    shared.attributes = (AttributesFn)(void *)GetProcAddress(plat, "MFCreateAttributes");
    if (!startup || !manager || !shared.attributes) return TRUE;
    if (FAILED(startup(MF_VERSION, MFSTARTUP_FULL))) return TRUE;
    if (FAILED(CoCreateInstance(&CLSID_MFMediaEngineClassFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IMFMediaEngineClassFactory, (void **)&shared.factory))) return TRUE;
    if (FAILED(open_gpu(&shared.gpu))) return TRUE;

    // The engine decodes on its own threads with the device the window thread uses.
    ID3D10Multithread *guard = NULL;
    if (SUCCEEDED(ID3D11Device_QueryInterface(shared.gpu, &IID_ID3D10Multithread, (void **)&guard))) {
        ID3D10Multithread_SetMultithreadProtected(guard, TRUE);
        ID3D10Multithread_Release(guard);
    }
    UINT token = 0;
    if (FAILED(manager(&token, &shared.manager))) return TRUE;
    if (FAILED(IMFDXGIDeviceManager_ResetDevice(shared.manager, (IUnknown *)shared.gpu, token))) return TRUE;

    IDXGIDevice *dxgi = NULL;
    if (SUCCEEDED(ID3D11Device_QueryInterface(shared.gpu, &IID_IDXGIDevice, (void **)&dxgi))) {
        if (SUCCEEDED(DCompositionCreateDevice((IUnknown *)dxgi, &IID_DcDevice, (void **)&shared.dc))) {
            shared.black = paint_black(shared.dc, shared.gpu);
        }
        IDXGIDevice_Release(dxgi);
    }
    shared.ready = shared.dc != NULL;
    return TRUE;
}

static BOOL media_ready(void) {
    InitOnceExecuteOnce(&shared.once, start_shared, NULL, NULL);
    return shared.ready;
}

// --- Events --------------------------------------------------------------------------------------

typedef struct {
    IMFMediaEngineNotify iface;
    volatile LONG refs;
    volatile LONG waiting;
    volatile LONG started;
    volatile LONG ended;
    volatile LONG failed;    // 1 once the engine gave up; `failed_hr` says why
    volatile LONG failed_hr;
    volatile LONG stream_hr; // the last track that cannot be shown or heard while others play on
} Ear;

static HRESULT STDMETHODCALLTYPE ear_query(IMFMediaEngineNotify *self, REFIID iid, void **out) {
    if (IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, &IID_IMFMediaEngineNotify)) {
        *out = self;
        IMFMediaEngineNotify_AddRef(self);
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE ear_add(IMFMediaEngineNotify *self) {
    return (ULONG)InterlockedIncrement(&((Ear *)self)->refs);
}

static ULONG STDMETHODCALLTYPE ear_release(IMFMediaEngineNotify *self) {
    LONG left = InterlockedDecrement(&((Ear *)self)->refs);
    if (left == 0) free(self);
    return (ULONG)left;
}

static HRESULT STDMETHODCALLTYPE ear_event(IMFMediaEngineNotify *self, DWORD event, DWORD_PTR p1, DWORD p2) {
    Ear *ear = (Ear *)self;
    switch (event) {
    case MF_MEDIA_ENGINE_EVENT_NOTIFYSTABLESTATE:
        // The engine waits for this one: p1 is an event it wants set once the caller is idle.
        SetEvent((HANDLE)p1);
        break;
    case MF_MEDIA_ENGINE_EVENT_PLAYING:
        InterlockedExchange(&ear->started, 1);
        InterlockedExchange(&ear->waiting, 0);
        break;
    case MF_MEDIA_ENGINE_EVENT_WAITING:
    case MF_MEDIA_ENGINE_EVENT_BUFFERINGSTARTED:
        InterlockedExchange(&ear->waiting, 1);
        break;
    case MF_MEDIA_ENGINE_EVENT_CANPLAY:
    case MF_MEDIA_ENGINE_EVENT_CANPLAYTHROUGH:
    case MF_MEDIA_ENGINE_EVENT_BUFFERINGENDED:
        InterlockedExchange(&ear->waiting, 0);
        break;
    case MF_MEDIA_ENGINE_EVENT_ENDED:
        InterlockedExchange(&ear->ended, 1);
        break;
    case MF_MEDIA_ENGINE_EVENT_STREAMRENDERINGERROR:
        InterlockedExchange(&ear->stream_hr, (LONG)p2);
        break;
    case MF_MEDIA_ENGINE_EVENT_ERROR:
        InterlockedExchange(&ear->failed_hr, (LONG)p2);
        InterlockedExchange(&ear->failed, 1);
        break;
    default:
        break;
    }
    return S_OK;
}

static IMFMediaEngineNotifyVtbl ear_vtbl = { ear_query, ear_add, ear_release, ear_event };

// --- One channel ---------------------------------------------------------------------------------

typedef struct {
    IMFMediaEngine *engine;
    IMFMediaEngineEx *ex;
    Ear *ear;
    // Where the picture is shown.
    HWND hwnd;
    DcTarget *target;
    DcVisual *root;
    DcVisual *back;
    DcVisual *video;
    HANDLE chain;
    SIZE window;
    RECT picture;
} Player;

void bloodtv_mf_close(uint64_t h);

static WCHAR *wide(const uint8_t *s, uint64_t n) {
    if (n > 65535) return NULL;
    int len = n ? MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, (const char *)s, (int)n, NULL, 0) : 0;
    if (n && len == 0) return NULL;
    WCHAR *out = (WCHAR *)calloc((size_t)len + 1, sizeof *out);
    if (out && len) MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, (const char *)s, (int)n, out, len);
    return out;
}

static uint64_t put_text(const WCHAR *text, int chars, uint8_t *dst, uint64_t cap) {
    if (chars <= 0) return 0;
    int need = WideCharToMultiByte(CP_UTF8, 0, text, chars, NULL, 0, NULL, NULL);
    if (need <= 0) return 0;
    if (dst && cap >= (uint64_t)need) WideCharToMultiByte(CP_UTF8, 0, text, chars, (char *)dst, need, NULL, NULL);
    return (uint64_t)need;
}

// 1 when this Windows can play video at all; 0 on an N edition without the Media Feature Pack.
uint64_t bloodtv_mf_available(void) { return media_ready() ? 1 : 0; }

// Starts playing `url`. Returns 0 when Media Foundation is missing or refuses the address.
uint64_t bloodtv_mf_open(const uint8_t *url, uint64_t url_len, float volume, uint32_t muted) {
    join_com();
    if (!media_ready()) return 0;
    Player *p = (Player *)calloc(1, sizeof *p);
    Ear *ear = (Ear *)calloc(1, sizeof *ear);
    WCHAR *address = wide(url, url_len);
    BSTR source = address ? SysAllocString(address) : NULL;
    free(address);
    IMFAttributes *attrs = NULL;
    if (!p || !ear || !source || FAILED(shared.attributes(&attrs, 4))) {
        free(p);
        free(ear);
        SysFreeString(source);
        return 0;
    }
    ear->iface.lpVtbl = &ear_vtbl;
    ear->refs = 1;
    p->ear = ear;
    IMFAttributes_SetUnknown(attrs, &MF_MEDIA_ENGINE_CALLBACK, (IUnknown *)ear);
    IMFAttributes_SetUnknown(attrs, &MF_MEDIA_ENGINE_DXGI_MANAGER, (IUnknown *)shared.manager);
    IMFAttributes_SetUINT32(attrs, &MF_MEDIA_ENGINE_VIDEO_OUTPUT_FORMAT, DXGI_FORMAT_B8G8R8A8_UNORM);
    // Edge's profile is the one that plays HLS.
    IMFAttributes_SetGUID(attrs, &MF_MEDIA_ENGINE_BROWSER_COMPATIBILITY_MODE, &MF_MEDIA_ENGINE_BROWSER_COMPATIBILITY_MODE_IE_EDGE);

    HRESULT hr = IMFMediaEngineClassFactory_CreateInstance(shared.factory, 0, attrs, &p->engine);
    IMFAttributes_Release(attrs);
    if (SUCCEEDED(hr)) hr = IMFMediaEngine_QueryInterface(p->engine, &IID_IMFMediaEngineEx, (void **)&p->ex);
    if (SUCCEEDED(hr)) hr = IMFMediaEngineEx_EnableWindowlessSwapchainMode(p->ex, TRUE);
    if (SUCCEEDED(hr)) {
        IMFMediaEngine_SetVolume(p->engine, volume);
        IMFMediaEngine_SetMuted(p->engine, muted != 0);
        IMFMediaEngine_SetAutoPlay(p->engine, TRUE);
        hr = IMFMediaEngine_SetSource(p->engine, source);
    }
    if (SUCCEEDED(hr)) hr = IMFMediaEngine_Play(p->engine);
    SysFreeString(source);
    if (FAILED(hr)) {
        bloodtv_mf_close((uint64_t)(uintptr_t)p);
        return 0;
    }
    // Nobody touches the mouse while watching TV.
    SetThreadExecutionState(ES_CONTINUOUS | ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED);
    return (uint64_t)(uintptr_t)p;
}

static void leave_window(Player *p) {
    if (p->target) p->target->v->SetRoot(p->target, NULL);
    if (p->video) p->video->v->Release(p->video);
    if (p->back) p->back->v->Release(p->back);
    if (p->root) p->root->v->Release(p->root);
    if (p->target) {
        p->target->v->Release(p->target);
        shared.dc->v->Commit(shared.dc);
    }
    p->target = NULL;
    p->root = p->back = p->video = NULL;
    p->hwnd = NULL;
    p->chain = NULL;
    p->window.cx = p->window.cy = 0;
    SetRectEmpty(&p->picture);
}

// The largest rectangle of the picture's shape that fits the window, centred.
static RECT fit(SIZE window, DWORD aw, DWORD ah) {
    LONG w = window.cx, h = window.cy;
    if (aw && ah) {
        if ((LONGLONG)w * ah > (LONGLONG)h * aw) w = (LONG)((LONGLONG)h * aw / ah);
        else h = (LONG)((LONGLONG)w * ah / aw);
    }
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    RECT r = { (window.cx - w) / 2, (window.cy - h) / 2, 0, 0 };
    r.right = r.left + w;
    r.bottom = r.top + h;
    return r;
}

// Keeps the picture on screen: the engine makes its swap chain once it knows the format, and the
// window can change size at any time. Blood calls this on every turn of its loop.
void bloodtv_mf_tend(uint64_t h) {
    Player *p = (Player *)(uintptr_t)h;
    if (!p || !p->hwnd || !p->target) return;
    BOOL dirty = FALSE;
    RECT client;
    if (!GetClientRect(p->hwnd, &client) || client.right <= 0 || client.bottom <= 0) return;
    if (client.right != p->window.cx || client.bottom != p->window.cy) {
        p->window.cx = client.right;
        p->window.cy = client.bottom;
        DcMatrix cover = { (float)client.right / (float)BLACK_SIDE, 0, 0, (float)client.bottom / (float)BLACK_SIDE, 0, 0 };
        p->back->v->SetTransform(p->back, &cover);
        dirty = TRUE;
    }
    DWORD aw = 0, ah = 0;
    if (IMFMediaEngine_HasVideo(p->engine) && SUCCEEDED(IMFMediaEngine_GetVideoAspectRatio(p->engine, &aw, &ah)) && aw && ah) {
        RECT at = fit(p->window, aw, ah);
        if (!EqualRect(&at, &p->picture)) {
            RECT size = { 0, 0, at.right - at.left, at.bottom - at.top };
            if (SUCCEEDED(IMFMediaEngineEx_UpdateVideoStream(p->ex, NULL, &size, NULL))) {
                p->picture = at;
                p->video->v->SetOffsetX(p->video, (float)at.left);
                p->video->v->SetOffsetY(p->video, (float)at.top);
                dirty = TRUE;
            }
        }
        HANDLE chain = NULL;
        if (SUCCEEDED(IMFMediaEngineEx_GetVideoSwapchainHandle(p->ex, &chain)) && chain && chain != INVALID_HANDLE_VALUE && chain != p->chain) {
            IUnknown *surface = NULL;
            if (SUCCEEDED(shared.dc->v->CreateSurfaceFromHandle(shared.dc, chain, &surface))) {
                p->video->v->SetContent(p->video, surface);
                IUnknown_Release(surface);
                p->chain = chain;
                dirty = TRUE;
            }
        }
    }
    if (dirty) shared.dc->v->Commit(shared.dc);
}

// Shows the picture in `hwnd`, under Blood's controls, leaving the window it was in. 0 only leaves.
uint64_t bloodtv_mf_show(uint64_t h, uint64_t hwnd) {
    Player *p = (Player *)(uintptr_t)h;
    if (!p) return 0;
    leave_window(p);
    if (!hwnd) return 1;
    DcDevice *dc = shared.dc;
    HRESULT hr = dc->v->CreateTargetForHwnd(dc, (HWND)(uintptr_t)hwnd, FALSE, &p->target);
    if (SUCCEEDED(hr)) hr = dc->v->CreateVisual(dc, &p->root);
    if (SUCCEEDED(hr)) hr = dc->v->CreateVisual(dc, &p->back);
    if (SUCCEEDED(hr)) hr = dc->v->CreateVisual(dc, &p->video);
    if (SUCCEEDED(hr)) hr = p->root->v->AddVisual(p->root, p->back, TRUE, NULL);
    if (SUCCEEDED(hr)) hr = p->root->v->AddVisual(p->root, p->video, TRUE, p->back);
    if (SUCCEEDED(hr) && shared.black) hr = p->back->v->SetContent(p->back, (IUnknown *)shared.black);
    if (SUCCEEDED(hr)) hr = p->target->v->SetRoot(p->target, p->root);
    if (FAILED(hr)) {
        leave_window(p);
        return 0;
    }
    p->hwnd = (HWND)(uintptr_t)hwnd;
    bloodtv_mf_tend(h);
    return 1;
}

// Sound alone is what is left when Windows has no decoder for the picture.
static BOOL lost_picture(const Player *p) {
    return p->ear->stream_hr && p->ear->started && !IMFMediaEngine_HasVideo(p->engine);
}

// 0 loading, 1 playing, 2 buffering, 3 paused, 4 failed, 5 played to the end.
uint64_t bloodtv_mf_state(uint64_t h) {
    Player *p = (Player *)(uintptr_t)h;
    if (!p) return 3;
    if (p->ear->failed || lost_picture(p)) return 4;
    if (p->ear->ended) return 5;
    if (IMFMediaEngine_IsPaused(p->engine)) return 3;
    if (!p->ear->started) return 0;
    if (p->ear->waiting || IMFMediaEngine_GetReadyState(p->engine) < MF_MEDIA_ENGINE_READY_HAVE_FUTURE_DATA) return 2;
    return 1;
}

// 1 when playback failed because this Windows cannot decode the stream.
uint32_t bloodtv_mf_no_decoder(uint64_t h) {
    Player *p = (Player *)(uintptr_t)h;
    if (!p) return 0;
    if (!p->ear->failed) return lost_picture(p);
    switch ((HRESULT)p->ear->failed_hr) {
    case MF_E_TOPO_CODEC_NOT_FOUND:
    case MF_E_UNSUPPORTED_FORMAT:
    case MF_E_INVALIDMEDIATYPE:
    case MF_E_UNSUPPORTED_BYTESTREAM_TYPE:
    case MF_E_CANNOT_CREATE_SINK: // nothing in the stream can be shown or heard
        return 1;
    default:
        return 0;
    }
}

// Windows' own words for the failure, in the user's language; returns the full length.
uint64_t bloodtv_mf_reason(uint64_t h, uint8_t *dst, uint64_t cap) {
    Player *p = (Player *)(uintptr_t)h;
    if (!p || !p->ear->failed) return 0;
    // Playback errors are in mferror.dll, those about servers and files in wmerror.dll.
    static const WCHAR *const books[] = { L"mferror.dll", L"wmerror.dll" };
    WCHAR text[512];
    DWORD n = 0;
    for (int i = 0; i < 2 && n == 0; i++) {
        HMODULE book = LoadLibraryExW(books[i], NULL, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_SEARCH_SYSTEM32);
        DWORD flags = FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS | FORMAT_MESSAGE_MAX_WIDTH_MASK;
        if (book) flags |= FORMAT_MESSAGE_FROM_HMODULE;
        n = FormatMessageW(flags, book, (DWORD)p->ear->failed_hr, 0, text, 512, NULL);
        if (book) FreeLibrary(book);
    }
    while (n && text[n - 1] <= L' ') n--;
    if (n == 0) n = (DWORD)wsprintfW(text, L"0x%08X", (unsigned)p->ear->failed_hr);
    return put_text(text, (int)n, dst, cap);
}

void bloodtv_mf_play(uint64_t h) {
    Player *p = (Player *)(uintptr_t)h;
    if (p) IMFMediaEngine_Play(p->engine);
}

void bloodtv_mf_pause(uint64_t h) {
    Player *p = (Player *)(uintptr_t)h;
    if (p) IMFMediaEngine_Pause(p->engine);
}

void bloodtv_mf_volume(uint64_t h, float volume) {
    Player *p = (Player *)(uintptr_t)h;
    if (p) IMFMediaEngine_SetVolume(p->engine, volume);
}

void bloodtv_mf_mute(uint64_t h, uint32_t on) {
    Player *p = (Player *)(uintptr_t)h;
    if (p) IMFMediaEngine_SetMuted(p->engine, on != 0);
}

static double finite(double secs) { return secs >= 0.0 && secs < 1.0e9 ? secs : 0.0; }

double bloodtv_mf_position(uint64_t h) {
    Player *p = (Player *)(uintptr_t)h;
    return p ? finite(IMFMediaEngine_GetCurrentTime(p->engine)) : 0.0;
}

// 0 for a live stream, whose duration Media Foundation gives as infinite.
double bloodtv_mf_duration(uint64_t h) {
    Player *p = (Player *)(uintptr_t)h;
    return p ? finite(IMFMediaEngine_GetDuration(p->engine)) : 0.0;
}

void bloodtv_mf_seek(uint64_t h, double seconds) {
    Player *p = (Player *)(uintptr_t)h;
    if (p && seconds >= 0.0) IMFMediaEngine_SetCurrentTime(p->engine, seconds);
}

// The engine's number for audio track `idx`, or -1. Its list also holds the pictures.
static LONG audio_stream(const Player *p, uint64_t idx) {
    DWORD n = 0;
    if (FAILED(IMFMediaEngineEx_GetNumberOfStreams(p->ex, &n))) return -1;
    for (DWORD i = 0; i < n; i++) {
        PROPVARIANT kind;
        PropVariantInit(&kind);
        BOOL audio = SUCCEEDED(IMFMediaEngineEx_GetStreamAttribute(p->ex, i, &MF_MT_MAJOR_TYPE, &kind)) && kind.vt == VT_CLSID && IsEqualGUID(kind.puuid, &MFMediaType_Audio);
        PropVariantClear(&kind);
        if (audio && idx-- == 0) return (LONG)i;
    }
    return -1;
}

uint64_t bloodtv_mf_audio_count(uint64_t h) {
    Player *p = (Player *)(uintptr_t)h;
    uint64_t n = 0;
    while (p && n < 64 && audio_stream(p, n) >= 0) n++;
    return n;
}

// The track's name, or its language in the user's own; returns the full length, 0 with neither.
uint64_t bloodtv_mf_audio_label(uint64_t h, uint64_t idx, uint8_t *dst, uint64_t cap) {
    Player *p = (Player *)(uintptr_t)h;
    LONG at = p ? audio_stream(p, idx) : -1;
    if (at < 0) return 0;
    const GUID *const sources[] = { &MF_SD_STREAM_NAME, &MF_SD_LANGUAGE };
    uint64_t n = 0;
    for (int i = 0; i < 2 && n == 0; i++) {
        PROPVARIANT text;
        PropVariantInit(&text);
        if (SUCCEEDED(IMFMediaEngineEx_GetStreamAttribute(p->ex, (DWORD)at, sources[i], &text)) && text.vt == VT_LPWSTR && text.pwszVal[0]) {
            WCHAR name[128];
            const WCHAR *shown = text.pwszVal;
            if (i == 1 && GetLocaleInfoEx(shown, LOCALE_SLOCALIZEDLANGUAGENAME, name, 128) > 1) shown = name;
            n = put_text(shown, lstrlenW(shown), dst, cap);
        }
        PropVariantClear(&text);
    }
    return n;
}

uint32_t bloodtv_mf_audio_selected(uint64_t h, uint64_t idx) {
    Player *p = (Player *)(uintptr_t)h;
    LONG at = p ? audio_stream(p, idx) : -1;
    BOOL on = FALSE;
    return at >= 0 && SUCCEEDED(IMFMediaEngineEx_GetStreamSelection(p->ex, (DWORD)at, &on)) && on;
}

void bloodtv_mf_select_audio(uint64_t h, uint64_t idx) {
    Player *p = (Player *)(uintptr_t)h;
    LONG chosen = p ? audio_stream(p, idx) : -1;
    if (chosen < 0) return;
    for (uint64_t i = 0; i < 64; i++) {
        LONG at = audio_stream(p, i);
        if (at < 0) break;
        IMFMediaEngineEx_SetStreamSelection(p->ex, (DWORD)at, at == chosen);
    }
    IMFMediaEngineEx_ApplyStreamSelections(p->ex);
}

void bloodtv_mf_close(uint64_t h) {
    Player *p = (Player *)(uintptr_t)h;
    if (!p) return;
    leave_window(p);
    if (p->ex) IMFMediaEngineEx_Release(p->ex);
    if (p->engine) {
        IMFMediaEngine_Shutdown(p->engine);
        IMFMediaEngine_Release(p->engine);
        SetThreadExecutionState(ES_CONTINUOUS);
    }
    IMFMediaEngineNotify_Release(&p->ear->iface);
    free(p);
}

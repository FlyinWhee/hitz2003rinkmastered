/* Clips, the picture's side: part of backend_d3d11.c (included once, before be_flip). The encoder is
 * hitz_clips.c, the jersey tour hitz_clips_tour.c.
 *
 *   F9               turn the capture on; from then on, save the last 20 seconds ([clips] seconds)
 *                    On Choose Jerseys: film the next 3 seconds, named after the team ([clips] tour_seconds)
 *   Shift+F9         start / stop a recording with sound (up to 3 minutes); in the pause menu's Replay without the
 *                    replay's own display, so its free camera can be filmed
 *   Ctrl+F9          in the pause menu's Replay: render it from the current moment on in both looks, Original
 *                    and Enhanced 16:9, frame for frame, without the replay's own display; on Choose Jerseys:
 *                    the tour of every NHL team. Again stops either.
 *   Ctrl+Shift+F9    turn the capture off
 *   L3 + R3          like F9 while the capture is on
 *
 * With the tester keys (dev_keys) or [clips] keys=1. The capture stays on over restarts ([clips] enabled).
 *
 * A frame is taken where the screenshots are (site_pair_frame): the game's picture without the recomp's own
 * notes. The graphics chip scales it to at most 1080 lines ([clips] height), applies the same finishing pass as
 * the window (post_any), and packs it to NV12 in one more pass, so only 1.5 bytes a pixel come back. */
#include "hitz_clips.h"

#define CL_SLOTS 4
static struct { ID3D11Texture2D *tex; int64_t pts; int busy; } s_cl_st[CL_SLOTS];
static int s_cl_head, s_cl_fail, s_cl_w, s_cl_h, s_cl_tw, s_cl_th;
static ID3D11VertexShader *s_cl_vs;
static ID3D11PixelShader *s_cl_ps_fit, *s_cl_ps_nv;
static ID3D11Buffer *s_cl_cb;
static ID3D11SamplerState *s_cl_lin, *s_cl_pt;
static ID3D11Texture2D *s_cl_tex[2], *s_cl_nv;
static ID3D11RenderTargetView *s_cl_rtv[2], *s_cl_nv_rtv;
static ID3D11ShaderResourceView *s_cl_srv[2];
static volatile LONG s_cl_req;                 /* a key: 1 save, 2 recording, 3 compare / tour, 4 off */
static int64_t s_cl_take;                      /* a recording's start, 0 = none */
static int s_cl_tour_crop;
static char s_cl_text[96];
static uint32_t s_cl_text_t;

static struct {
    int st;                                    /* 0 off, 1 settle, 2 frames, 3 done */
    int pass, step, steps, applied, w, h;
    uint32_t t0, applied_flip, hook_flip;
    float from, dt;
    char pair[24];
    int saved[PRESET_N], wide;
} s_cmp;
static uint32_t s_cmp_flip;                    /* the last flip with the replay running */
static uint32_t s_cmp_3d_flip;
static RenderTarget *s_cmp_rt;

static int clips_keys(void)
{
    static int v = -1;
    if (v < 0) v = dev_keys() || cfg_get_s("clips", "keys", 0);
    return v;
}
static void clips_key(int shift, int ctrl)
{
    if (clips_keys()) InterlockedExchange(&s_cl_req, ctrl ? (shift ? 4 : 3) : shift ? 2 : 1);
}

void hitz_clips_say(const char *t) { snprintf(s_cl_text, sizeof s_cl_text, "%s", t); s_cl_text_t = GetTickCount(); }
void hitz_clips_tour_mode(int on) { s_cl_tour_crop = on; }

static const char *clips_look(void) { int p = preset_get(); return p == 0 ? "Original" : p == 2 ? "Custom" : "Enhanced"; }

/* a menu drawn 4:3 in the middle of the wide surface: its sides are left over (present_aspect) */
static int clips_narrow(void)
{
    return s_wsx_applied > 1.0f && !ws_wide_frame() && !ws_menu_on() && !(s_ws_title_seen && g.flips - s_ws_title_flip <= 1u);
}

static const char k_hlsl_clips[] =
"cbuffer C : register(b0) { float4 a; float4 b; };\n"      /* a: out w, h, u offset, u scale; b: half width kept, point */
"Texture2D t0 : register(t0); SamplerState s0 : register(s0);\n"
"float4 vs_c(uint id : SV_VertexID) : SV_Position { float2 p = float2((id << 1) & 2, id & 2); return float4(p * float2(2, -2) + float2(-1, 1), 0, 1); }\n"
"float4 ps_fit(float4 p : SV_Position) : SV_Target { float2 uv = p.xy / a.xy; uv.x = uv.x * a.w + a.z;\n"
"  float3 c = t0.SampleLevel(s0, uv, 0).rgb; return float4(abs(uv.x - 0.5) <= b.x ? c : 0, 1); }\n"
"float3 L(int x, int y) { return t0.Load(int3(x, y, 0)).rgb; }\n"
"float Y(float3 c) { return (16.0 + 219.0 * dot(c, float3(0.2126, 0.7152, 0.0722))) / 255.0; }\n"
"float2 UV(int x, int y) { float3 c = (L(x, y) + L(x + 1, y) + L(x, y + 1) + L(x + 1, y + 1)) * 0.25;\n"
"  return (128.0 + 224.0 * float2(dot(c, float3(-0.114572, -0.385428, 0.5)), dot(c, float3(0.5, -0.454153, -0.045847)))) / 255.0; }\n"
"float4 ps_nv(float4 p : SV_Position) : SV_Target { int x = (int)p.x * 4, y = (int)p.y, h = (int)a.y;\n"
"  if (y < h) return float4(Y(L(x, y)), Y(L(x + 1, y)), Y(L(x + 2, y)), Y(L(x + 3, y)));\n"
"  y = (y - h) * 2; return float4(UV(x, y), UV(x + 2, y)); }\n";

static int clips_shaders(void)
{
    ID3DBlob *b[3];
    D3D11_BUFFER_DESC bd;
    D3D11_SAMPLER_DESC sd;
    int i;
    if (s_cl_vs) return 1;
    if (s_cl_fail) return 0;
    s_cl_fail = 1;
    b[0] = compile_hlsl_src(k_hlsl_clips, sizeof k_hlsl_clips - 1, "vs_c", "vs_4_0");
    b[1] = compile_hlsl_src(k_hlsl_clips, sizeof k_hlsl_clips - 1, "ps_fit", "ps_4_0");
    b[2] = compile_hlsl_src(k_hlsl_clips, sizeof k_hlsl_clips - 1, "ps_nv", "ps_4_0");
    memset(&bd, 0, sizeof bd);
    bd.ByteWidth = 32; bd.Usage = D3D11_USAGE_DEFAULT; bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    memset(&sd, 0, sizeof sd);
    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR; sd.MaxLOD = D3D11_FLOAT32_MAX;
    sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    if (b[0] && b[1] && b[2] && SUCCEEDED(shader_create_ps(b[1], &s_cl_ps_fit)) && SUCCEEDED(shader_create_ps(b[2], &s_cl_ps_nv)) &&
        SUCCEEDED(ID3D11Device_CreateBuffer(g.dev, &bd, NULL, &s_cl_cb)) &&
        SUCCEEDED(ID3D11Device_CreateSamplerState(g.dev, &sd, &s_cl_lin))) {
        sd.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
        if (SUCCEEDED(ID3D11Device_CreateSamplerState(g.dev, &sd, &s_cl_pt)) && SUCCEEDED(shader_create_vs(b[0], &s_cl_vs))) s_cl_fail = 0;
    }
    for (i = 0; i < 3; i++) if (b[i]) ID3D10Blob_Release(b[i]);
    if (s_cl_fail) { s_cl_vs = NULL; fprintf(stderr, "[CLIPS] shader setup failed\n"); }
    return !s_cl_fail;
}

static int clips_targets(int w, int h)
{
    D3D11_TEXTURE2D_DESC td;
    int i, ok = 1;
    if (s_cl_nv && s_cl_tw == w && s_cl_th == h) return 1;
    for (i = 0; i < 2; i++) {
        if (s_cl_srv[i]) { ID3D11ShaderResourceView_Release(s_cl_srv[i]); s_cl_srv[i] = NULL; }
        if (s_cl_rtv[i]) { ID3D11RenderTargetView_Release(s_cl_rtv[i]); s_cl_rtv[i] = NULL; }
        if (s_cl_tex[i]) { ID3D11Texture2D_Release(s_cl_tex[i]); s_cl_tex[i] = NULL; }
    }
    if (s_cl_nv_rtv) { ID3D11RenderTargetView_Release(s_cl_nv_rtv); s_cl_nv_rtv = NULL; }
    if (s_cl_nv) { ID3D11Texture2D_Release(s_cl_nv); s_cl_nv = NULL; }
    for (i = 0; i < CL_SLOTS; i++) { if (s_cl_st[i].tex) ID3D11Texture2D_Release(s_cl_st[i].tex); s_cl_st[i].tex = NULL; s_cl_st[i].busy = 0; }
    s_cl_head = 0;
    memset(&td, 0, sizeof td);
    td.Width = (UINT)w; td.Height = (UINT)h; td.MipLevels = td.ArraySize = 1; td.SampleDesc.Count = 1;
    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM; td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    for (i = 0; i < 2 && ok; i++)
        ok = SUCCEEDED(ID3D11Device_CreateTexture2D(g.dev, &td, NULL, &s_cl_tex[i])) &&
             SUCCEEDED(ID3D11Device_CreateRenderTargetView(g.dev, (ID3D11Resource *)s_cl_tex[i], NULL, &s_cl_rtv[i])) &&
             SUCCEEDED(ID3D11Device_CreateShaderResourceView(g.dev, (ID3D11Resource *)s_cl_tex[i], NULL, &s_cl_srv[i]));
    td.Width = (UINT)w / 4; td.Height = (UINT)h * 3 / 2; td.Format = DXGI_FORMAT_R8G8B8A8_UNORM; td.BindFlags = D3D11_BIND_RENDER_TARGET;
    if (ok) ok = SUCCEEDED(ID3D11Device_CreateTexture2D(g.dev, &td, NULL, &s_cl_nv)) &&
                 SUCCEEDED(ID3D11Device_CreateRenderTargetView(g.dev, (ID3D11Resource *)s_cl_nv, NULL, &s_cl_nv_rtv));
    td.Usage = D3D11_USAGE_STAGING; td.BindFlags = 0; td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    for (i = 0; i < CL_SLOTS && ok; i++) ok = SUCCEEDED(ID3D11Device_CreateTexture2D(g.dev, &td, NULL, &s_cl_st[i].tex));
    if (!ok) { s_cl_tw = 0; s_cl_fail = 1; fprintf(stderr, "[CLIPS] no %dx%d capture surfaces\n", w, h); return 0; }
    s_cl_tw = w; s_cl_th = h;
    return 1;
}

static void clips_pass(ID3D11RenderTargetView *dst, int w, int h, ID3D11PixelShader *ps, ID3D11ShaderResourceView *src,
                       ID3D11SamplerState *smp, ID3D11Buffer *cb)
{
    ID3D11ShaderResourceView *nos = NULL;
    D3D11_VIEWPORT vp;
    vp.TopLeftX = vp.TopLeftY = 0; vp.Width = (float)w; vp.Height = (float)h; vp.MinDepth = 0; vp.MaxDepth = 1;
    ID3D11DeviceContext_PSSetShaderResources(g.ctx, 0, 1, &nos);
    ID3D11DeviceContext_OMSetRenderTargets(g.ctx, 1, &dst, NULL);
    ID3D11DeviceContext_RSSetViewports(g.ctx, 1, &vp);
    ID3D11DeviceContext_PSSetShader(g.ctx, ps, NULL, 0);
    ID3D11DeviceContext_PSSetShaderResources(g.ctx, 0, 1, &src);
    ID3D11DeviceContext_PSSetSamplers(g.ctx, 0, 1, &smp);
    ID3D11DeviceContext_PSSetConstantBuffers(g.ctx, 0, 1, &cb);
    ID3D11DeviceContext_Draw(g.ctx, 3, 0);
    ID3D11DeviceContext_PSSetShaderResources(g.ctx, 0, 1, &nos);
}

/* the frame into staging slot s_cl_head; its size in s_cl_w / s_cl_h */
static int clips_grab(RenderTarget *best, int64_t pts)
{
    static int maxh;
    int narrow = clips_narrow(), crop = narrow && s_cl_tour_crop, ph = (int)rt_phys_h(best->h), w, h, last = 0;
    float c[8];
    ID3D11RenderTargetView *none = NULL;
    if (!maxh) { maxh = cfg_get_s("clips", "height", 1080); if (maxh < 480) maxh = 480; if (maxh > 2160) maxh = 2160; }
    h = ph < 600 ? ph * 2 : ph > maxh ? maxh : ph;             /* 480 lines: doubled, or the codec blurs them */
    h &= ~3;
    w = (int)((float)h * (crop ? 4.0f / 3.0f : ws_present_aspect()) + 0.5f) & ~7;
    if (!clips_shaders() || !clips_targets(w, h)) return 0;
    if (!best->srv && FAILED(ID3D11Device_CreateShaderResourceView(g.dev, (ID3D11Resource *)best->tex, NULL, &best->srv))) { best->srv = NULL; return 0; }
    s_cl_w = w; s_cl_h = h;
    c[0] = (float)w; c[1] = (float)h;
    c[3] = crop ? 1.0f / s_wsx_applied : 1.0f; c[2] = (1.0f - c[3]) * 0.5f;
    c[4] = narrow ? 0.5f / s_wsx_applied : 1.0f; c[5] = c[6] = c[7] = 0;
    batch_flush();
    ID3D11DeviceContext_UpdateSubresource(g.ctx, (ID3D11Resource *)s_cl_cb, 0, NULL, c, 0, 0);
    ID3D11DeviceContext_OMSetDepthStencilState(g.ctx, NULL, 0);
    ID3D11DeviceContext_OMSetBlendState(g.ctx, NULL, NULL, 0xFFFFFFFFu);
    ID3D11DeviceContext_RSSetState(g.ctx, NULL);
    ID3D11DeviceContext_IASetInputLayout(g.ctx, NULL);
    ID3D11DeviceContext_IASetPrimitiveTopology(g.ctx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D11DeviceContext_GSSetShader(g.ctx, NULL, NULL, 0);
    ID3D11DeviceContext_VSSetShader(g.ctx, s_cl_vs, NULL, 0);
    clips_pass(s_cl_rtv[0], w, h, s_cl_ps_fit, best->srv, ph < 600 ? s_cl_pt : s_cl_lin, s_cl_cb);
    if (post_any() && s_pp_vs) {                               /* the window's finishing pass (present_aspect) */
        static const float sharp[4] = { 0.0f, 0.35f, 0.6f, 0.85f };
        D3D11_MAPPED_SUBRESOURCE mp;
        if (SUCCEEDED(batch_map(g.ctx, (ID3D11Resource *)s_pp_cb, 0, D3D11_MAP_WRITE_DISCARD, 0, &mp))) {
            float q[8] = { 0 };
            q[0] = 1.0f / (float)w; q[1] = 1.0f / (float)h; q[4] = (float)s_pp_fxaa; q[5] = sharp[s_pp_sharp & 3]; q[6] = (float)s_pp_color;
            memcpy(mp.pData, q, sizeof q);
            ID3D11DeviceContext_Unmap(g.ctx, (ID3D11Resource *)s_pp_cb, 0);
            ID3D11DeviceContext_VSSetShader(g.ctx, s_pp_vs, NULL, 0);
            clips_pass(s_cl_rtv[1], w, h, s_pp_ps, s_cl_srv[0], s_cl_lin, s_pp_cb);
            ID3D11DeviceContext_VSSetShader(g.ctx, s_cl_vs, NULL, 0);
            last = 1;
        }
    }
    clips_pass(s_cl_nv_rtv, w / 4, h * 3 / 2, s_cl_ps_nv, s_cl_srv[last], s_cl_lin, s_cl_cb);
    ID3D11DeviceContext_OMSetRenderTargets(g.ctx, 1, &none, NULL);
    ID3D11DeviceContext_CopyResource(g.ctx, (ID3D11Resource *)s_cl_st[s_cl_head].tex, (ID3D11Resource *)s_cl_nv);
    s_cl_st[s_cl_head].pts = pts; s_cl_st[s_cl_head].busy = 1;
    s_cl_head = (s_cl_head + 1) % CL_SLOTS;
    bind_invalidate();
    return 1;
}

/* read slot k back into a buffer of the encoder's. 0 = not ready, 1 = done, -1 = no buffer free, -2 = failed */
static int clips_read(int k, int wait, uint8_t **out)
{
    D3D11_MAPPED_SUBRESOURCE m;
    HRESULT hr = ID3D11DeviceContext_Map(g.ctx, (ID3D11Resource *)s_cl_st[k].tex, 0, D3D11_MAP_READ, wait ? 0 : D3D11_MAP_FLAG_DO_NOT_WAIT, &m);
    uint8_t *b;
    int y;
    if (hr == DXGI_ERROR_WAS_STILL_DRAWING) return 0;
    s_cl_st[k].busy = 0;
    if (FAILED(hr)) return -2;
    b = hitz_clips_buf(s_cl_tw, s_cl_th);
    if (b) for (y = 0; y < s_cl_th * 3 / 2; y++) memcpy(b + (size_t)y * s_cl_tw, (const uint8_t *)m.pData + (size_t)y * m.RowPitch, (size_t)s_cl_tw);
    ID3D11DeviceContext_Unmap(g.ctx, (ID3D11Resource *)s_cl_st[k].tex, 0);
    *out = b;
    return b ? 1 : -1;
}

/* hand the oldest finished frames on; all = wait for every one */
static void clips_drain(int all)
{
    int n, busy = 0;
    for (n = 0; n < CL_SLOTS; n++) busy += s_cl_st[n].busy;
    for (n = 0; n < CL_SLOTS; n++) {
        int k = (s_cl_head + n) % CL_SLOTS, r;
        uint8_t *b = NULL;
        if (!s_cl_st[k].busy) continue;
        r = clips_read(k, all || busy >= CL_SLOTS, &b);
        if (!r) return;
        busy--;
        if (r > 0) hitz_clips_push(b, s_cl_tw, s_cl_th, s_cl_st[k].pts); else hitz_clips_missed();
    }
}

static void take_begin(void)
{
    clips_drain(1);
    hitz_clips_cut();
    s_cl_take = hitz_clips_now();
    hitz_clips_keep(s_cl_take);
}

static void take_end(const HitzClipInfo *info)
{
    if (!s_cl_take) return;
    clips_drain(1);
    if (info) hitz_clips_save(s_cl_take, hitz_clips_now(), info);
    else hitz_clips_cut();
    s_cl_take = 0;
    hitz_clips_keep(0);
}

/* the jersey takes come from the game's thread: only asked for there, done by clips_frame on the renderer's (the
 * D3D context is this thread's alone) */
static volatile LONG s_tk_req;                 /* 1 begin, 2 save, 3 throw away */
static HitzClipInfo s_tk_info;
void hitz_clips_take_begin(void) { InterlockedExchange(&s_tk_req, 1); }
void hitz_clips_take_end(const HitzClipInfo *info)
{
    if (info) s_tk_info = *info;
    InterlockedExchange(&s_tk_req, info ? 2 : 3);
}

static void clips_info(HitzClipInfo *f, const char *kind)
{
    memset(f, 0, sizeof *f);
    snprintf(f->kind, sizeof f->kind, "%s", kind);
    snprintf(f->look, sizeof f->look, "%s", clips_look());
}

/* ---- Original / Enhanced: the pause menu's replay, one 1/60 s step at a time ----
 * hitz_clips_replay_tick runs before the replay's update each frame (recomp_manual.c, sub_000B8580). The game can
 * only play and rewind (its recorded objects follow along; a jump leaves them behind), so the tick holds Play or
 * Rewind on the pausing player's controller and hands the update the time step that leads to the wanted moment, or
 * none once there. The frame is taken two flips later, so slow frames do not matter. */
#define REPLAY_VA 0x44D7BCu
static float *cmp_field(uint32_t off)
{
    uint32_t r = *(uint32_t *)((uintptr_t)xbox_GetMemoryOffset() + REPLAY_VA);
    return r >= 0x10000u && r < 0x8000000u ? (float *)((uintptr_t)xbox_GetMemoryOffset() + r + off) : NULL;
}

extern volatile int g_usb_gamepad_hold;        /* overrides/usb_gamepad.c */
void hitz_clips_replay_tick(uint32_t esp)
{
    float *t = cmp_field(0x81C), *dt = (float *)((uintptr_t)xbox_GetMemoryOffset() + esp + 12u), d;
    int pad = *(int *)((uintptr_t)xbox_GetMemoryOffset() + 0x491BE0u) & 7;
    s_cmp_flip = g.flips;
    if (!t || !s_cmp.st || s_cmp.st > 2) { g_usb_gamepad_hold = 0; return; }
    s_cmp.hook_flip = g.flips;
    d = s_cmp.from + (float)s_cmp.step * s_cmp.dt - *t;
    if (fabsf(d) < 0.0005f) {
        *dt = 0.0f;
        if (s_cmp.applied != s_cmp.step) { s_cmp.applied = s_cmp.step; s_cmp.applied_flip = g.flips; }
        return;
    }
    g_usb_gamepad_hold = pad << 8 | (d > 0 ? 1 : 4);               /* A play, X rewind */
    d = fabsf(d);
    *dt = d > 1.0f / 15.0f ? 1.0f / 15.0f : d;
}

/* While a replay is rendered, or recorded with Shift+F9 (the player flying the camera), and in a jersey take: nothing
 * flat over the 3D picture (the buttons, the arrows), on the screen as in the clip, and neither the
 * target ring nor the players' markers on the ice. The replay's Hide Help button only hides the buttons in the original;
 * here the ring and the markers go with them. */
static int clips_hide(RenderTarget *r, const Nv2aBatch *b, const Nv2aRenderState *rs, int gpu)
{
    static uint32_t help_flip;                                /* the last frame with something flat over the replay */
    int replay = s_cmp_flip && g.flips - s_cmp_flip < 5u;
    int live = (s_cl_take && (s_cl_tour_crop || replay)) || s_cmp.st == 1 || s_cmp.st == 2;
    if (!live && !replay) return 0;
    if (replay && b->texture && b->count == 6 && rs->blend_enable && rs->depth_test_enable && !rs->depth_write &&
        rs->alpha_test_enable && rs->alpha_ref == 4 && (live || g.flips - help_flip > 1u)) {
        uint32_t w = b->texture->width, h = b->texture->height;
        if (w == 64 && h == 64) return 1;                     /* the player's marker (a picture per player and state) */
        if (w == 128 && h == 128) { TexEntry *e = get_texture(b->texture); if (e && e->ring) return 1; }
    }
    if (draw_is_3d(b, gpu)) { if (r->w >= 600) { s_cmp_3d_flip = g.flips; s_cmp_rt = r; } return 0; }
    if (rs->depth_test_enable && rs->depth_func != 0x207) return 0;      /* in the scene (helmets are drawn like this) */
    if (s_cmp_3d_flip != g.flips || r != s_cmp_rt) return 0;
    help_flip = g.flips;
    return live;
}

static void cmp_begin(void)
{
    float *t = cmp_field(0x81C), *a = cmp_field(0x14), *e = cmp_field(0x18);
    int k, secs = cfg_get_s("clips", "compare_seconds", 12), speed = cfg_get_s("clips", "compare_speed", 100);
    float len;
    if (!t || !(*e > *a)) { hitz_clips_say("No replay to render"); return; }
    if (!hitz_clips_arm(1)) { hitz_clips_say("Clips need Windows' media features"); return; }
    if (secs < 1) secs = 1; else if (secs > 60) secs = 60;
    if (speed < 10) speed = 10; else if (speed > 100) speed = 100;
    memset(&s_cmp, 0, sizeof s_cmp);
    s_cmp.from = *t > *e - 0.5f ? *a : *t;                  /* at its end: from the start */
    if (s_cmp.from < *a + 0.1f) s_cmp.from = *a + 0.1f;     /* the game rewinds no further than 0.07 s */
    len = *e - s_cmp.from; if (len > (float)secs) len = (float)secs;
    s_cmp.dt = (float)speed / 6000.0f;
    s_cmp.steps = (int)(len / s_cmp.dt);
    s_cmp.applied = -1;
    for (k = 0; k < PRESET_N; k++) s_cmp.saved[k] = set_get(PRESETS[k].it);
    s_cmp.wide = set_get(IT_WIDE);
    hitz_clips_stamp(s_cmp.pair, sizeof s_cmp.pair);
    clips_drain(1);
    preset_put(0);
    s_cmp.st = 1; s_cmp.t0 = s_cmp.hook_flip = g.flips;
    fprintf(stderr, "[CLIPS] compare %s: replay %.2f..%.2f (of %.2f..%.2f), %d steps\n", s_cmp.pair, s_cmp.from, s_cmp.from + len, *a, *e, s_cmp.steps);
}

static void cmp_end(int ok)
{
    int k;
    if (s_cmp.w) hitz_clips_direct_end(ok);
    for (k = 0; k < PRESET_N; k++) if (set_get(PRESETS[k].it) != s_cmp.saved[k]) set_put(PRESETS[k].it, s_cmp.saved[k]);
    if (set_get(IT_WIDE) != s_cmp.wide) set_put(IT_WIDE, s_cmp.wide);
    s_cmp.st = 0;
    g_usb_gamepad_hold = 0;
    hitz_clips_say(ok ? "Original and Enhanced saved" : "Render stopped");
}

static void cmp_frame(RenderTarget *best)
{
    uint8_t *b = NULL;
    int r;
    if (g.flips - s_cmp.hook_flip > 120u) { cmp_end(0); return; }     /* the replay was left */
    if (s_cmp.st == 1) { if (g.flips - s_cmp.t0 >= 20u && s_cmp.applied == 0) s_cmp.st = 2; return; }
    if (s_cmp.applied != s_cmp.step || g.flips - s_cmp.applied_flip < 2u) return;
    if (!clips_grab(best, 0)) { cmp_end(0); return; }
    r = clips_read((s_cl_head + CL_SLOTS - 1) % CL_SLOTS, 1, &b);
    if (r == -1) return;                                              /* the encoder is behind: the same step again */
    if (r < 0) { cmp_end(0); return; }
    if (s_cmp.w && (s_cmp.w != s_cl_w || s_cmp.h != s_cl_h)) { hitz_clips_drop(b); cmp_end(0); return; }
    if (!s_cmp.w) {
        HitzClipInfo f;
        clips_info(&f, "compare");
        snprintf(f.look, sizeof f.look, "%s", s_cmp.pass ? "Enhanced" : "Original");
        snprintf(f.label, sizeof f.label, "%s", s_cmp.pass ? "enhanced" : "original");
        snprintf(f.pair, sizeof f.pair, "%s", s_cmp.pair);
        s_cmp.w = s_cl_w; s_cmp.h = s_cl_h;
        hitz_clips_direct_begin(s_cl_w, s_cl_h, &f);
    }
    hitz_clips_direct_push(b, s_cl_w, s_cl_h, (int64_t)s_cmp.step * 10000000 / 60);
    if (++s_cmp.step < s_cmp.steps) return;
    if (s_cmp.pass) { cmp_end(1); return; }
    hitz_clips_direct_end(1);
    s_cmp.pass = 1; s_cmp.step = 0; s_cmp.applied = -1; s_cmp.w = s_cmp.h = 0;
    preset_put(1); set_put(IT_WIDE, 2);                               /* the trailer is 16:9 */
    s_cmp.st = 1; s_cmp.t0 = g.flips;
}

/* ---- every frame ---- */
static void clips_frame(RenderTarget *best)
{
    static int first = 1, combo;
    char t[96];
    LONG req = InterlockedExchange(&s_cl_req, 0);
    HitzClipInfo f;
    if (first) {
        first = 0;
        if (clips_keys() && cfg_get_s("clips", "enabled", 0)) hitz_clips_arm(1);
    }
    if (hitz_clips_note(t, sizeof t)) hitz_clips_say(t);
    {   /* RECOMP_CLIPS_KEY=<flag file>: the keys for unattended runs; the file's digit is 1 F9, 2 Shift+F9, 3 Ctrl+F9,
         * 4 Ctrl+Shift+F9 (checked every 10 frames, then deleted) */
        static const char *kf = (const char *)-1;
        FILE *fp;
        if (kf == (const char *)-1) kf = getenv("RECOMP_CLIPS_KEY");
        if (kf && *kf && !(g.flips % 10u) && (fp = fopen(kf, "rb"))) {
            int ch = fgetc(fp);
            fclose(fp); DeleteFileA(kf);
            if (ch >= '1' && ch <= '4') req = ch - '0';
        }
    }
    if (!best) return;
    switch (InterlockedExchange(&s_tk_req, 0)) {
    case 1: take_begin(); break;
    case 2: { HitzClipInfo i = s_tk_info; snprintf(i.look, sizeof i.look, "%s", clips_look()); take_end(&i); break; }
    case 3: take_end(NULL); break;
    }
    if (hitz_clips_armed() && clips_keys()) {                         /* both sticks pressed in, on any controller */
        int p, now = 0;
        uint8_t raw[22];
        for (p = 0; p < HITZ_PADS_MAX; p++) if (hitz_pads_raw(p, raw) && (raw[4] & 0xC0) == 0xC0) now = 1;
        if (now && !combo && !req) req = 1;
        combo = now;
    }
    if (s_cmp.st) {
        if (req == 3 || req == 4) cmp_end(0); else cmp_frame(best);
        return;
    }
    if (req == 3) {
        int k;
        if (g.flips - s_cmp_flip < 5u && s_cmp_flip) { cmp_begin(); return; }
        if (!hitz_clips_arm(1)) hitz_clips_say("Clips need Windows' media features");
        else if (!(k = hitz_clips_tour_toggle())) hitz_clips_say("Ctrl+F9 works in the pause menu's Replay and on Choose Jerseys");
        else hitz_clips_say(k == 1 ? "Jersey tour: Ctrl+F9 stops it" : "Jersey tour stopped");
    } else if (req == 4) {
        take_end(NULL);
        cfg_put_s("clips", "enabled", 0);
        hitz_clips_arm(0);
        hitz_clips_say("Clip capture off");
    } else if ((req == 1 || req == 2) && !hitz_clips_armed()) {
        if (!hitz_clips_arm(1)) hitz_clips_say("Clips need Windows' media features");
        else { cfg_put_s("clips", "enabled", 1); hitz_clips_say("Clip capture on: F9 saves the last 20 seconds"); if (req == 2) goto take; }
    } else if (req == 1 && hitz_clips_jersey_take()) {
        hitz_clips_say("Filming...");
    } else if (req == 1) {
        int64_t now = hitz_clips_now();
        int s = cfg_get_s("clips", "seconds", 20);
        if (s < 5) s = 5; else if (s > 20) s = 20;
        clips_drain(1);
        clips_info(&f, "replay");
        hitz_clips_save(now - (int64_t)s * 10000000, now, &f);
        hitz_clips_say("Saving...");
    } else if (req == 2 && !hitz_clips_tour_on()) {
take:   if (!s_cl_take) { take_begin(); hitz_clips_say("Recording: Shift+F9 stops it"); }
        else { clips_info(&f, "take"); take_end(&f); hitz_clips_say("Saving..."); }
    }
    if (!hitz_clips_armed()) return;
    if (s_cl_take && !hitz_clips_tour_on() && hitz_clips_now() - s_cl_take > (int64_t)180 * 10000000) {
        clips_info(&f, "take"); take_end(&f);
    }
    clips_drain(0);
    if (s_cl_st[s_cl_head].busy) { hitz_clips_missed(); return; }
    clips_grab(best, hitz_clips_now());
}

/* the note: white text on a dark tile at the bottom left, with a red dot while recording. Drawn after the frame
 * was taken, so it is never in a clip. */
#ifdef HITZ_LINUX                              /* no encoder there (hitz_clips.c), nothing to say */
static void clips_note_frame(RenderTarget *best) { (void)best; }
#else
#define CLN_W 1024
#define CLN_H 64
static void clips_note_frame(RenderTarget *best)
{
    static ID3D11Texture2D *tex;
    static ID3D11ShaderResourceView *srv;
    static char shown[128];
    static int tw, fail;
    char want[128] = "";
    uint32_t now = GetTickCount(), age = now - s_cl_text_t;
    int rec = s_cl_take && !hitz_clips_tour_on() && !s_cl_tour_crop;
    float W, H, h, x0, y0, r[8] = { 0 };
    D3D11_VIEWPORT vp;
    ID3D11ShaderResourceView *none = NULL;
    if (s_cmp.st) snprintf(want, sizeof want, "%s %d%%", s_cmp.pass ? "Enhanced" : "Original", s_cmp.steps ? s_cmp.step * 100 / s_cmp.steps : 0);
    else if (s_cl_text[0] && age < 4000) snprintf(want, sizeof want, "%s", s_cl_text);
    else if (rec) { int s = (int)((hitz_clips_now() - s_cl_take) / 10000000); snprintf(want, sizeof want, "Recording %d:%02d", s / 60, s % 60); }
    if (!want[0] || fail || !best || !best->rtv || !cc_setup()) return;
    if (rec) { memmove(want + 1, want, sizeof want - 1); want[0] = 1; want[sizeof want - 1] = 0; }
    if (strcmp(want, shown) || !srv) {
        static uint32_t px[CLN_W * CLN_H];
        BITMAPINFO bi;
        void *bits = NULL;
        HDC dc = CreateCompatibleDC(NULL);
        HBITMAP bm;
        HFONT fo;
        SIZE sz;
        const char *txt = want + (want[0] == 1);
        int x, y, left = want[0] == 1 ? 52 : 24;
        memset(&bi, 0, sizeof bi);
        bi.bmiHeader.biSize = sizeof bi.bmiHeader; bi.bmiHeader.biWidth = CLN_W; bi.bmiHeader.biHeight = -CLN_H;
        bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32;
        bm = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
        fo = CreateFontA(-32, 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, OUT_TT_PRECIS, 0, ANTIALIASED_QUALITY, 0, "Bahnschrift");
        if (!bm || !fo) { fail = 1; if (bm) DeleteObject(bm); if (fo) DeleteObject(fo); DeleteDC(dc); return; }
        SelectObject(dc, bm); SelectObject(dc, fo);
        SetBkMode(dc, TRANSPARENT); SetTextColor(dc, RGB(255, 255, 255));
        memset(bits, 0, CLN_W * CLN_H * 4);
        GetTextExtentPoint32A(dc, txt, (int)strlen(txt), &sz);
        TextOutA(dc, left, (CLN_H - sz.cy) / 2, txt, (int)strlen(txt));
        GdiFlush();
        tw = left + sz.cx + 24; if (tw > CLN_W) tw = CLN_W;
        for (y = 0; y < CLN_H; y++)
            for (x = 0; x < CLN_W; x++) {
                float d = si_rbox(x + 0.5f, y + 0.5f, 1, 1, (float)tw - 1, CLN_H - 1, 14), a = d <= -0.5f ? 1.0f : d >= 0.5f ? 0.0f : 0.5f - d;
                float t = (float)(((const uint32_t *)bits)[y * CLN_W + x] >> 8 & 255u) / 255.0f, al = a * (0.8f + 0.2f * t);
                float R = 0.07f * (1 - t) + t, G = R, B = 0.11f * (1 - t) + t;
                if (want[0] == 1) {
                    float q = 9.5f - sqrtf((x + 0.5f - 32) * (x + 0.5f - 32) + (y + 0.5f - 32) * (y + 0.5f - 32));
                    if (q > 1) q = 1;
                    if (q > 0) { R += (0.9f - R) * q; G += (0.12f - G) * q; B += (0.15f - B) * q; }
                }
                px[y * CLN_W + x] = (uint32_t)(al * 255 + 0.5f) << 24 | (uint32_t)(R * al * 255 + 0.5f) << 16 | (uint32_t)(G * al * 255 + 0.5f) << 8 | (uint32_t)(B * al * 255 + 0.5f);
            }
        DeleteDC(dc); DeleteObject(bm); DeleteObject(fo);
        if (!tex) {
            D3D11_TEXTURE2D_DESC td;
            memset(&td, 0, sizeof td);
            td.Width = CLN_W; td.Height = CLN_H; td.MipLevels = td.ArraySize = 1; td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
            td.SampleDesc.Count = 1; td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            if (FAILED(ID3D11Device_CreateTexture2D(g.dev, &td, NULL, &tex)) ||
                FAILED(ID3D11Device_CreateShaderResourceView(g.dev, (ID3D11Resource *)tex, NULL, &srv))) { fail = 1; return; }
        }
        batch_flush();
        ID3D11DeviceContext_UpdateSubresource(g.ctx, (ID3D11Resource *)tex, 0, NULL, px, CLN_W * 4, 0);
        strcpy(shown, want);
    }
    W = (float)rt_phys_w(best->w, best->h); H = (float)rt_phys_h(best->h);
    h = floorf(H * 26.0f / 480.0f + 0.5f);
    x0 = floorf(H * 22.0f / 480.0f) + (clips_narrow() ? W * (1.0f - 1.0f / s_wsx_applied) * 0.5f : 0.0f);
    y0 = H - h - floorf(H * 22.0f / 480.0f);
    rt_resolve(best);
    batch_flush();
    vp.TopLeftX = vp.TopLeftY = 0; vp.Width = W; vp.Height = H; vp.MinDepth = 0; vp.MaxDepth = 1;
    ID3D11DeviceContext_OMSetRenderTargets(g.ctx, 1, &best->rtv, NULL);
    ID3D11DeviceContext_RSSetViewports(g.ctx, 1, &vp);
    ID3D11DeviceContext_RSSetState(g.ctx, NULL);
    ID3D11DeviceContext_OMSetDepthStencilState(g.ctx, NULL, 0);
    ID3D11DeviceContext_OMSetBlendState(g.ctx, s_cc_blend, NULL, 0xFFFFFFFFu);
    ID3D11DeviceContext_IASetInputLayout(g.ctx, NULL);
    ID3D11DeviceContext_IASetPrimitiveTopology(g.ctx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    ID3D11DeviceContext_VSSetShader(g.ctx, s_cc_vs, NULL, 0);
    ID3D11DeviceContext_GSSetShader(g.ctx, NULL, NULL, 0);
    ID3D11DeviceContext_PSSetShader(g.ctx, s_cc_ps, NULL, 0);
    if (clips_shaders()) ID3D11DeviceContext_PSSetSamplers(g.ctx, 0, 1, &s_cl_lin);
    ID3D11DeviceContext_VSSetConstantBuffers(g.ctx, 0, 1, &s_cc_cb);
    ID3D11DeviceContext_PSSetConstantBuffers(g.ctx, 0, 1, &s_cc_cb);
    r[0] = x0 / W * 2 - 1; r[1] = 1 - y0 / H * 2; r[2] = (x0 + h * CLN_W / CLN_H) / W * 2 - 1; r[3] = 1 - (y0 + h) / H * 2;
    r[7] = s_cmp.st || rec || age < 3500 ? 1.0f : (float)(4000 - age) / 500.0f;
    ID3D11DeviceContext_UpdateSubresource(g.ctx, (ID3D11Resource *)s_cc_cb, 0, NULL, r, 0, 0);
    ID3D11DeviceContext_PSSetShaderResources(g.ctx, 0, 1, &srv);
    ID3D11DeviceContext_Draw(g.ctx, 4, 0);
    ID3D11DeviceContext_PSSetShaderResources(g.ctx, 0, 1, &none);
    bind_invalidate();
}
#endif

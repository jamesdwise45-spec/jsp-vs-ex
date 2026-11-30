/* present_pass_test: the present pass of toolkit patches 8001 (DOWNSAMPLE), 8003 (GRADE), 8004 (BLOOM), 8005 (LIGHT) and 8007 (HDR)
 * on the WARP rasterizer through D3D11. present_pass_test.py takes the shader text out of the patched rsx_d3d12_backend.c into
 * ds_vs.hlsl / ds_ps.hlsl in the current folder, builds this file and runs it there.
 * - Every macro combination of the shader compiles (ps_5_0): the filter modes, GRADE, BLOOM, LIGHT, HDR and the bloom stages.
 * - The filter against a CPU reference: a constant image stays constant at any ratio, exact 3x and 2x block averages in linear
 *   light, a 1.5x ratio, an enlarged axis (tent), Lanczos-2 on a constant image and on a ramp.
 * - Neutral GRADE and neutral LIGHT equal the plain filter; LIGHT and HDR10 (PQ) at set values match a CPU reference.
 * Build: cc -O1 present_pass_test.c -ld3d11 -ld3dcompiler -lm (Windows: llvm-mingw or MinGW). */
#define COBJMACROS
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static char* slurp(const char* p, long* n) { FILE* f = fopen(p, "rb"); if (!f) return NULL; fseek(f, 0, 2); *n = ftell(f); fseek(f, 0, 0);
    char* b = malloc(*n + 1); fread(b, 1, *n, f); b[*n] = 0; fclose(f); return b; }
static double lin(double c) { return c <= 0.04045 ? c / 12.92 : pow((c + 0.055) / 1.055, 2.4); }
static double enc(double c) { c = c < 0 ? 0 : c > 1 ? 1 : c; return c <= 0.0031308 ? c * 12.92 : 1.055 * pow(c, 1 / 2.4) - 0.055; }
static double lz(double x) { x = fabs(x); if (x < 1e-4) return 1; if (x >= 2) return 0; double p = 3.14159265 * x; return 2 * sin(p) * sin(p * 0.5) / (p * p); }

static float g_light[2] = { 0, 1 }; static int g_ref_light = 0;   /* 8005 */
static float g_hdr[2] = { 200, 200 }; static int g_ref_hdr = 0;    /* 8007: paper white, peak */
static double pq(double nits) { const double Y = pow(fmin(fmax(nits / 10000.0, 0), 1), 0.1593017578125);
    return pow((0.8359375 + 18.8515625 * Y) / (1 + 18.6875 * Y), 78.84375); }
/* CPU reference of the shader: one channel */
static double ref(const unsigned char* img, int sw, int sh, int dw, int dh, int ox, int oy, int mode)
{
    double sx = (double)sw / dw, sy = (double)sh / dh, cx = (ox + 0.5) * sx, cy = (oy + 0.5) * sy;
    double kx = sx > 1 ? sx : 1, ky = sy > 1 ? sy : 1, rx = mode == 2 ? 2 * kx : 0.5 * kx, ry = mode == 2 ? 2 * ky : 0.5 * ky;
    int lx = (int)floor(cx - rx), ly = (int)floor(cy - ry), hx = (int)ceil(cx + rx) - 1, hy = (int)ceil(cy + ry) - 1;
    if (lx < 0) lx = 0; if (ly < 0) ly = 0; if (hx > sw - 1) hx = sw - 1; if (hy > sh - 1) hy = sh - 1;
    double acc = 0, ws = 0;
    for (int y = ly; y <= hy; y++) {
        double wy = mode == 2 ? lz((y + 0.5 - cy) / ky) : fmax(0, fmin(y + 1.0, cy + ry) - fmax((double)y, cy - ry));
        for (int x = lx; x <= hx; x++) {
            double wx = mode == 2 ? lz((x + 0.5 - cx) / kx) : fmax(0, fmin(x + 1.0, cx + rx) - fmax((double)x, cx - rx));
            acc += wx * wy * lin(img[(y * sw + x) * 4] / 255.0); ws += wx * wy;
        }
    }
    double v = acc / (fabs(ws) > 1e-6 ? ws : 1);
    if (g_ref_light) {   /* 8005 LIGHT on a grey image (luma = the value) */
        const double l0 = v > 1e-6 ? v : 1e-6, t0 = 1 - fmin(fmax(l0 / 0.18, 0), 1); double n = l0 * (1 + g_light[0] * t0 * t0);
        if (g_light[1] < 1 && n > g_light[1]) { const double e = n - g_light[1]; n = g_light[1] + e / (1 + e / (1 - g_light[1])); }
        v *= n / l0; }
    if (g_ref_hdr) {   /* 8007 on a grey image: the 709 -> 2020 rows sum to 1, so grey stays grey */
        const double L = lin(enc(v)); double n = L * g_hdr[0];
        if (L > 0.75) { const double t = (L - 0.75) / 0.25; n *= 1 + (g_hdr[1] / g_hdr[0] - 1) * t * t; }
        return pq(n) * 255.0; }
    return enc(v) * 255.0;
}

static ID3D11Device* dev; static ID3D11DeviceContext* ctx; static ID3D11VertexShader* vsh; static ID3D11PixelShader* psh[6];   /* [3] = mode 1 with GRADE=1, [4] = mode 1 with LIGHT=1 */
static float g_grade[4] = { 0, 1, 1, 0 };

static int run(const char* name, const unsigned char* img, int sw, int sh, int dw, int dh, int mode, double tol)
{
    D3D11_TEXTURE2D_DESC td = {0}; td.Width = sw; td.Height = sh; td.MipLevels = 1; td.ArraySize = 1; td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    td.SampleDesc.Count = 1; td.Usage = D3D11_USAGE_DEFAULT; td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA sd = { img, (UINT)sw * 4, 0 };
    ID3D11Texture2D *src = NULL, *dst = NULL, *rb = NULL; ID3D11ShaderResourceView* srv = NULL; ID3D11RenderTargetView* rtv = NULL; ID3D11Buffer* cb = NULL;
    ID3D11Device_CreateTexture2D(dev, &td, &sd, &src);
    ID3D11Device_CreateShaderResourceView(dev, (ID3D11Resource*)src, NULL, &srv);
    td.Width = dw; td.Height = dh; td.BindFlags = D3D11_BIND_RENDER_TARGET;
    ID3D11Device_CreateTexture2D(dev, &td, NULL, &dst);
    ID3D11Device_CreateRenderTargetView(dev, (ID3D11Resource*)dst, NULL, &rtv);
    td.BindFlags = 0; td.Usage = D3D11_USAGE_STAGING; td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ID3D11Device_CreateTexture2D(dev, &td, NULL, &rb);
    float k[16] = { (float)dw, (float)dh, 0, 0, g_grade[0], g_grade[1], g_grade[2], g_grade[3], 0, 0, g_light[0], g_light[1], g_hdr[0], g_hdr[1], 0, 0 };
    D3D11_BUFFER_DESC bd = {0}; bd.ByteWidth = 64; bd.Usage = D3D11_USAGE_DEFAULT; bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    D3D11_SUBRESOURCE_DATA cd = { k, 0, 0 };
    ID3D11Device_CreateBuffer(dev, &bd, &cd, &cb);
    D3D11_VIEWPORT vp = { 0, 0, (float)dw, (float)dh, 0, 1 };
    ID3D11DeviceContext_OMSetRenderTargets(ctx, 1, &rtv, NULL);
    ID3D11DeviceContext_RSSetViewports(ctx, 1, &vp);
    ID3D11DeviceContext_IASetPrimitiveTopology(ctx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D11DeviceContext_VSSetShader(ctx, vsh, NULL, 0);
    ID3D11DeviceContext_PSSetShader(ctx, psh[mode], NULL, 0);
    if (mode == 3) mode = 1;   /* the reference is the ungraded filter */
    if (mode == 4) { mode = 1; g_ref_light = 1; }   /* the filter plus the reference LIGHT */
    if (mode == 5) { mode = 1; g_ref_hdr = 1; }     /* the filter plus the reference HDR10 encode */
    ID3D11DeviceContext_PSSetShaderResources(ctx, 0, 1, &srv);
    ID3D11DeviceContext_PSSetConstantBuffers(ctx, 0, 1, &cb);
    ID3D11DeviceContext_Draw(ctx, 3, 0);
    ID3D11DeviceContext_CopyResource(ctx, (ID3D11Resource*)rb, (ID3D11Resource*)dst);
    D3D11_MAPPED_SUBRESOURCE m;
    ID3D11DeviceContext_Map(ctx, (ID3D11Resource*)rb, 0, D3D11_MAP_READ, 0, &m);
    double worst = 0; int wx = 0, wy = 0;
    for (int y = 0; y < dh; y++) for (int x = 0; x < dw; x++) {
        const double g = ((unsigned char*)m.pData)[y * m.RowPitch + x * 4], r = ref(img, sw, sh, dw, dh, x, y, mode);
        if (fabs(g - r) > worst) { worst = fabs(g - r); wx = x; wy = y; }
    }
    ID3D11DeviceContext_Unmap(ctx, (ID3D11Resource*)rb, 0);
    g_ref_light = 0; g_ref_hdr = 0;
    const int ok = worst <= tol;
    printf("%-40s %4dx%-4d -> %4dx%-4d mode %d: worst |gpu-ref| %.2f at (%d,%d) %s\n", name, sw, sh, dw, dh, mode, worst, wx, wy, ok ? "OK" : "FAIL");
    ID3D11Buffer_Release(cb); ID3D11Texture2D_Release(rb); ID3D11RenderTargetView_Release(rtv); ID3D11Texture2D_Release(dst);
    ID3D11ShaderResourceView_Release(srv); ID3D11Texture2D_Release(src);
    return ok;
}

int main(void)
{
    D3D_FEATURE_LEVEL fl = D3D_FEATURE_LEVEL_11_0;
    if (FAILED(D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, 0, &fl, 1, D3D11_SDK_VERSION, &dev, NULL, &ctx))) { puts("no WARP"); return 2; }
    long n; char* vs = slurp("ds_vs.hlsl", &n); ID3DBlob *b = NULL, *e = NULL;
    if (!vs) { puts("no ds_vs.hlsl here"); return 2; }
    if (FAILED(D3DCompile(vs, n, "vs", NULL, NULL, "main", "vs_5_0", 0, 0, &b, &e))) { puts("vs compile"); return 2; }
    ID3D11Device_CreateVertexShader(dev, ID3D10Blob_GetBufferPointer(b), ID3D10Blob_GetBufferSize(b), NULL, &vsh);
    char* ps = slurp("ds_ps.hlsl", &n);
    if (!ps) { puts("no ds_ps.hlsl here"); return 2; }
    for (int mode = 1; mode <= 2; mode++) {
        D3D_SHADER_MACRO d[2] = { { "DS_MODE", mode == 2 ? "2" : "1" }, { NULL, NULL } };
        if (FAILED(D3DCompile(ps, n, "ps", d, NULL, "main", "ps_5_0", 0, 0, &b, &e))) { puts(e ? (char*)ID3D10Blob_GetBufferPointer(e) : "ps"); return 2; }
        ID3D11Device_CreatePixelShader(dev, ID3D10Blob_GetBufferPointer(b), ID3D10Blob_GetBufferSize(b), NULL, &psh[mode]);
    }
    { D3D_SHADER_MACRO d[3] = { { "DS_MODE", "1" }, { "GRADE", "1" }, { NULL, NULL } };
      if (FAILED(D3DCompile(ps, n, "ps", d, NULL, "main", "ps_5_0", 0, 0, &b, &e))) { puts(e ? (char*)ID3D10Blob_GetBufferPointer(e) : "ps grade"); return 2; }
      ID3D11Device_CreatePixelShader(dev, ID3D10Blob_GetBufferPointer(b), ID3D10Blob_GetBufferSize(b), NULL, &psh[3]); }
    { D3D_SHADER_MACRO d[3] = { { "DS_MODE", "1" }, { "LIGHT", "1" }, { NULL, NULL } };
      if (FAILED(D3DCompile(ps, n, "ps", d, NULL, "main", "ps_5_0", 0, 0, &b, &e))) { puts(e ? (char*)ID3D10Blob_GetBufferPointer(e) : "ps light"); return 2; }
      ID3D11Device_CreatePixelShader(dev, ID3D10Blob_GetBufferPointer(b), ID3D10Blob_GetBufferSize(b), NULL, &psh[4]); }
    { D3D_SHADER_MACRO d[3] = { { "DS_MODE", "1" }, { "HDR", "1" }, { NULL, NULL } };
      if (FAILED(D3DCompile(ps, n, "ps", d, NULL, "main", "ps_5_0", 0, 0, &b, &e))) { puts(e ? (char*)ID3D10Blob_GetBufferPointer(e) : "ps hdr"); return 2; }
      ID3D11Device_CreatePixelShader(dev, ID3D10Blob_GetBufferPointer(b), ID3D10Blob_GetBufferSize(b), NULL, &psh[5]); }
    int all = 1;
    {   /* every macro combination the backend can ask for compiles */
        static const char* const st[3] = { "0", "1", "2" }; int bad = 0, nc = 0;
        for (int s = 0; s < 3; s++) for (int m = 0; m < 32; m++) {
            if (s && m) continue;   /* stages 1 and 2 are built with every option 0 */
            D3D_SHADER_MACRO d[7] = { { "DS_MODE", (m & 1) ? "2" : "1" }, { "GRADE", (m & 2) ? "1" : "0" }, { "BLOOM", (m & 4) ? "1" : "0" },
                                      { "LIGHT", (m & 8) ? "1" : "0" }, { "HDR", (m & 16) ? "1" : "0" }, { "STAGE", st[s] }, { NULL, NULL } };
            ID3DBlob *cb = NULL, *ce = NULL; nc++;
            if (FAILED(D3DCompile(ps, n, "ps", d, NULL, "main", "ps_5_0", 0, 0, &cb, &ce))) {
                bad++; printf("compile FAIL: DS_MODE %s GRADE %s BLOOM %s LIGHT %s HDR %s STAGE %s\n%s\n", d[0].Definition, d[1].Definition,
                              d[2].Definition, d[3].Definition, d[4].Definition, d[5].Definition, ce ? (char*)ID3D10Blob_GetBufferPointer(ce) : ""); }
            if (cb) ID3D10Blob_Release(cb); if (ce) ID3D10Blob_Release(ce);
        }
        printf("%-40s %d of %d compile %s\n", "shader variants (ps_5_0)", nc - bad, nc, bad ? "FAIL" : "OK"); all &= !bad;
    }
    enum { W = 384, H = 216 };
    unsigned char* img = malloc(W * H * 4);
    /* constant grey */
    for (int i = 0; i < W * H * 4; i++) img[i] = 140;
    all &= run("constant, exact 3x", img, W, H, W / 3, H / 3, 1, 1.0);
    all &= run("constant, 1.5x", img, W, H, W * 2 / 3, H * 2 / 3, 1, 1.0);
    all &= run("constant, Lanczos 2.37x", img, W, H, 162, 91, 2, 1.0);
    /* 1-pixel checkerboard black/white: a 2x or 3x area average is the linear-light mean (about 188 in sRGB), not 128 */
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) for (int c = 0; c < 4; c++) img[(y * W + x) * 4 + c] = ((x + y) & 1) ? 255 : 0;
    all &= run("checkerboard, exact 2x", img, W, H, W / 2, H / 2, 1, 1.0);
    all &= run("checkerboard, 1.5x", img, W, H, 256, 144, 1, 1.0);
    all &= run("checkerboard, 2.5x", img, W, H, 154, 86, 1, 1.0);
    /* a ramp, then an enlarged axis (wider than the source: tent) */
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) for (int c = 0; c < 4; c++) img[(y * W + x) * 4 + c] = (unsigned char)((x * 255) / (W - 1));
    all &= run("ramp, 3x", img, W, H, W / 3, H / 3, 1, 1.0);
    all &= run("ramp, x enlarged, y 2x", img, W, H, 500, H / 2, 1, 1.0);
    all &= run("ramp, Lanczos 3x", img, W, H, W / 3, H / 3, 2, 1.0);
    { /* the linear-light claim itself: a 2x2 white/black block becomes ~188, a plain sRGB average would be ~128 */
      for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) for (int c = 0; c < 4; c++) img[(y * W + x) * 4 + c] = ((x + y) & 1) ? 255 : 0;
      const double v = ref(img, W, H, W / 2, H / 2, 10, 10, 1);
      printf("checkerboard 2x value %.1f (linear-light mean of 0 and 255 = %.1f) %s\n", v, enc(0.5) * 255, fabs(v - enc(0.5) * 255) < 0.5 ? "OK" : "FAIL");
      all &= fabs(v - enc(0.5) * 255) < 0.5; }
    /* GRADE with neutral values (exposure 0, contrast 1, saturation 1, warmth 0) must equal the plain filter */
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) for (int c = 0; c < 4; c++) img[(y * W + x) * 4 + c] = (unsigned char)((x * 255) / (W - 1) * (c + 1) / 4);
    all &= run("GRADE neutral == no grade, 3x", img, W, H, W / 3, H / 3, 3, 1.0);
    all &= run("GRADE neutral == no grade, 1x", img, W, H, W, H, 3, 1.0);
    /* 8005 LIGHT: neutral (shadows 0, no shoulder) equals the plain filter; set values match the CPU reference on a grey ramp */
    all &= run("LIGHT neutral == no light, 3x", img, W, H, W / 3, H / 3, 4, 1.0);
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) for (int c = 0; c < 4; c++) img[(y * W + x) * 4 + c] = (unsigned char)((x * 255) / (W - 1));
    g_light[0] = 0.25f; g_light[1] = 0.8f;
    all &= run("LIGHT 0.25/0.8 vs ref, grey ramp 1x", img, W, H, W, H, 4, 1.0);
    all &= run("LIGHT 0.25/0.8 vs ref, grey ramp 3x", img, W, H, W / 3, H / 3, 4, 1.0);
    g_light[0] = 1.0f; g_light[1] = 0.5f;
    all &= run("LIGHT 1/0.5 (max) vs ref, 1x", img, W, H, W, H, 4, 1.0);
    { const double d = ref(img, W, H, W, H, 30, 0, 1); g_ref_light = 1; const double l = ref(img, W, H, W, H, 30, 0, 1), z = ref(img, W, H, W, H, 0, 0, 1);
      const double hi = ref(img, W, H, W, H, W - 1, 0, 1); g_ref_light = 0;
      printf("LIGHT 1/0.5: dark %.1f -> %.1f, black -> %.1f, white -> %.1f (rolled off) %s\n", d, l, z, hi, (l > d && z < 0.5 && hi < 255) ? "OK" : "FAIL");
      all &= l > d && z < 0.5 && hi < 255; }
    g_light[0] = 0; g_light[1] = 1;
    /* 8007 HDR10: PQ of known levels, then the shader against the CPU reference on a grey ramp */
    { const double a = pq(100), b2 = pq(1000), c = pq(10000);
      printf("PQ(100)=%.4f (0.5081) PQ(1000)=%.4f (0.7518) PQ(10000)=%.4f (1) %s\n", a, b2, c,
             (fabs(a - 0.5081) < 0.001 && fabs(b2 - 0.7518) < 0.001 && fabs(c - 1) < 1e-6) ? "OK" : "FAIL");
      all &= fabs(a - 0.5081) < 0.001 && fabs(b2 - 0.7518) < 0.001 && fabs(c - 1) < 1e-6; }
    g_hdr[0] = 200; g_hdr[1] = 200;
    all &= run("HDR 200/200 vs ref, grey ramp 1x", img, W, H, W, H, 5, 1.0);
    g_hdr[0] = 200; g_hdr[1] = 1000;
    all &= run("HDR 200/1000 vs ref, grey ramp 1x", img, W, H, W, H, 5, 1.0);
    all &= run("HDR 200/1000 vs ref, grey ramp 3x", img, W, H, W / 3, H / 3, 5, 1.0);
    { g_ref_hdr = 1; const double w = ref(img, W, H, W, H, W - 1, 0, 1); g_ref_hdr = 0;
      printf("HDR 200/1000: white -> %.1f/255 = PQ %.4f (1000 nits = 0.7518) %s\n", w, w / 255, fabs(w / 255 - 0.7518) < 0.002 ? "OK" : "FAIL");
      all &= fabs(w / 255 - 0.7518) < 0.002; }
    g_hdr[0] = 200; g_hdr[1] = 200;
    printf("%s\n", all ? "ALL OK" : "SOME FAILED");
    return all ? 0 : 1;
}

/* Linux (DXVK-native): D3DCompile and D3DCreateBlob without a hard link to an HLSL compiler.
 *
 * DXVK-native has no shader compiler. D3DCompile loads vkd3d's (libvkd3d-utils.so.1, which implements the
 * d3dcompiler API) on first use; when it is missing, the compile fails with a clear message and the renderer
 * falls back as it does for any failed compile. D3DCreateBlob (the shader cache hands its stored bytecode to
 * the renderer through one) is ours, so a filled cache works with no compiler at all. */
#include <d3dcompiler.h>
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- a plain memory blob (ID3DBlob) ---- */
typedef struct { ID3D10BlobVtbl *vt; volatile LONG refs; SIZE_T size; unsigned char data[]; } LxBlob;
static HRESULT STDMETHODCALLTYPE blob_qi(ID3D10Blob *b, REFIID iid, void **out) { (void)iid; *out = b; b->lpVtbl->AddRef(b); return S_OK; }
static ULONG STDMETHODCALLTYPE blob_addref(ID3D10Blob *b) { return (ULONG)__atomic_add_fetch(&((LxBlob *)b)->refs, 1, __ATOMIC_SEQ_CST); }
static ULONG STDMETHODCALLTYPE blob_release(ID3D10Blob *b)
{
    LONG n = __atomic_sub_fetch(&((LxBlob *)b)->refs, 1, __ATOMIC_SEQ_CST);
    if (!n) free(b);
    return (ULONG)n;
}
static void *STDMETHODCALLTYPE blob_ptr(ID3D10Blob *b) { return ((LxBlob *)b)->data; }
static SIZE_T STDMETHODCALLTYPE blob_size(ID3D10Blob *b) { return ((LxBlob *)b)->size; }
static ID3D10BlobVtbl s_blob_vt = { blob_qi, blob_addref, blob_release, blob_ptr, blob_size };

HRESULT WINAPI D3DCreateBlob(SIZE_T data_size, ID3DBlob **blob)
{
    LxBlob *b;
    if (!blob) return E_INVALIDARG;
    b = (LxBlob *)calloc(1, sizeof *b + (data_size ? data_size : 1));
    if (!b) { *blob = NULL; return E_OUTOFMEMORY; }
    b->vt = &s_blob_vt; b->refs = 1; b->size = data_size;
    *blob = (ID3DBlob *)b;
    return S_OK;
}

/* ---- the HLSL compiler, from vkd3d when it is there ---- */
HRESULT WINAPI D3DCompile(const void *data, SIZE_T data_size, const char *filename,
        const D3D_SHADER_MACRO *defines, ID3DInclude *include, const char *entrypoint,
        const char *target, UINT sflags, UINT eflags, ID3DBlob **shader, ID3DBlob **error_messages)
{
    static pD3DCompile real;
    static int tried;
    if (!tried) {
        static const char *names[] = { "libvkd3d-utils.so.1", "libvkd3d-utils.so" };
        unsigned i;
        tried = 1;
        for (i = 0; i < sizeof names / sizeof names[0] && !real; i++) {
            void *m = dlopen(names[i], RTLD_NOW | RTLD_LOCAL);
            if (m) real = (pD3DCompile)dlsym(m, "D3DCompile");
        }
        fprintf(stderr, real ? "[D3DC] HLSL compiler: vkd3d-utils\n"
                             : "[D3DC] no HLSL compiler (libvkd3d-utils.so.1 not found): only shaders already in the cache\n");
    }
    if (shader) *shader = NULL;
    if (error_messages) *error_messages = NULL;
    if (!real) {
        static const char msg[] = "no HLSL compiler: install vkd3d (libvkd3d-utils.so.1)";
        if (error_messages && SUCCEEDED(D3DCreateBlob(sizeof msg, error_messages)))
            memcpy((*error_messages)->lpVtbl->GetBufferPointer(*error_messages), msg, sizeof msg);
        return E_FAIL;
    }
    return real(data, data_size, filename, defines, include, entrypoint, target, sflags, eflags, shader, error_messages);
}

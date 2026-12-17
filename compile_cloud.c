/* Build-time only: embed the single cloud mask shader in binkw32.dll. */
#define COBJMACROS
#include <windows.h>
#include <d3dcompiler.h>
#include <stdio.h>

int main(void) {
    ID3DBlob *code=NULL, *errors=NULL;
    HRESULT hr=D3DCompileFromFile(L"cloud.hlsl",NULL,NULL,"cloudPS","ps_2_a",
                                  D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&errors);
    if (errors) {
        fputs(ID3D10Blob_GetBufferPointer(errors),stderr);
        ID3D10Blob_Release(errors);
    }
    if (FAILED(hr)) return 1;
    const DWORD *words=ID3D10Blob_GetBufferPointer(code);
    puts("static const DWORD ps_cloudPS[] = {");
    for (size_t j=0;j<ID3D10Blob_GetBufferSize(code)/4;j++)
        printf("0x%08lx,%s",words[j],j%8==7 ? "\n" : "");
    puts("\n};");
    ID3D10Blob_Release(code);
    return fflush(stdout) || ferror(stdout);
}

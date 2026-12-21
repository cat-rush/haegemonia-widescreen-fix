/* Build-time only. Embed the compiled shaders in the Fix core. */
#define COBJMACROS
#include <windows.h>
#include <d3dcompiler.h>
#include <stdio.h>

int main(void) {
    const char *entry[] = {"extract", "reduce", "expand", "finish", "seedMSAA", "shellVS", "shellPS", "sky", "smoothSky", "joinSky", "hullPS", "hullLitPS", "waterPS", "cloudPS", "lightCapture", "lightForward", "lightLocal", "lightForwardSingle", "lightLocalSingle",
        "lightShadow", "lightShadowSingle", "lightAO", "lightAOSingle", "softDepth", "softQuad", "softWorld"};
    for (unsigned i = 0; i < ARRAYSIZE(entry); ++i) {
        int shell = !strncmp(entry[i],"shell",5), vertex = !strcmp(entry[i],"shellVS");
        ID3DBlob *code = NULL, *errors = NULL;
        int reflection = !strncmp(entry[i],"hull",4) || !strcmp(entry[i],"waterPS");
        int cloud = !strcmp(entry[i],"cloudPS");
        int sky = !strcmp(entry[i],"sky") || !strcmp(entry[i],"smoothSky");
        int lighting = !strncmp(entry[i],"light",5);
        int particle = !strncmp(entry[i],"soft",4);
        LPCWSTR source = particle ? L"particles.hlsl" : lighting ? L"lighting.hlsl" : shell || cloud ? L"atmosphere.hlsl" : reflection ? L"reflections.hlsl" : L"postfx.hlsl";
        D3D_SHADER_MACRO defines[3]={0};
        int count=0;
        const char *main=entry[i];
        if (lighting && strcmp(main,"lightCapture")) {
            if (strstr(main,"Single")) defines[count++]=(D3D_SHADER_MACRO){"HG_SINGLE_LIGHT","1"};
            if (strstr(main,"Shadow")) defines[count++]=(D3D_SHADER_MACRO){"HG_SHADOW_ONLY","1"};
            if (strstr(main,"AO")) defines[count++]=(D3D_SHADER_MACRO){"HG_AO_ONLY","1"};
            main=strstr(main,"Forward") ? "lightForward" : "lightLocal";
        }
        HRESULT hr = D3DCompileFromFile(source, defines, D3D_COMPILE_STANDARD_FILE_INCLUDE,
            main, vertex ? "vs_3_0" : sky ? "ps_2_0" : reflection || cloud || lighting || particle || !strcmp(main,"joinSky") ? "ps_2_a" : "ps_3_0",
            D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors);
        if (errors) {
            fputs(ID3D10Blob_GetBufferPointer(errors), stderr);
            ID3D10Blob_Release(errors);
        }
        if (FAILED(hr)) { fprintf(stderr, "%s: %08lx\n", entry[i], hr); return 1; }
        DWORD *words = ID3D10Blob_GetBufferPointer(code);
        printf("static const DWORD %s_%s[] = {\n", vertex ? "vs" : "ps", entry[i]);
        for (size_t j=0; j<ID3D10Blob_GetBufferSize(code)/4; ++j)
            printf("0x%08lx,%s", words[j], j%8==7 ? "\n" : "");
        puts("\n};");
        ID3D10Blob_Release(code);
    }
    return fflush(stdout) || ferror(stdout);
}

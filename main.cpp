#include <mod/amlmod.h>
#include <mod/logger.h>
#include <cmath>
#include <cstdint>
#include <cstdio>

MYMOD(net.minebloco.gtasa, MineBloco, 0.3, MineBloco)
NEEDGAME(com.rockstargames.gtasa)

struct Vec { float x, y, z; };
struct Vertex { Vec pos, normal; uint8_t r, g, b, a; float u, v; };

static void* (*FindPlayerPed)(int);
static Vec   (*FindPlayerCoors)(int);
static void* (*Im3DTransform)(Vertex*, unsigned, void*, unsigned);
static int   (*Im3DRender)(int, uint16_t*, int);
static int   (*Im3DEnd)();
static int   (*SetState)(int, void*);

static Vec bloco;
static bool criado = false;
static int quadros = 0;

static void Log(const char* texto) {
    logger->Info("%s", texto);
    FILE* f = std::fopen("/sdcard/Android/data/com.rockstargames.gtasa/files/minebloco.txt", "a");
    if (f) { std::fprintf(f, "%s\n", texto); std::fclose(f); }
}

static void Desenhar(const Vec& c) {
    static const float F[6][9] = {
        {0,0,1, 1,0,0, 0,1,0}, {0,0,0, 1,0,0, 0,1,0},
        {0,0,0, 1,0,0, 0,0,1}, {0,1,0, 1,0,0, 0,0,1},
        {0,0,0, 0,1,0, 0,0,1}, {1,0,0, 0,1,0, 0,0,1}};
    static Vertex v[384];
    static uint16_t idx[576];
    const int q[4][2] = {{0,0},{1,0},{1,1},{0,1}};
    const int tri[6] = {0,1,2,0,2,3};
    int nv = 0, ni = 0;
    for (int f = 0; f < 6; f++)
    for (int i = 0; i < 4; i++)
    for (int j = 0; j < 4; j++) {
        int tom = ((i * 7 + j * 13 + f * 5) % 5) * 9 - 18;
        bool grama = f == 0 || (f >= 2 && (j == 3 || (j == 2 && i % 2)));
        float luz = f == 0 ? 1.0f : f == 1 ? 0.5f : f < 4 ? 0.8f : 0.65f;
        uint8_t r = (uint8_t)(((grama ? 95 : 134) + tom) * luz);
        uint8_t g = (uint8_t)(((grama ? 159 : 96) + tom) * luz);
        uint8_t b = (uint8_t)(((grama ? 53 : 67) + tom) * luz);
        for (int k = 0; k < 4; k++) {
            float s = (i + q[k][0]) / 4.0f, t = (j + q[k][1]) / 4.0f;
            const float* a = F[f];
            v[nv + k] = {{c.x - 0.5f + a[0] + a[3]*s + a[6]*t,
                          c.y - 0.5f + a[1] + a[4]*s + a[7]*t,
                          c.z - 0.5f + a[2] + a[5]*s + a[8]*t},
                         {0, 0, 1}, r, g, b, 255, 0, 0};
        }
        for (int k = 0; k < 6; k++) idx[ni++] = nv + tri[k];
        nv += 4;
    }
    if (Im3DTransform(v, nv, nullptr, 0)) {
        Im3DRender(3, idx, ni);
        Im3DEnd();
    }
}

static void Colisao() {
    char* ped = (char*)FindPlayerPed(-1);
    char* matriz = *(char**)(ped + 0x18);
    if (!matriz) return;
    Vec* pos = (Vec*)(matriz + 0x30);
    Vec real = FindPlayerCoors(-1);
    // so mexe se for mesmo o CJ a pe
    if (std::fabs(pos->x - real.x) > 0.1f || std::fabs(pos->y - real.y) > 0.1f) return;

    float dx = pos->x - bloco.x, dy = pos->y - bloco.y;
    if (std::fabs(dx) >= 0.8f || std::fabs(dy) >= 0.8f) return;

    float pes = pos->z - 1.0f;
    float topo = bloco.z + 0.5f, base = bloco.z - 0.5f;
    if (pes >= topo || pos->z + 0.8f <= base) return;

    if (pes >= topo - 0.35f) {
        pos->z = topo + 1.0f;  // fica em cima
    } else if (std::fabs(dx) > std::fabs(dy)) {
        pos->x = bloco.x + (dx > 0 ? 0.8f : -0.8f);
    } else {
        pos->y = bloco.y + (dy > 0 ? 0.8f : -0.8f);
    }
}

DECL_HOOKv(RenderEffects) {
    RenderEffects();
    if (!FindPlayerPed(-1)) return;
    if (!criado && ++quadros > 300) {
        Vec p = FindPlayerCoors(-1);
        bloco = {p.x + 2.0f, p.y, p.z - 0.5f};
        criado = true;
        Log("bloco criado");
    }
    if (!criado) return;
    Colisao();
    SetState(1, nullptr);
    SetState(6, (void*)1);
    SetState(8, (void*)1);
    SetState(12, (void*)0);
    SetState(20, (void*)1);
    Desenhar(bloco);
    SetState(20, (void*)2);
    SetState(12, (void*)1);
}

ON_MOD_LOAD() {
    logger->SetTag("MineBloco");
    Log("mod carregado");
    void* h = aml->GetLibHandle("libGTASA.so");
    if (!h) { Log("libGTASA nao encontrada"); return; }

    SET_TO(FindPlayerPed, aml->GetSym(h, "_Z13FindPlayerPedi"));
    SET_TO(FindPlayerCoors, aml->GetSym(h, "_Z15FindPlayerCoorsi"));
    SET_TO(Im3DTransform, aml->GetSym(h, "_Z15RwIm3DTransformP18RxObjSpace3DVertexjP11RwMatrixTagj"));
    SET_TO(Im3DRender, aml->GetSym(h, "_Z28RwIm3DRenderIndexedPrimitive15RwPrimitiveTypePti"));
    SET_TO(Im3DEnd, aml->GetSym(h, "_Z9RwIm3DEndv"));
    SET_TO(SetState, aml->GetSym(h, "_Z16RwRenderStateSet13RwRenderStatePv"));
    void* render = (void*)aml->GetSym(h, "_Z13RenderEffectsv");

    if (!FindPlayerPed || !FindPlayerCoors || !Im3DTransform || !Im3DRender ||
        !Im3DEnd || !SetState || !render) {
        Log("simbolo nao encontrado");
        return;
    }
    HOOK(RenderEffects, render);
    Log("hook OK");
}

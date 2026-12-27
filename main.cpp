#include <mod/amlmod.h>
#include <mod/logger.h>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <atomic>
#include <vector>

MYMOD(net.minebloco.gtasa, MineBloco, 0.7, MineBloco)
NEEDGAME(com.rockstargames.gtasa)

struct Vec { float x, y, z; };
struct Vertex { Vec pos, normal; uint8_t r, g, b, a; float u, v; };

static void* (*FindPlayerPed)(int);
static Vec   (*FindPlayerCoors)(int);
static void* (*Im3DTransform)(Vertex*, unsigned, void*, unsigned);
static int   (*Im3DRender)(int, uint16_t*, int);
static int   (*Im3DEnd)();
static int   (*SetState)(int, void*);

static float (*FindPlayerHeading)(int);
struct Rect { float esq, cima, dir, baixo; };
struct Cor { uint8_t r, g, b, a; };
static void (*DrawRect)(const Rect&, const Cor&);
struct Tela { const char* nome; int w, h; };
static Tela* tela;

// formato: 0 cubo, 1 laje, 2 pilar, 3 escada. tipo: 0 grama, 1 pedra, 2 madeira
struct Bloco { Vec c; int formato, tipo, dir; };
struct Caixa { Vec mn, mx; };
static std::vector<Bloco> blocos;
static Bloco guia = {{0, 0, 0}, 0, 0, 0};
static bool menu = false;
static std::atomic<int> acao{0};
static const int DX[4] = {0, -1, 0, 1}, DY[4] = {1, 0, -1, 0};

static int Caixas(const Bloco& b, Caixa* o) {
    Vec c = b.c;
    float h = b.formato == 2 ? 0.2f : 0.5f;
    float teto = (b.formato == 1 || b.formato == 3) ? c.z : c.z + 0.5f;
    o[0] = {{c.x - h, c.y - h, c.z - 0.5f}, {c.x + h, c.y + h, teto}};
    if (b.formato != 3) return 1;
    float x = c.x + DX[b.dir] * 0.25f, y = c.y + DY[b.dir] * 0.25f;
    float lx = DX[b.dir] ? 0.25f : 0.5f, ly = DY[b.dir] ? 0.25f : 0.5f;
    o[1] = {{x - lx, y - ly, c.z}, {x + lx, y + ly, c.z + 0.5f}};
    return 2;
}

static void Log(const char* texto) {
    logger->Info("%s", texto);
    FILE* f = std::fopen("/sdcard/Android/data/com.rockstargames.gtasa/files/minebloco.txt", "a");
    if (f) { std::fprintf(f, "%s\n", texto); std::fclose(f); }
}

static void Desenhar(const Caixa& c, int tipo, uint8_t alfa) {
    static const float F[6][9] = {
        {0,0,1, 1,0,0, 0,1,0}, {0,0,0, 1,0,0, 0,1,0},
        {0,0,0, 1,0,0, 0,0,1}, {0,1,0, 1,0,0, 0,0,1},
        {0,0,0, 0,1,0, 0,0,1}, {1,0,0, 0,1,0, 0,0,1}};
    static const int COR[4][3] = {{95,159,53}, {134,96,67}, {128,128,128}, {162,130,78}};
    static Vertex v[384];
    static uint16_t idx[576];
    const int q[4][2] = {{0,0},{1,0},{1,1},{0,1}};
    const int tri[6] = {0,1,2,0,2,3};
    float tx = c.mx.x - c.mn.x, ty = c.mx.y - c.mn.y, tz = c.mx.z - c.mn.z;
    int nv = 0, ni = 0;
    for (int f = 0; f < 6; f++)
    for (int i = 0; i < 4; i++)
    for (int j = 0; j < 4; j++) {
        int tom = ((i * 7 + j * 13 + f * 5) % 5) * 9 - 18;
        if (tipo == 2) tom = (j % 2) * 24 - 16 + (i % 2) * 6;
        bool grama = f == 0 || (f >= 2 && (j == 3 || (j == 2 && i % 2)));
        const int* base = COR[tipo == 0 ? (grama ? 0 : 1) : tipo + 1];
        float luz = f == 0 ? 1.0f : f == 1 ? 0.5f : f < 4 ? 0.8f : 0.65f;
        for (int k = 0; k < 4; k++) {
            float s = (i + q[k][0]) / 4.0f, t = (j + q[k][1]) / 4.0f;
            const float* a = F[f];
            v[nv + k] = {{c.mn.x + tx * (a[0] + a[3]*s + a[6]*t),
                          c.mn.y + ty * (a[1] + a[4]*s + a[7]*t),
                          c.mn.z + tz * (a[2] + a[5]*s + a[8]*t)},
                         {0, 0, 1},
                         (uint8_t)((base[0] + tom) * luz), (uint8_t)((base[1] + tom) * luz),
                         (uint8_t)((base[2] + tom) * luz), alfa, 0, 0};
        }
        for (int k = 0; k < 6; k++) idx[ni++] = nv + tri[k];
        nv += 4;
    }
    if (Im3DTransform(v, nv, nullptr, 0)) {
        Im3DRender(3, idx, ni);
        Im3DEnd();
    }
}

static int offVel = -1;  // onde fica a velocidade vertical (descoberto no jogo)

DECL_HOOKv(Gravidade, void* self) {
    if (offVel >= 0 || self != FindPlayerPed(-1)) { Gravidade(self); return; }
    float antesG[96];
    float* mem = (float*)self;
    for (int i = 0; i < 96; i++) antesG[i] = mem[i];
    Gravidade(self);
    for (int i = 0; i < 96; i++) {
        float d = mem[i] - antesG[i];
        if (d < -0.0001f && d > -0.1f) { offVel = i; Log("velocidade encontrada"); break; }
    }
}

static void Colisao() {
    static Vec antes;
    static bool temAntes = false;
    char* ped = (char*)FindPlayerPed(-1);
    if (!ped) { temAntes = false; return; }
    char* matriz = *(char**)(ped + 0x18);
    if (!matriz) return;
    Vec* pos = (Vec*)(matriz + 0x30);
    Vec real = FindPlayerCoors(-1);
    if (std::fabs(pos->x - real.x) > 0.1f || std::fabs(pos->y - real.y) > 0.1f) {
        temAntes = false;
        return;
    }
    if (!temAntes) { antes = *pos; temAntes = true; }
    Caixa cx[2];
    for (auto& b : blocos) {
        int n = Caixas(b, cx);
        for (int i = 0; i < n; i++) {
            float mx = (cx[i].mn.x + cx[i].mx.x) / 2, my = (cx[i].mn.y + cx[i].mx.y) / 2;
            float lx = (cx[i].mx.x - cx[i].mn.x) / 2 + 0.35f;
            float ly = (cx[i].mx.y - cx[i].mn.y) / 2 + 0.35f;
            float topo = cx[i].mx.z, base = cx[i].mn.z;
            float dx = pos->x - mx, dy = pos->y - my, pes = pos->z - 1.0f;
            if (std::fabs(dx) >= lx || std::fabs(dy) >= ly) continue;
            if (pes >= topo || pos->z + 0.8f <= base) continue;
            if (antes.z - 1.0f >= topo - 0.05f || pes >= topo - 0.55f) {
                pos->z = topo + 1.0f;
                // zera a queda, senao o jogo acumula velocidade e mata o CJ
                if (offVel >= 0) ((float*)ped)[offVel] = 0.0f;
            } else {
                float ax = antes.x - mx, ay = antes.y - my;
                bool ladoX = std::fabs(ax) >= lx ||
                    (std::fabs(ay) < ly && lx - std::fabs(dx) < ly - std::fabs(dy));
                if (ladoX) pos->x = mx + (ax > 0 ? lx : -lx);
                else       pos->y = my + (ay > 0 ? ly : -ly);
            }
        }
    }
    antes = *pos;
}

static float Rumo() { return 0.0f; }  // teste: direcoes fixas

static void TrazerGuia() {
    Vec p = FindPlayerCoors(-1);
    int d = (int)std::lround(Rumo() / 1.5708f) & 3;
    guia.c = {std::floor(p.x) + 0.5f + DX[d] * 2, std::floor(p.y) + 0.5f + DY[d] * 2, p.z - 0.5f};
}

static int NoGuia() {
    for (int i = 0; i < (int)blocos.size(); i++)
        if (std::fabs(blocos[i].c.x - guia.c.x) < 0.1f &&
            std::fabs(blocos[i].c.y - guia.c.y) < 0.1f &&
            std::fabs(blocos[i].c.z - guia.c.z) < 0.6f) return i;
    return -1;
}

// 1 menu, 2 esquerda, 3 frente, 4 direita, 5 sobe, 6 colocar
// 7 formato, 8 tras, 9 tipo, 10 desce, 11 apagar
static void Executar(int a) {
    int d = (int)std::lround(Rumo() / 1.5708f) & 3;
    int lado = a == 2 ? 1 : a == 4 ? 3 : a == 8 ? 2 : 0;
    if (a == 1) { Log("1 clicou no menu"); menu = !menu; if (menu) TrazerGuia(); Log("2 guia posicionado"); }
    else if (a == 2 || a == 3 || a == 4 || a == 8) {
        guia.c.x += DX[(d + lado) & 3];
        guia.c.y += DY[(d + lado) & 3];
    }
    else if (a == 5) guia.c.z += 1;
    else if (a == 10) guia.c.z -= 1;
    else if (a == 7) guia.formato = (guia.formato + 1) % 4;
    else if (a == 9) guia.tipo = (guia.tipo + 1) % 3;
    else if (a == 6 && NoGuia() < 0 && blocos.size() < 100) {
        guia.dir = d;
        blocos.push_back(guia);
    }
    else if (a == 11) {
        int i = NoGuia();
        if (i >= 0) blocos.erase(blocos.begin() + i);
    }
}

// botao 1 no topo; 2..11 em duas linhas de 5
static Rect Botao(int n) {
    float t = tela->h * 0.12f, passo = t * 1.12f;
    float x = tela->w * 0.5f - passo * 2.5f, y = tela->h * 0.02f;
    if (n == 1) { x += passo * 2; }
    else { x += passo * ((n - 2) % 5); y += passo * (1 + (n - 2) / 5); }
    return {x, y, x + t, y + t};
}

// retangulo em fracoes do botao
static void Parte(const Rect& b, float x1, float y1, float x2, float y2, Cor c) {
    float w = b.dir - b.esq, h = b.baixo - b.cima;
    DrawRect({b.esq + w * x1, b.cima + h * y1, b.esq + w * x2, b.cima + h * y2}, c);
}

static void Icone(int n) {
    Rect b = Botao(n);
    Cor br = {255, 255, 255, 255};
    DrawRect(b, {0, 0, 0, 150});
    for (int i = 0; i < 3 && (n <= 5 || n == 8 || n == 10); i++) {
        float m = 0.1f + i * 0.13f, a = 0.25f + i * 0.14f, z = a + 0.14f;
        if (n == 3 || n == 5) Parte(b, 0.5f - m, a, 0.5f + m, z, br);
        if (n == 8 || n == 10) Parte(b, 0.5f - m, 1 - z, 0.5f + m, 1 - a, br);
        if (n == 2) Parte(b, a, 0.5f - m, z, 0.5f + m, br);
        if (n == 4) Parte(b, 1 - z, 0.5f - m, 1 - a, 0.5f + m, br);
    }
    if (n == 5) Parte(b, 0.2f, 0.1f, 0.8f, 0.18f, br);
    if (n == 10) Parte(b, 0.2f, 0.82f, 0.8f, 0.9f, br);
    if (n == 1) for (int i = 0; i < 3; i++) Parte(b, 0.2f, 0.22f + i * 0.23f, 0.8f, 0.32f + i * 0.23f, br);
    if (n == 6) {
        Cor v = {80, 220, 80, 255};
        Parte(b, 0.4f, 0.15f, 0.6f, 0.85f, v);
        Parte(b, 0.15f, 0.4f, 0.85f, 0.6f, v);
    }
    if (n == 11) Parte(b, 0.15f, 0.4f, 0.85f, 0.6f, {230, 60, 60, 255});
    if (n == 7) {
        if (guia.formato == 0) Parte(b, 0.2f, 0.2f, 0.8f, 0.8f, br);
        if (guia.formato == 1) Parte(b, 0.2f, 0.5f, 0.8f, 0.8f, br);
        if (guia.formato == 2) Parte(b, 0.38f, 0.15f, 0.62f, 0.85f, br);
        if (guia.formato == 3) {
            Parte(b, 0.2f, 0.5f, 0.8f, 0.8f, br);
            Parte(b, 0.5f, 0.2f, 0.8f, 0.5f, br);
        }
    }
    if (n == 9) {
        const Cor t[3] = {{95,159,53,255}, {128,128,128,255}, {162,130,78,255}};
        Parte(b, 0.2f, 0.2f, 0.8f, 0.8f, t[guia.tipo]);
    }
}

DECL_HOOKv(HudDraw) {
    HudDraw();
    if (!FindPlayerPed(-1)) return;
    Icone(1);
    for (int n = 2; menu && n <= 11; n++) Icone(n);
    static bool a1 = false;
    if (menu && !a1) { a1 = true; Log("3 botoes desenhados"); }
}

DECL_HOOKv(Toque, int tipo, int dedo, int x, int y) {
    static int preso = -1;  // dedo que tocou num botao nao chega ao jogo
    if (tipo == 2 && tela->w > 0) {
        for (int n = 1; n <= (menu ? 11 : 1); n++) {
            Rect b = Botao(n);
            if (x >= b.esq && x <= b.dir && y >= b.cima && y <= b.baixo) {
                acao = n;
                preso = dedo;
                return;
            }
        }
    }
    if (dedo == preso) {
        if (tipo == 1) preso = -1;
        return;
    }
    Toque(tipo, dedo, x, y);
}

DECL_HOOKv(WorldProcess) {
    WorldProcess();
    if (!FindPlayerPed(-1)) return;
    int a = acao.exchange(0);
    if (a) Executar(a);
    Colisao();
}

DECL_HOOKv(RenderEffects) {
    RenderEffects();
    if (!FindPlayerPed(-1)) return;
    SetState(1, nullptr);
    SetState(6, (void*)1);
    SetState(8, (void*)1);
    SetState(12, (void*)0);
    SetState(20, (void*)1);
    Caixa cx[2];
    for (auto& b : blocos) {
        int n = Caixas(b, cx);
        for (int i = 0; i < n; i++) Desenhar(cx[i], b.tipo, 255);
    }
    SetState(12, (void*)1);
    if (menu) {  // bloco-guia transparente
        SetState(8, (void*)0);
        int n = Caixas(guia, cx);
        for (int i = 0; i < n; i++) {  // um pouco maior para nao piscar sobre o bloco
            cx[i].mn.x -= 0.02f; cx[i].mn.y -= 0.02f; cx[i].mn.z -= 0.02f;
            cx[i].mx.x += 0.02f; cx[i].mx.y += 0.02f; cx[i].mx.z += 0.02f;
        }
        for (int i = 0; i < n; i++) Desenhar(cx[i], guia.tipo, 120);
        SetState(8, (void*)1);
        static bool a2 = false;
        if (!a2) { a2 = true; Log("4 guia desenhado"); }
    }
    SetState(20, (void*)2);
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
    SET_TO(FindPlayerHeading, aml->GetSym(h, "_Z17FindPlayerHeadingi"));
    SET_TO(DrawRect, aml->GetSym(h, "_ZN9CSprite2d8DrawRectERK5CRectRK5CRGBA"));
    SET_TO(tela, aml->GetSym(h, "RsGlobal"));
    void* hud = (void*)aml->GetSym(h, "_ZN4CHud4DrawEv");
    void* toque = (void*)aml->GetSym(h, "_Z14AND_TouchEventiiii");
    void* grav = (void*)aml->GetSym(h, "_ZN9CPhysical12ApplyGravityEv");
    void* mundo = (void*)aml->GetSym(h, "_ZN6CWorld7ProcessEv");

    if (!FindPlayerPed || !FindPlayerCoors || !Im3DTransform || !Im3DRender ||
        !Im3DEnd || !SetState || !render || !mundo || !DrawRect || !tela || !hud || !toque || !grav) {
        Log("simbolo nao encontrado");
        return;
    }
    HOOK(RenderEffects, render);
    HOOK(WorldProcess, mundo);
    HOOK(HudDraw, hud);
    HOOK(Toque, toque);
    HOOK(Gravidade, grav);
    Log("hook OK");
}

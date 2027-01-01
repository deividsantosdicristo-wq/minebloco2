#include <mod/amlmod.h>
#include <mod/logger.h>
#include <cmath>
#include <cstdint>
#include <cstdio>

MYMOD(net.graumao.gtasa, GrauMao, 0.2, GrauMao)
NEEDGAME(com.rockstargames.gtasa)

#define PASTA "/sdcard/Android/data/com.rockstargames.gtasa/files/"

struct Quat { float x, y, z, w; };
struct Chave { Quat q; float t[3]; };

static void* (*FindPlayerPed)(int);
static char* (*FindPlayerVehicle)(int, bool);
static char* (*FindBone)(void*, unsigned);

// 0 braco dir, 1 antebraco dir, 2 tronco; o resto fica travado na pose sentada
static const int N = 21;
static const unsigned OSSO[N] = {22,23,3, 0,2,4,5,8, 21,24, 31,32,33,34, 41,42,43, 51,52,53, 1};
static Chave pose[N];
static bool temPose[N];
static char* motoAntes = nullptr;
// graus X Y Z de cada osso (ajuste em graumao_v2.txt, sem recompilar)
static float ang[9] = {0, 0, 40,   0, 0, -90,   0, 0, -10};
static float inclinacao = 0.30f;  // quanto a frente precisa subir
static float mistura = 0.0f;

static void Log(const char* t) {
    logger->Info("%s", t);
    FILE* f = std::fopen(PASTA "graumao_log.txt", "a");
    if (f) { std::fprintf(f, "%s\n", t); std::fclose(f); }
}

static void LerAjustes() {
    FILE* f = std::fopen(PASTA "graumao_v2.txt", "r");
    if (!f) {
        f = std::fopen(PASTA "graumao_v2.txt", "w");
        if (!f) return;
        for (int i = 0; i < 9; i++) std::fprintf(f, "%.0f%c", ang[i], i % 3 == 2 ? '\n' : ' ');
        std::fprintf(f, "%.2f\n", inclinacao);
    } else {
        float v[10];
        int n = 0;
        while (n < 10 && std::fscanf(f, "%f", &v[n]) == 1) n++;
        if (n == 10) {
            for (int i = 0; i < 9; i++) ang[i] = v[i];
            inclinacao = v[9];
        }
    }
    std::fclose(f);
}

static Quat Mul(const Quat& a, const Quat& b) {
    return {a.w*b.x + a.x*b.w + a.y*b.z - a.z*b.y,
            a.w*b.y - a.x*b.z + a.y*b.w + a.z*b.x,
            a.w*b.z + a.x*b.y - a.y*b.x + a.z*b.w,
            a.w*b.w - a.x*b.x - a.y*b.y - a.z*b.z};
}

static Quat Euler(const float* g, float m) {
    float k = m * 3.14159265f / 360.0f;  // metade do angulo em radianos
    Quat x = {std::sin(g[0]*k), 0, 0, std::cos(g[0]*k)};
    Quat y = {0, std::sin(g[1]*k), 0, std::cos(g[1]*k)};
    Quat z = {0, 0, std::sin(g[2]*k), std::cos(g[2]*k)};
    return Mul(Mul(x, y), z);
}

DECL_HOOKv(UpdateAnim, void* self) {
    if (self != FindPlayerPed(-1)) { UpdateAnim(self); return; }

    static int quadro = 0;
    if (quadro++ % 120 == 0) LerAjustes();

    char* moto = FindPlayerVehicle(-1, false);
    char* matriz = moto ? *(char**)(moto + 0x18) : nullptr;
    // carros tambem ativam nesta versao de teste
    bool grau = matriz && *(float*)(matriz + 0x18) > inclinacao;
    mistura += ((grau ? 1.0f : 0.0f) - mistura) * 0.12f;

    if (moto != motoAntes) {  // trocou de moto ou desceu
        for (int i = 0; i < N; i++) temPose[i] = false;
        motoAntes = moto;
        mistura = 0.0f;
    }
    bool plana = matriz && std::fabs(*(float*)(matriz + 0x18)) < 0.08f && mistura < 0.01f;

    void* clump = *(void**)((char*)self + 0x20);
    Chave* k[N] = {};
    Chave antes[N];
    if (moto && clump) {
        for (int i = 0; i < N; i++) {
            char* osso = FindBone(clump, OSSO[i]);
            if (!osso) continue;
            Chave* p = *(Chave**)(osso + 0x10);
            if (!p) continue;
            Quat c = p->q;
            float n = c.x*c.x + c.y*c.y + c.z*c.z + c.w*c.w;
            if (!(n > 0.8f && n < 1.2f)) {  // layout errado: nao mexe
                static bool avisou = false;
                if (!avisou) { avisou = true; Log("quaternion invalido"); }
                continue;
            }
            if (plana) { pose[i] = *p; temPose[i] = true; continue; }
            if (mistura <= 0.01f || !temPose[i]) continue;
            k[i] = p;
            antes[i] = *p;
            Quat alvo = pose[i].q;
            if (i < 3) alvo = Mul(alvo, Euler(ang + i * 3, 1.0f));
            float sinal = c.x*alvo.x + c.y*alvo.y + c.z*alvo.z + c.w*alvo.w < 0 ? -1.0f : 1.0f;
            float m = mistura, r = 1.0f - m;
            Quat q = {c.x*r + alvo.x*sinal*m, c.y*r + alvo.y*sinal*m,
                      c.z*r + alvo.z*sinal*m, c.w*r + alvo.w*sinal*m};
            float t = std::sqrt(q.x*q.x + q.y*q.y + q.z*q.z + q.w*q.w);
            p->q = {q.x/t, q.y/t, q.z/t, q.w/t};
            for (int j = 0; j < 3; j++) p->t[j] = p->t[j]*r + pose[i].t[j]*m;
            static bool ok = false;
            if (!ok) { ok = true; Log("pose aplicada"); }
        }
    }
    UpdateAnim(self);
    for (int i = 0; i < N; i++) if (k[i]) *k[i] = antes[i];
}

ON_MOD_LOAD() {
    logger->SetTag("GrauMao");
    Log("mod carregado");
    void* h = aml->GetLibHandle("libGTASA.so");
    if (!h) { Log("libGTASA nao encontrada"); return; }
    SET_TO(FindPlayerPed, aml->GetSym(h, "_Z13FindPlayerPedi"));
    SET_TO(FindPlayerVehicle, aml->GetSym(h, "_Z17FindPlayerVehicleib"));
    SET_TO(FindBone, aml->GetSym(h, "_Z24RpAnimBlendClumpFindBoneP7RpClumpj"));
    void* anim = (void*)aml->GetSym(h, "_ZN7CEntity13UpdateRpHAnimEv");
    if (!FindPlayerPed) Log("falta FindPlayerPed");
    if (!FindPlayerVehicle) Log("falta FindPlayerVehicle");
    if (!FindBone) Log("falta FindBone");
    if (!anim) Log("falta UpdateRpHAnim");
    if (!FindPlayerPed || !FindPlayerVehicle || !FindBone || !anim) return;
    HOOK(UpdateAnim, anim);
    Log("hook OK");
}

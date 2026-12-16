#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspdebug.h>
#include <pspctrl.h>
#include <pspgu.h>
#include <pspgum.h>
#include <math.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

PSP_MODULE_INFO("RoPSP", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

/* Colores en formato ABGR */
#define RGB(r,g,b) (0xff000000u | ((b)<<16) | ((g)<<8) | (r))

static unsigned int __attribute__((aligned(16))) list[262144];
typedef struct { unsigned int color; float x, y, z; } Vertex;
typedef struct { float x, y, z, w, h, d; unsigned int color; } Block; /* x,z centro; y base */


enum { MENU, AVATAR, NOMBRE, LOBBY, OBBY, DESASTRE, TORRES, PIZZA, ESPADAS, FABRICA };

typedef struct { float x, y, z, face; int hp, cool, fase; } Actor;

static const unsigned int colores[8] = {
    RGB(20,100,200), RGB(200,40,40), RGB(40,40,40), RGB(150,60,180),
    RGB(160,190,70), RGB(245,205,50), RGB(240,240,240), RGB(230,120,30) };
static const unsigned int pieles[4] = {
    RGB(245,205,50), RGB(240,195,160), RGB(150,100,70), RGB(170,170,175) };

/* skin: el primer arranque es el noob clasico */
static struct { int camisa, pantalon, piel, gorra; char nombre[13]; } perfil = { 0, 4, 0, 0, "Noob" };

static float px, py, pz, vy, face, camYaw, camPitch = 0.45f, camDist = 9;
static int ground, scene = MENU, wins, sel, letra;
static Actor bot[10];
static float mx[8], my[8], mz[8], maq[4];
static int timer, hp, puntos, swing, paso, horno, torreMia, torre[3], inv, ayuda;
static char msg[64] = "Bienvenido a RoPSP";

static void save(void)
{
    FILE *f = fopen("ropsp.sav", "wb");
    if (f) { fwrite(&perfil, sizeof perfil, 1, f); fclose(f); }
}
static void load(void)
{
    FILE *f = fopen("ropsp.sav", "rb");
    if (!f) return;
    if (fread(&perfil, sizeof perfil, 1, f) != 1) strcpy(perfil.nombre, "Noob");
    fclose(f);
    perfil.camisa &= 7; perfil.pantalon &= 7; perfil.piel &= 3; perfil.gorra &= 1;
    perfil.nombre[12] = 0;
}
static void say(const char *t) { snprintf(msg, sizeof msg, "%s", t); }
typedef struct { float u, v; unsigned int color; float x, y, z; } TVertex;
static unsigned int __attribute__((aligned(16))) tex[32*32];

static void crear_textura(void)   /* studs clasicos */
{
    int i, j;
    for (j = 0; j < 32; j++)
        for (i = 0; i < 32; i++) {
            int dx = i - 16, dy = j - 16, d = dx*dx + dy*dy, c = 232;
            if (d < 90) c = (dx + dy < 0) ? 255 : 215;
            else if (d < 130) c = (dx + dy < 0) ? 250 : 170;
            if (i < 3 && j < 3) c = 255;           /* zona lisa para personajes */
            tex[j*32+i] = RGB(c,c,c);
        }
    sceKernelDcacheWritebackAll();
}

static void caja(float x, float y, float z, float w, float h, float d, unsigned int c, int studs)
{
    /* cada cara: esquina, eje U, eje V (en fracciones del tamano) */
    static const signed char cara[6][9] = {
        {0,0,0, 1,0,0, 0,1,0}, {0,0,1, 1,0,0, 0,1,0}, {0,0,0, 1,0,0, 0,0,1},
        {0,1,0, 1,0,0, 0,0,1}, {0,0,0, 0,0,1, 0,1,0}, {1,0,0, 0,0,1, 0,1,0} };
    static const int luz[6] = {200, 200, 130, 255, 170, 170};
    float o[3] = { x - w/2, y, z - d/2 }, t[3] = { w, h, d };
    int f, a, b, k, e;
    for (f = 0; f < 6; f++) {
        const signed char *q = cara[f];
        float lu = q[3]*w + q[4]*h + q[5]*d, lv = q[6]*w + q[7]*h + q[8]*d;
        int nu = (int)ceilf(lu/4), nv = (int)ceilf(lv/4), s = luz[f], n = 0;
        unsigned int col = RGB((c&255)*s/255, ((c>>8)&255)*s/255, ((c>>16)&255)*s/255);
        TVertex *v;
        if (nu < 1) nu = 1;
        if (nv < 1) nv = 1;
        v = (TVertex*)sceGuGetMemory(nu*nv*6*sizeof(TVertex));
        for (a = 0; a < nu; a++)
            for (b = 0; b < nv; b++)
                for (k = 0; k < 6; k++, n++) {
                    static const char cu[6] = {0,1,0,0,1,1}, cv[6] = {0,0,1,1,0,1};
                    float fu = (float)(a + cu[k])/nu, fv = (float)(b + cv[k])/nv, p[3];
                    for (e = 0; e < 3; e++)
                        p[e] = o[e] + t[e]*(q[e] + q[3+e]*fu + q[6+e]*fv);
                    v[n].u = studs ? fu*lu : 0.03f;
                    v[n].v = studs ? fv*lv : 0.03f;
                    v[n].color = col; v[n].x = p[0]; v[n].y = p[1]; v[n].z = p[2];
                }
        sceGumDrawArray(GU_TRIANGLES, GU_TEXTURE_32BITF | GU_COLOR_8888 |
                        GU_VERTEX_32BITF | GU_TRANSFORM_3D, n, 0, v);
    }
}
static void box(float x, float y, float z, float w, float h, float d, unsigned int c)
{
    caja(x, y, z, w, h, d, c, 0);
}

static void avatar(float x, float y, float z, float a, unsigned int camisa,
                   unsigned int pant, unsigned int piel, int gorra, int sword)
{
    ScePspFVector3 pos = {x, y, z};
    sceGumMatrixMode(GU_MODEL);
    sceGumLoadIdentity();
    sceGumTranslate(&pos);
    sceGumRotateY(a);
    box(-0.25f,0,0, 0.45f,0.9f,0.45f, pant);
    box( 0.25f,0,0, 0.45f,0.9f,0.45f, pant);
    box(0,0.9f,0, 1.0f,0.9f,0.5f, camisa);
    box(-0.72f,0.9f,0, 0.4f,0.9f,0.45f, piel);
    box( 0.72f,0.9f,0, 0.4f,0.9f,0.45f, piel);
    box(0,1.8f,0, 0.6f,0.6f,0.6f, piel);
    box(-0.13f,2.15f,0.31f, 0.08f,0.12f,0.02f, RGB(0,0,0));
    box( 0.13f,2.15f,0.31f, 0.08f,0.12f,0.02f, RGB(0,0,0));
    box(0,1.95f,0.31f, 0.3f,0.06f,0.02f, RGB(0,0,0));
    if (gorra) {
        box(0,2.4f,0, 0.68f,0.2f,0.68f, camisa);
        box(0,2.4f,0.45f, 0.6f,0.06f,0.3f, camisa);
    }
    if (sword == 1) box(0.75f,1.0f,0.4f, 0.12f,1.4f,0.12f, RGB(200,205,215));
    if (sword == 2) box(0.75f,1.1f,0.9f, 0.12f,0.12f,1.6f, RGB(255,255,255));
    sceGumLoadIdentity();
}
static void yo(float x, float y, float z, float a, int sword)
{
    avatar(x, y, z, a, colores[perfil.camisa], colores[perfil.pantalon],
           pieles[perfil.piel], perfil.gorra, sword);
}

static const Block m_lobby[] = {
    {0,-1,0, 36,1,36, RGB(90,170,80)},
    {-12,0,10, 3,4,1, RGB(230,120,30)}, {-6,0,13, 3,4,1, RGB(200,40,40)},
    {0,0,14, 3,4,1, RGB(40,90,210)},    {6,0,13, 3,4,1, RGB(240,220,60)},
    {12,0,10, 3,4,1, RGB(150,150,160)}, {0,0,-14, 3,4,1, RGB(110,50,150)} };
static const char *nombres[6] = { "Obby", "Desastres naturales", "Guerra de torres",
    "Pizzeria", "Sword Fight on the Heights", "Fabrica de monstruos" };
static const Block m_obby[] = {
    {0,-1,0, 6,1,6, RGB(160,160,160)},
    {0,0,6, 3,1,3, RGB(220,50,50)},    {0,1,11, 3,1,3, RGB(230,140,30)},
    {4,2,14, 3,1,3, RGB(240,220,40)},  {9,3,14, 2,1,2, RGB(60,200,60)},
    {12,4,10, 2,1,2, RGB(40,150,230)}, {12,5,5, 2,1,2, RGB(140,70,200)},
    {8,6,2, 4,1,4, RGB(255,215,0)} };
static const Block m_isla[] = { {0,-1,0, 20,1,20, RGB(120,110,100)} };
static const Block m_torres[] = {
    {0,-1,0, 4,1,4, RGB(245,245,245)},
    {0,-1,-9, 4,1,14, RGB(40,110,220)},  {0,-1,9, 4,1,14, RGB(220,50,40)},
    {-9,-1,0, 14,1,4, RGB(245,200,30)},  {9,-1,0, 14,1,4, RGB(60,170,60)},
    {0,-1,-20, 8,1,8, RGB(30,90,200)},   {0,-1,20, 8,1,8, RGB(200,40,35)},
    {-20,-1,0, 8,1,8, RGB(230,180,20)},  {20,-1,0, 8,1,8, RGB(40,140,45)} };
/* orden: amarillo, rojo, verde (rivales) y azul (tu equipo) */
static const float ptor[4][2] = { {-20,0}, {0,20}, {20,0}, {0,-20} };
static const unsigned int ctor[4] = { RGB(245,200,30), RGB(220,50,40), RGB(60,170,60), RGB(40,110,220) };
static const Block m_pizza[] = {
    {0,-1,0, 22,1,18, RGB(200,180,150)},  {0,0,9, 22,5,1, RGB(180,70,60)} };
static const Block m_alturas[] = {
    {0,-1,0, 16,1,16, RGB(130,130,135)}, {0,0,0, 6,1,6, RGB(160,160,165)},
    {0,1,0, 2.5f,1,2.5f, RGB(190,190,195)} };
static const Block m_fabrica[] = { {0,-1,0, 30,1,30, RGB(70,60,90)},
    {-5,0,-3, 3,3,3, RGB(100,80,130)}, {5,0,4, 3,3,3, RGB(100,80,130)} };

/* estaciones de la pizzeria: masa, salsa, queso, horno, cliente */
static const float est[5][2] = { {-8,5}, {-4,5}, {0,5}, {7,5}, {0,-6} };
static const float pmaq[4][2] = { {-11,-11}, {11,-11}, {-11,11}, {11,11} };

static const Block *mapa(int *n)
{
#define M(a) { *n = sizeof(a)/sizeof(a[0]); return a; }
    switch (scene) {
    case LOBBY: M(m_lobby)
    case OBBY: M(m_obby)
    case TORRES: M(m_torres)
    case PIZZA: M(m_pizza)
    case ESPADAS: M(m_alturas)
    case FABRICA: M(m_fabrica)
    default: M(m_isla)
    }
}

static void meteor(int i)
{
    mx[i] = (rand()%18) - 9; mz[i] = (rand()%18) - 9; my[i] = 15 + rand()%25;
}

static void go(int s)
{
    int i;
    scene = s; sel = 0;
    ayuda = s > LOBBY;
    px = py = pz = vy = face = camYaw = 0; camPitch = 0.45f; camDist = 9;
    swing = paso = horno = puntos = inv = 0; timer = 0;
    memset(bot, 0, sizeof bot);
    if (s == LOBBY) say("Entra a un portal");
    if (s == OBBY) say("Llega al bloque dorado");
    if (s == DESASTRE) { say("Sobrevive a los meteoritos"); timer = 30*60;
        for (i = 0; i < 8; i++) meteor(i); }
    if (s == TORRES) { say("Destruye las 3 torres rivales");
        pz = -16; camDist = 13; torreMia = 20;
        for (i = 0; i < 3; i++) torre[i] = 8; }
    if (s == PIZZA) { say("Entrega 5 pizzas. CUADRADO: usar"); timer = 120*60; }
    if (s == ESPADAS) { say("Consigue 10 KOs. CUADRADO: atacar"); pz = -6; hp = 100;
        for (i = 0; i < 4; i++) { bot[i].hp = 3; bot[i].x = -6 + i*4; bot[i].z = 6; } }
    if (s == FABRICA) { say("Arregla 4 maquinas (manten CUADRADO)"); hp = 3;
        for (i = 0; i < 4; i++) maq[i] = 0;
        for (i = 0; i < 3; i++) { bot[i].hp = 1; bot[i].x = -8 + i*8; bot[i].z = i == 1 ? 13 : 8; } }
}

static void fin(int gano, const char *t)
{
    if (gano) wins++;
    go(MENU); say(t);
}

static float dist2(float ax, float az, float bx, float bz)
{
    float dx = ax - bx, dz = az - bz;
    return sqrtf(dx*dx + dz*dz);
}
static void seguir(Actor *a, float x, float z, float v)
{
    float dx = x - a->x, dz = z - a->z, d = sqrtf(dx*dx + dz*dz);
    if (d < 0.05f) return;
    a->x += dx/d*v; a->z += dz/d*v; a->face = atan2f(dx, dz);
}
/* altura del suelo bajo un bot */
static float suelo(float x, float z)
{
    int n, i; float t = 0; const Block *m = mapa(&n);
    for (i = 0; i < n; i++)
        if (fabsf(x-m[i].x) < m[i].w/2 && fabsf(z-m[i].z) < m[i].d/2 && m[i].y+m[i].h > t)
            t = m[i].y + m[i].h;
    return t;
}

static void torres(int golpe)
{
    int i, j, t, pegado = 0;
    timer++;
    if (timer % 200 == 1) {            /* soldado rival: indices 0-5 */
        t = (timer/200) % 3;
        for (i = 0; i < 6; i++) if (!bot[i].hp && torre[t] > 0) {
            bot[i] = (Actor){ ptor[t][0]*0.85f, 0, ptor[t][1]*0.85f, 0, 2, 0, t*4 }; break; }
    }
    if (timer % 300 == 150)            /* aliado: indices 6-9 */
        for (i = 6; i < 10; i++) if (!bot[i].hp) {
            t = rand()%3;
            for (j = 0; j < 3 && torre[t] <= 0; j++) t = (t+1)%3;
            bot[i] = (Actor){ 0, 0, -17, 0, 2, 0, t*4 }; break; }
    for (i = 0; i < 10; i++) {
        int rival = i < 6, peleando = 0, destino;
        Actor *a = &bot[i];
        float tx = 0, tz = 0;
        if (!a->hp) continue;
        if (a->cool) a->cool--;
        for (j = rival ? 6 : 0; j < (rival ? 10 : 6); j++)
            if (bot[j].hp && dist2(a->x, a->z, bot[j].x, bot[j].z) < 1.3f) {
                peleando = 1;
                if (!a->cool) { bot[j].hp--; a->cool = 60; }
                break;
            }
        if (rival && golpe && dist2(px, pz, a->x, a->z) < 2.2f) a->hp = 0;
        if (!a->hp || peleando) continue;
        destino = rival ? 3 : a->fase/4;
        if (a->fase % 4) { tx = ptor[destino][0]; tz = ptor[destino][1]; }
        else if (dist2(a->x, a->z, 0, 0) < 0.5f) a->fase++;   /* cruzo el centro */
        seguir(a, tx, tz, 0.04f);
        if ((a->fase % 4) && dist2(a->x, a->z, tx, tz) < 3) {
            if (rival) torreMia--; else torre[destino]--;
            a->hp = 0;
        }
    }
    for (t = 0; t < 3; t++)
        if (golpe && !pegado && torre[t] > 0 && dist2(px, pz, ptor[t][0], ptor[t][1]) < 3.8f) {
            torre[t]--; pegado = 1; say("Golpeaste la torre!"); }
    for (t = 0; t < 4; t++) {          /* la columna central es solida */
        float d = dist2(px, pz, ptor[t][0], ptor[t][1]);
        if (d < 2.2f && d > 0.01f) {
            px = ptor[t][0] + (px - ptor[t][0])*2.2f/d;
            pz = ptor[t][1] + (pz - ptor[t][1])*2.2f/d; }
    }
    if (torre[0] <= 0 && torre[1] <= 0 && torre[2] <= 0) fin(1, "Victoria! Ganaste la guerra");
    else if (torreMia <= 0) fin(0, "Cayo tu torre");
}

static void pizzeria(int usar)
{
    int i;
    if (horno > 1) horno--;
    if (usar)
        for (i = 0; i < 5; i++) {
            if (dist2(px, pz, est[i][0], est[i][1]) > 2) continue;
            if (i < 3 && paso == i) { paso++; say(i == 2 ? "Al horno (gris)" : "Siguiente ingrediente"); }
            else if (i == 3 && paso == 3 && !horno) { horno = 180; say("Horneando..."); }
            else if (i == 3 && horno == 1) { paso = 4; horno = 0; say("Lleva la pizza al cliente"); }
            else if (i == 4 && paso == 4) { paso = 0; puntos++; say("Pizza entregada!"); }
        }
    if (puntos >= 5) fin(1, "Gran turno en la pizzeria!");
    else if (--timer <= 0) fin(0, "Se acabo el turno");
}

static void espadas(int golpe)
{
    int i;
    for (i = 0; i < 4; i++) {
        Actor *a = &bot[i];
        float d = dist2(px, pz, a->x, a->z);
        if (a->cool) a->cool--;
        if (golpe && d < 2.3f && fabsf(a->y - py) < 1.5f) {
            a->hp--;
            if (a->hp <= 0) {
                puntos++; a->hp = 3; a->cool = 90;
                a->x = (float)(rand()%14 - 7); a->z = (rand()%2) ? 7 : -7;
                continue;
            }
        }
        if (d > 1.4f) seguir(a, px, pz, 0.045f);
        else if (!a->cool && fabsf(a->y - py) < 1.5f) { hp -= 8; a->cool = 60; }
        a->y = suelo(a->x, a->z);
    }
    if (puntos >= 10) fin(1, "Campeon de las alturas!");
    else if (hp <= 0) fin(0, "Te derrotaron");
}

static void fabrica(int usando)
{
    int i, listas = 0;
    timer++;
    if (inv) inv--;
    for (i = 0; i < 4; i++) {
        if (usando && maq[i] < 1 && dist2(px, pz, pmaq[i][0], pmaq[i][1]) < 2.2f) maq[i] += 1.0f/240;
        if (maq[i] >= 1) listas++;
    }
    for (i = 0; i < 3; i++) {
        Actor *a = &bot[i];
        if (dist2(px, pz, a->x, a->z) < 9) seguir(a, px, pz, 0.06f + listas*0.008f);
        else seguir(a, pmaq[(timer/300 + i)%4][0], pmaq[(timer/300 + i)%4][1], 0.04f);
        if (!inv && dist2(px, pz, a->x, a->z) < 1.1f && py < 2) { hp--; inv = 120; say("Te atraparon!"); }
    }
    if (listas == 4) {
        say("Corre al ascensor (centro)");
        if (dist2(px, pz, 0, 0) < 1.5f) fin(1, "Escapaste de la fabrica!");
    }
    if (hp <= 0) fin(0, "Los monstruos ganaron");
}

static const char abc[] = " ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_";

static void menus(unsigned int p)
{
    int up = (p & PSP_CTRL_UP) != 0, dn = (p & PSP_CTRL_DOWN) != 0;
    int iz = (p & PSP_CTRL_LEFT) != 0, de = (p & PSP_CTRL_RIGHT) != 0;
    int ok = (p & PSP_CTRL_CROSS) != 0, atras = (p & PSP_CTRL_CIRCLE) != 0;
    face += 0.02f;
    if (scene == MENU) {
        if (up) sel = (sel + 7) % 8;
        if (dn) sel = (sel + 1) % 8;
        if (ok) {
            if (sel < 6) go(OBBY + sel);
            else if (sel == 6) go(LOBBY);
            else go(AVATAR);
        }
    } else if (scene == AVATAR) {
        int d = (de || ok) ? 1 : iz ? -1 : 0;
        if (up) sel = (sel + 6) % 7;
        if (dn) sel = (sel + 1) % 7;
        if (sel == 0) perfil.camisa = (perfil.camisa + d + 8) % 8;
        if (sel == 1) perfil.pantalon = (perfil.pantalon + d + 8) % 8;
        if (sel == 2) perfil.piel = (perfil.piel + d + 4) % 4;
        if (sel == 3 && d) perfil.gorra ^= 1;
        if (sel == 4 && ok) { scene = NOMBRE; letra = 0; return; }
        if (sel == 5 && ok) { perfil.camisa = 0; perfil.pantalon = 4; perfil.piel = 0; perfil.gorra = 0; }
        if (atras || (sel == 6 && ok)) { save(); go(MENU); }
    } else {
        int len = strlen(perfil.nombre), n = strlen(abc), k;
        const char *q;
        if (letra >= len && len < 12) { perfil.nombre[len] = ' '; perfil.nombre[len+1] = 0; }
        q = strchr(abc, perfil.nombre[letra]);
        k = q ? (int)(q - abc) : 0;
        if (up) k = (k + 1) % n;
        if (dn) k = (k + n - 1) % n;
        perfil.nombre[letra] = abc[k];
        if (de && letra < 11) letra++;
        if (iz && letra > 0) letra--;
        if (ok || atras) {
            len = strlen(perfil.nombre);
            while (len && perfil.nombre[len-1] == ' ') perfil.nombre[--len] = 0;
            if (!len) strcpy(perfil.nombre, "Noob");
            save(); scene = AVATAR; sel = 4;
        }
    }
}

static void update(SceCtrlData *pad, unsigned int pressed)
{
    float f = 0, r = 0, ax = (pad->Lx - 128)/128.0f, ay = (pad->Ly - 128)/128.0f, oldY;
    int i, n, golpe = 0;
    unsigned int b = pad->Buttons;
    const Block *map;

    if (scene < LOBBY) { menus(pressed); return; }
    if (pressed & PSP_CTRL_START) { go(MENU); say("Elige un juego"); return; }
    if (ayuda) { if (pressed & PSP_CTRL_CROSS) ayuda = 0; return; }

    /* camara: cruceta o L/R para girar, arriba/abajo inclina, TRIANGULO zoom */
    if (b & (PSP_CTRL_LTRIGGER | PSP_CTRL_LEFT)) camYaw += 0.05f;
    if (b & (PSP_CTRL_RTRIGGER | PSP_CTRL_RIGHT)) camYaw -= 0.05f;
    if ((b & PSP_CTRL_UP) && camPitch < 1.3f) camPitch += 0.03f;
    if ((b & PSP_CTRL_DOWN) && camPitch > 0.05f) camPitch -= 0.03f;
    if (pressed & PSP_CTRL_TRIANGLE) camDist = camDist >= 17 ? 5 : camDist + 4;

    if (swing) swing--;
    if ((pressed & PSP_CTRL_SQUARE) && !swing) { swing = 20; golpe = 1; }

    if (fabsf(ax) > 0.25f) r = ax;
    if (fabsf(ay) > 0.25f) f = -ay;
    if (f != 0 || r != 0) {
        float dx = sinf(camYaw)*f - cosf(camYaw)*r;
        float dz = cosf(camYaw)*f + sinf(camYaw)*r;
        px += dx * 0.13f; pz += dz * 0.13f;
        face = atan2f(dx, dz);
    }
    if ((pressed & PSP_CTRL_CROSS) && ground) vy = 0.28f;
    vy -= 0.012f;
    oldY = py;
    py += vy;

    ground = 0;
    map = mapa(&n);
    for (i = 0; i < n; i++) {
        const Block *k = &map[i];
        float top = k->y + k->h;
        /* los bloques bajos se suben caminando */
        if (fabsf(px - k->x) < k->w/2 + 0.3f && fabsf(pz - k->z) < k->d/2 + 0.3f
            && vy <= 0 && py <= top && (oldY >= top - 0.01f || (scene == ESPADAS && top - oldY <= 1.05f))) {
            py = top; vy = 0; ground = 1;
        }
    }

    if (py < -10) {
        if (scene == ESPADAS) { hp -= 25; px = pz = vy = 0; py = 4; }
        else if (scene == OBBY || scene == LOBBY) { px = py = pz = vy = 0; say("Te caiste"); }
        else if (scene == TORRES) { px = vy = 0; pz = -16; py = 2; say("Te caiste al vacio"); }
        else { px = py = pz = vy = 0; }
    }

    switch (scene) {
    case LOBBY:
        for (i = 0; i < 6; i++) {
            const Block *k = &m_lobby[i+1];
            float d = dist2(px, pz, k->x, k->z);
            if (d < 4) say(nombres[i]);
            if (d < 1.3f && py < 3) { go(OBBY + i); return; }
        }
        break;
    case OBBY:
        if (ground && py > 6.9f) fin(1, "Ganaste el obby!");
        break;
    case DESASTRE:
        for (i = 0; i < 8; i++) {
            my[i] -= 0.25f;
            if (fabsf(px-mx[i]) < 1 && fabsf(pz-mz[i]) < 1 && my[i] < py+2.4f && my[i]+1.2f > py) {
                fin(0, "Te aplasto un meteorito"); return;
            }
            if (my[i] < 0) meteor(i);
        }
        if (--timer <= 0) fin(1, "Sobreviviste!");
        break;
    case TORRES: torres(golpe); break;
    case PIZZA: pizzeria(golpe); break;
    case ESPADAS: espadas(golpe); break;
    case FABRICA: fabrica((b & PSP_CTRL_SQUARE) != 0); break;
    }
}

/* rectangulo 2D para los menus */
static void rect(int x, int y, int w, int h, unsigned int c)
{
    Vertex *v = (Vertex*)sceGuGetMemory(2 * sizeof(Vertex));
    v[0].color = c; v[0].x = x; v[0].y = y; v[0].z = 0;
    v[1].color = c; v[1].x = x+w; v[1].y = y+h; v[1].z = 0;
    sceGuDisable(GU_DEPTH_TEST);
    sceGuDisable(GU_TEXTURE_2D);
    sceGuDrawArray(GU_SPRITES, GU_COLOR_8888|GU_VERTEX_32BITF|GU_TRANSFORM_2D, 2, 0, v);
    sceGuEnable(GU_DEPTH_TEST);
    sceGuEnable(GU_TEXTURE_2D);
}

static void camara(float x, float y, float z, float yaw, float pitch, float d)
{
    ScePspFVector3 eye = { x - sinf(yaw)*cosf(pitch)*d, y + sinf(pitch)*d + 1.5f,
                           z - cosf(yaw)*cosf(pitch)*d };
    ScePspFVector3 at = { x, y + 1.5f, z }, up = { 0, 1, 0 };
    sceGumMatrixMode(GU_PROJECTION);
    sceGumLoadIdentity();
    sceGumPerspective(60.0f, 16.0f/9.0f, 0.5f, 200.0f);
    sceGumMatrixMode(GU_VIEW);
    sceGumLoadIdentity();
    sceGumLookAt(&eye, &at, &up);
    sceGumMatrixMode(GU_MODEL);
    sceGumLoadIdentity();
}

static void draw(void)
{
    int i, n;
    const Block *map;

    sceGuClearColor(scene < LOBBY ? RGB(225,230,240) : scene == FABRICA ? RGB(30,20,45) : RGB(130,190,240));
    sceGuClearDepth(0);
    sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);

    if (scene < LOBBY) {
        rect(0, 0, 480, 34, RGB(0,85,170));          /* barra azul clasica */
        rect(0, 34, 480, 4, RGB(200,30,30));
        rect(16, 48, 272, 204, RGB(255,255,255));    /* panel */
        rect(300, 48, 164, 204, RGB(190,215,245));   /* vista del personaje */
        if (scene != NOMBRE) rect(20, (7 + sel*3)*8 - 6, 264, 20, RGB(255,220,120));
        camara(1.9f, 0, 0, 0, 0.1f, 5.5f);
        yo(-1.4f, 0, 0, face + 3.14159f, 0);
        return;
    }

    camara(px, py, pz, camYaw, camPitch, camDist);
    map = mapa(&n);
    for (i = 0; i < n; i++)
        caja(map[i].x, map[i].y, map[i].z, map[i].w, map[i].h, map[i].d, map[i].color, 1);

    if (scene == DESASTRE)
        for (i = 0; i < 8; i++) {
            box(mx[i], my[i], mz[i], 1.2f,1.2f,1.2f, RGB(90,40,30));
            box(mx[i], 0.02f, mz[i], 1.2f,0.02f,1.2f, RGB(40,40,40));
        }
    if (scene == TORRES) {
        for (i = 0; i < 4; i++) {
            float x = ptor[i][0], z = ptor[i][1];
            unsigned int c = ctor[i];
            int k;
            caja(x, -13, z, 5,12,5, c, 1);                 /* base hacia abajo */
            if (i < 3 && torre[i] <= 0) { caja(x,0,z, 3,1,3, RGB(80,80,80), 1); continue; }
            caja(x, 0, z, 3,6,3, c, 1);
            caja(x, 6, z, 4.5f,0.8f,4.5f, c, 1);
            for (k = 0; k < 4; k++)                        /* almenas */
                box(x + ((k&1) ? 1.8f : -1.8f), 6.8f, z + ((k&2) ? 1.8f : -1.8f), 0.8f,1,0.8f, c);
            box(x, 6.8f, z, 1.6f,2,1.6f, c);
            box(x, 8.8f, z, 0.2f,3,0.2f, RGB(60,60,60));
        }
        for (i = 0; i < 10; i++) if (bot[i].hp)
            avatar(bot[i].x, 0, bot[i].z, bot[i].face, ctor[i < 6 ? bot[i].fase/4 : 3],
                   RGB(60,60,60), pieles[0], 1, 1);
    }
    if (scene == PIZZA) {
        static const unsigned int c[4] = { RGB(240,220,170), RGB(210,40,30),
                                           RGB(250,210,40), RGB(110,110,120) };
        for (i = 0; i < 4; i++) box(est[i][0], 0, est[i][1], 2,1.2f,1.5f, c[i]);
        if (horno == 1) box(est[3][0], 2, est[3][1], 0.5f,0.5f,0.5f, RGB(40,220,40));
        avatar(0,0,-7.5f, 0, RGB(240,240,240), RGB(60,60,60), pieles[1], 0, 0);
        if (paso) {   /* la pizza sobre la cabeza */
            box(px, py+2.8f, pz, 1.2f,0.15f,1.2f, RGB(230,180,100));
            if (paso > 1) box(px, py+2.95f, pz, 0.9f,0.05f,0.9f, c[1]);
            if (paso > 2) box(px, py+3.0f, pz, 0.6f,0.05f,0.6f, c[2]);
        }
    }
    if (scene == ESPADAS)
        for (i = 0; i < 4; i++)
            avatar(bot[i].x, bot[i].y, bot[i].z, bot[i].face, colores[(i+1)%4], colores[2],
                   pieles[i%4], 0, bot[i].cool > 45 ? 2 : 1);
    if (scene == FABRICA) {
        for (i = 0; i < 4; i++) {
            box(pmaq[i][0], 0, pmaq[i][1], 2,2,2, maq[i] >= 1 ? RGB(60,200,80) : RGB(180,140,60));
            box(pmaq[i][0], 2.4f, pmaq[i][1], 2.0f*(maq[i] > 1 ? 1 : maq[i]) + 0.05f, 0.25f, 0.25f, RGB(255,255,255));
        }
        box(0, 0.02f, 0, 2.5f,0.05f,2.5f, RGB(255,215,0));
        for (i = 0; i < 3; i++) {   /* monstruos originales de un ojo */
            box(bot[i].x, 0, bot[i].z, 1.2f,2.2f,1.2f, RGB(35,15,50));
            box(bot[i].x, 2.2f, bot[i].z, 0.2f,0.7f,0.2f, RGB(35,15,50));
            box(bot[i].x + sinf(bot[i].face)*0.62f, 1.3f, bot[i].z + cosf(bot[i].face)*0.62f,
                0.45f,0.45f,0.1f, RGB(255,240,240));
        }
    }
    if (!(inv & 8))
        yo(px, py, pz, face, (scene == ESPADAS || scene == TORRES) ? (swing > 8 ? 2 : 1) : 0);
    if (ayuda) { rect(80, 50, 320, 150, RGB(255,255,255)); rect(80, 50, 320, 8, RGB(0,85,170)); }
}

static void text(int x, int y, unsigned int c, const char *t)
{
    pspDebugScreenSetTextColor(c);
    pspDebugScreenSetXY(x, y);
    pspDebugScreenPrintf("%s", t);
}

/* escribe un cartel sobre un punto del mundo */
static void cartel(float x, float y, float z, const char *t)
{
    float fx = sinf(camYaw)*cosf(camPitch), fy = -sinf(camPitch), fz = cosf(camYaw)*cosf(camPitch);
    float dx = x - (px - fx*camDist), dy = y - (py + 1.5f - fy*camDist), dz = z - (pz - fz*camDist);
    float rx = -cosf(camYaw), rz = sinf(camYaw);
    float ux = -rz*fy, uy = rz*fx - rx*fz, uz = rx*fy;
    float prof = dx*fx + dy*fy + dz*fz;
    int col, fila, n = strlen(t);
    if (prof < 1) return;
    col = (int)((240 + (dx*rx + dz*rz)*235.6f/prof)/8) - n/2;
    fila = (int)((136 - (dx*ux + dy*uy + dz*uz)*235.6f/prof)/8);
    if (col >= 0 && col + n < 59 && fila > 3 && fila < 31) text(col, fila, RGB(255,255,255), t);
}

static const char *guia[6][4] = {
  { "OBBY", "Salta de bloque en bloque con X.", "Llega al bloque dorado.", "Si caes, vuelves al inicio." },
  { "DESASTRES NATURALES", "Caen meteoritos. Las sombras", "avisan donde van a caer.", "Sobrevive 30 segundos." },
  { "GUERRA DE TORRES", "Eres el equipo AZUL. Cruza los", "puentes y golpea (CUADRADO) las", "otras 3 torres. Cuida la tuya." },
  { "PIZZERIA", "CUADRADO en cada puesto: Masa,", "Salsa, Queso, Horno (espera),", "Horno otra vez y Cliente. x5" },
  { "SWORD FIGHT ON THE HEIGHTS", "Ataca con CUADRADO. Sube a las", "plataformas. Consigue 10 KOs.", "No te quedes sin vida." },
  { "FABRICA DE MONSTRUOS", "Manten CUADRADO junto a las 4", "maquinas. Huye de los monstruos", "y vuelve al centro dorado." } };

static void hud(void)
{
    char t[64];
    unsigned int blanco = RGB(255,255,255), negro = RGB(0,0,0);
    int i;
    if (scene < LOBBY) {
        text(2, 1, blanco, "RoPSP");
        text(12, 1, blanco, scene == MENU ? "Juegos" : "Mi personaje");
        snprintf(t, sizeof t, "%s  Victorias: %d", perfil.nombre, wins);
        text(32, 2, blanco, t);
        if (scene == MENU) {
            for (i = 0; i < 6; i++) text(4, 7 + i*3, negro, nombres[i]);
            text(4, 25, negro, "Lobby 3D");
            text(4, 28, negro, "Mi personaje (skin)");
            text(2, 32, negro, msg);
        } else if (scene == AVATAR) {
            static const char *op[7] = { "Camiseta  < >", "Pantalon  < >", "Piel  < >",
                "Gorra  < >", "Cambiar nombre", "Noob clasico", "Guardar y volver" };
            for (i = 0; i < 7; i++) text(4, 7 + i*3, negro, op[i]);
            text(2, 32, negro, "X: elegir   O: volver");
        } else {
            text(4, 8, negro, "Tu nombre:");
            text(6, 12, negro, perfil.nombre);
            text(6 + letra, 13, RGB(200,30,30), "^");
            text(4, 18, negro, "Arriba/abajo: letra");
            text(4, 20, negro, "Izq/der: mover");
            text(4, 22, negro, "X: listo");
        }
        return;
    }
    if (ayuda) {
        for (i = 0; i < 4; i++) text(12, 8 + i*3, negro, guia[scene - OBBY][i]);
        text(12, 21, negro, "Stick: moverte  X: saltar");
        text(12, 23, RGB(170,0,0), "Pulsa X para jugar");
        return;
    }
    cartel(px, py + 3.4f, pz, perfil.nombre);
    if (scene == LOBBY)
        for (i = 0; i < 6; i++) cartel(m_lobby[i+1].x, 5, m_lobby[i+1].z, nombres[i]);
    if (scene == TORRES) {
        static const char *eq[4] = { "Amarillo", "Rojo", "Verde", "Tu torre" };
        for (i = 0; i < 4; i++) {
            snprintf(t, sizeof t, "%s %d", eq[i], i < 3 ? (torre[i] > 0 ? torre[i] : 0) : torreMia);
            cartel(ptor[i][0], 12.5f, ptor[i][1], t);
        }
    }
    if (scene == PIZZA) {
        static const char *e[5] = { "Masa", "Salsa", "Queso", "Horno", "Cliente" };
        for (i = 0; i < 5; i++) cartel(est[i][0], i == 4 ? 3.2f : 2, est[i][1], e[i]);
    }
    if (scene == FABRICA)
        for (i = 0; i < 4; i++) cartel(pmaq[i][0], 3.5f, pmaq[i][1], maq[i] >= 1 ? "Lista" : "Maquina");
    snprintf(t, sizeof t, "%s", msg);
    text(1, 1, blanco, t);
    t[0] = 0;
    if (scene == DESASTRE) snprintf(t, sizeof t, "Tiempo: %d", timer/60);
    if (scene == TORRES) snprintf(t, sizeof t, "Tu torre: %d", torreMia);
    if (scene == PIZZA) snprintf(t, sizeof t, "Pizzas: %d/5  Tiempo: %d", puntos, timer/60);
    if (scene == ESPADAS) snprintf(t, sizeof t, "Vida: %d  KOs: %d/10", hp, puntos);
    if (scene == FABRICA) snprintf(t, sizeof t, "Vidas: %d", hp);
    text(1, 2, blanco, t);
    text(1, 32, blanco, "Cruceta/L/R: camara  TRIANGULO: zoom  START: menu");
}

static int exit_cb(int a, int b, void *c) { sceKernelExitGame(); return 0; }
static int cb_thread(SceSize args, void *argp)
{
    int id = sceKernelCreateCallback("exit", exit_cb, NULL);
    sceKernelRegisterExitCallback(id);
    sceKernelSleepThreadCB();
    return 0;
}

int main(void)
{
    SceCtrlData pad;
    unsigned int old = 0;
    void *fb = (void*)0;
    int th = sceKernelCreateThread("cb", cb_thread, 0x11, 0xFA0, 0, 0);
    if (th >= 0) sceKernelStartThread(th, 0, 0);

    pspDebugScreenInitEx(NULL, PSP_DISPLAY_PIXEL_FORMAT_8888, 0);
    pspDebugScreenEnableBackColor(0);
    load();
    sceCtrlSetSamplingCycle(0);
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);

    sceGuInit();
    sceGuStart(GU_DIRECT, list);
    sceGuDrawBuffer(GU_PSM_8888, (void*)0, 512);
    sceGuDispBuffer(480, 272, (void*)0x88000, 512);
    sceGuDepthBuffer((void*)0x110000, 512);
    sceGuOffset(2048 - 240, 2048 - 136);
    sceGuViewport(2048, 2048, 480, 272);
    sceGuDepthRange(65535, 0);
    sceGuScissor(0, 0, 480, 272);
    sceGuEnable(GU_SCISSOR_TEST);
    sceGuEnable(GU_DEPTH_TEST);
    sceGuDepthFunc(GU_GEQUAL);
    sceGuEnable(GU_CLIP_PLANES);
    sceGuShadeModel(GU_SMOOTH);
    crear_textura();
    sceGuEnable(GU_TEXTURE_2D);
    sceGuTexMode(GU_PSM_8888, 0, 0, 0);
    sceGuTexImage(0, 32, 32, 32, tex);
    sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGB);
    sceGuTexFilter(GU_LINEAR, GU_LINEAR);
    sceGuTexWrap(GU_REPEAT, GU_REPEAT);
    sceGuFinish();
    sceGuSync(0, 0);
    sceDisplayWaitVblankStart();
    sceGuDisplay(GU_TRUE);

    for (;;) {
        sceCtrlReadBufferPositive(&pad, 1);
        update(&pad, pad.Buttons & ~old);
        old = pad.Buttons;

        sceGuStart(GU_DIRECT, list);
        draw();
        sceGuFinish();
        sceGuSync(0, 0);

        pspDebugScreenSetOffset((int)fb);
        hud();

        sceDisplayWaitVblankStart();
        fb = sceGuSwapBuffers();
    }
    return 0;
}

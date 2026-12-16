#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspdebug.h>
#include <pspctrl.h>
#include <pspgu.h>
#include <pspgum.h>
#include <math.h>
#include <stdlib.h>

PSP_MODULE_INFO("RoPSP", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

/* Colores en formato ABGR */
#define RGB(r,g,b) (0xff000000u | ((b)<<16) | ((g)<<8) | (r))

static unsigned int __attribute__((aligned(16))) list[262144];
typedef struct { unsigned int color; float x, y, z; } Vertex;
typedef struct { float x, y, z, w, h, d; unsigned int color; } Block; /* x,z centro; y base */

enum { LOBBY, OBBY, DESASTRE };

static Block lobby[] = {
    {0,-1,0, 30,1,30, RGB(90,170,80)},
    {-10,0,10, 3,4,1, RGB(230,120,30)},   /* portal obby */
    { 10,0,10, 3,4,1, RGB(200,40,40)},    /* portal desastres */
};
static Block obby[] = {
    {0,-1,0, 6,1,6, RGB(160,160,160)},
    {0,0,6, 3,1,3, RGB(220,50,50)},     {0,1,11, 3,1,3, RGB(230,140,30)},
    {4,2,14, 3,1,3, RGB(240,220,40)},   {9,3,14, 2,1,2, RGB(60,200,60)},
    {12,4,10, 2,1,2, RGB(40,150,230)},  {12,5,5, 2,1,2, RGB(140,70,200)},
    {8,6,2, 4,1,4, RGB(255,215,0)},     /* meta */
};
static Block island[] = { {0,-1,0, 20,1,20, RGB(120,110,100)} };

static float px, py, pz, vy, face, camYaw;
static int ground, scene = LOBBY, shirt = 0, wins = 0;
static float mx[8], my[8], mz[8];
static int timeLeft;
static const char *msg = "Entra a un portal";

static void box(float x, float y, float z, float w, float h, float d, unsigned int c)
{
    static const unsigned char idx[36] = {
        0,1,2, 2,1,3,  4,6,5, 5,6,7,  0,4,1, 1,4,5,
        2,3,6, 6,3,7,  0,2,4, 4,2,6,  1,5,3, 3,5,7 };
    static const int shade[6] = {200, 200, 130, 255, 170, 170}; /* luz falsa por cara */
    Vertex *v = (Vertex*)sceGuGetMemory(36 * sizeof(Vertex));
    int i;
    for (i = 0; i < 36; i++) {
        int k = idx[i], s = shade[i/6];
        unsigned int r = (c & 255)*s/255, g = ((c>>8)&255)*s/255, b = ((c>>16)&255)*s/255;
        v[i].color = RGB(r,g,b);
        v[i].x = x + ((k&1) ? w/2 : -w/2);
        v[i].y = y + ((k&2) ? h : 0);
        v[i].z = z + ((k&4) ? d/2 : -d/2);
    }
    sceGumDrawArray(GU_TRIANGLES,
        GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D, 36, 0, v);
}

static void noob(void)
{
    static const unsigned int shirts[4] = {
        RGB(20,100,200), RGB(200,40,40), RGB(40,40,40), RGB(150,60,180) };
    ScePspFVector3 pos = {px, py, pz};
    sceGumMatrixMode(GU_MODEL);
    sceGumLoadIdentity();
    sceGumTranslate(&pos);
    sceGumRotateY(face);
    box(-0.25f,0,0, 0.45f,0.9f,0.45f, RGB(160,190,70));   /* piernas */
    box( 0.25f,0,0, 0.45f,0.9f,0.45f, RGB(160,190,70));
    box(0,0.9f,0, 1.0f,0.9f,0.5f, shirts[shirt]);          /* torso */
    box(-0.72f,0.9f,0, 0.4f,0.9f,0.45f, RGB(245,205,50));  /* brazos */
    box( 0.72f,0.9f,0, 0.4f,0.9f,0.45f, RGB(245,205,50));
    box(0,1.8f,0, 0.6f,0.6f,0.6f, RGB(245,205,50));        /* cabeza */
    box(-0.13f,2.15f,0.31f, 0.08f,0.12f,0.02f, RGB(0,0,0));/* cara */
    box( 0.13f,2.15f,0.31f, 0.08f,0.12f,0.02f, RGB(0,0,0));
    box(0,1.95f,0.31f, 0.3f,0.06f,0.02f, RGB(0,0,0));
    sceGumLoadIdentity();
}

static void meteor(int i)
{
    mx[i] = (rand()%18) - 9;
    mz[i] = (rand()%18) - 9;
    my[i] = 15 + rand()%25;
}

static void go(int s)
{
    int i;
    scene = s;
    px = 0; py = 0; pz = 0; vy = 0; face = 0; camYaw = 0;
    if (s == OBBY) msg = "Llega al bloque dorado";
    if (s == DESASTRE) {
        msg = "Sobrevive a los meteoritos";
        timeLeft = 30 * 60;
        for (i = 0; i < 8; i++) meteor(i);
    }
}

static void update(SceCtrlData *pad, unsigned int pressed)
{
    float f = 0, r = 0, ax = (pad->Lx - 128)/128.0f, ay = (pad->Ly - 128)/128.0f;
    float oldY = py;
    Block *map = scene == LOBBY ? lobby : scene == OBBY ? obby : island;
    int n = scene == LOBBY ? 3 : scene == OBBY ? 8 : 1, i;

    if (fabsf(ax) > 0.25f) r = ax;
    if (fabsf(ay) > 0.25f) f = -ay;
    if (pad->Buttons & PSP_CTRL_UP) f = 1;
    if (pad->Buttons & PSP_CTRL_DOWN) f = -1;
    if (pad->Buttons & PSP_CTRL_LEFT) r = -1;
    if (pad->Buttons & PSP_CTRL_RIGHT) r = 1;
    if (pad->Buttons & PSP_CTRL_LTRIGGER) camYaw += 0.04f;
    if (pad->Buttons & PSP_CTRL_RTRIGGER) camYaw -= 0.04f;
    if (pressed & PSP_CTRL_SELECT) shirt = (shirt + 1) % 4;
    if (pressed & PSP_CTRL_START) { go(LOBBY); msg = "Entra a un portal"; return; }

    if (f != 0 || r != 0) {
        float dx = sinf(camYaw)*f - cosf(camYaw)*r;
        float dz = cosf(camYaw)*f + sinf(camYaw)*r;
        px += dx * 0.13f; pz += dz * 0.13f;
        face = atan2f(dx, dz);
    }
    if ((pressed & PSP_CTRL_CROSS) && ground) vy = 0.28f;
    vy -= 0.012f;
    py += vy;

    ground = 0;
    for (i = 0; i < n; i++) {
        Block *b = &map[i];
        float top = b->y + b->h;
        if (fabsf(px - b->x) < b->w/2 + 0.3f && fabsf(pz - b->z) < b->d/2 + 0.3f
            && vy <= 0 && oldY >= top - 0.01f && py <= top) {
            py = top; vy = 0; ground = 1;
        }
    }

    if (scene == LOBBY) {
        if (fabsf(pz - 10) < 1 && py < 3) {
            if (fabsf(px + 10) < 1.5f) go(OBBY);
            else if (fabsf(px - 10) < 1.5f) go(DESASTRE);
        }
    }
    if (scene == OBBY && ground && py > 6.9f) {
        wins++; go(LOBBY); msg = "Ganaste el obby!";
    }
    if (scene == DESASTRE) {
        for (i = 0; i < 8; i++) {
            my[i] -= 0.25f;
            if (fabsf(px-mx[i]) < 1 && fabsf(pz-mz[i]) < 1 && my[i] < py+2.4f && my[i]+1.2f > py) {
                go(LOBBY); msg = "Te aplasto un meteorito"; return;
            }
            if (my[i] < 0) meteor(i);
        }
        if (--timeLeft <= 0) { wins++; go(LOBBY); msg = "Sobreviviste!"; }
    }
    if (py < -10) {
        int s = scene;
        go(s);
        if (s == LOBBY) msg = "Te caiste";
    }
}

static void draw(void)
{
    Block *map = scene == LOBBY ? lobby : scene == OBBY ? obby : island;
    int n = scene == LOBBY ? 3 : scene == OBBY ? 8 : 1, i;
    ScePspFVector3 eye = { px - sinf(camYaw)*8, py + 5, pz - cosf(camYaw)*8 };
    ScePspFVector3 at = { px, py + 1.5f, pz }, up = { 0, 1, 0 };

    sceGuClearColor(RGB(130,190,240));
    sceGuClearDepth(0);
    sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);

    sceGumMatrixMode(GU_PROJECTION);
    sceGumLoadIdentity();
    sceGumPerspective(60.0f, 16.0f/9.0f, 0.5f, 200.0f);
    sceGumMatrixMode(GU_VIEW);
    sceGumLoadIdentity();
    sceGumLookAt(&eye, &at, &up);
    sceGumMatrixMode(GU_MODEL);
    sceGumLoadIdentity();

    for (i = 0; i < n; i++)
        box(map[i].x, map[i].y, map[i].z, map[i].w, map[i].h, map[i].d, map[i].color);
    if (scene == DESASTRE)
        for (i = 0; i < 8; i++) {
            box(mx[i], my[i], mz[i], 1.2f,1.2f,1.2f, RGB(90,40,30));
            box(mx[i], 0.02f, mz[i], 1.2f,0.02f,1.2f, RGB(40,40,40)); /* sombra */
        }
    noob();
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
        pspDebugScreenSetXY(1, 1);
        pspDebugScreenPrintf("RoPSP | Victorias: %d | %s", wins, msg);
        if (scene == LOBBY) {
            pspDebugScreenSetXY(1, 2);
            pspDebugScreenPrintf("Portal naranja: Obby  Portal rojo: Desastres");
        }
        if (scene == DESASTRE) {
            pspDebugScreenSetXY(1, 2);
            pspDebugScreenPrintf("Tiempo: %d", timeLeft / 60);
        }

        sceDisplayWaitVblankStart();
        fb = sceGuSwapBuffers();
    }
    return 0;
}

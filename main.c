/* Ash Valley: top-down zombie survival for PSP */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspctrl.h>

PSP_MODULE_INFO("AshValley", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER);

#define W 480
#define H 272
#define N 64
#define T 16
#define ZN 60
#define IN 90
#define RGB(r,g,b) (0xFF000000u|((b)<<16)|((g)<<8)|(r))
#define SGN(v) (((v)>0)-((v)<0))
#define CAP(v) ((v)>100?100:(v))
#define NIGHT (tick%3600>2400)

enum { GRASS, TREE, WATER, WALL, FLOOR };
enum { NONE, FOOD, BOTTLE, AMMO, BANDAGE, GUN, PART };
enum { TITLE, PLAY, DEAD, WON };

typedef struct { int x, y, hp, cd; } Zed;
typedef struct { int x, y, type; } Item;

static unsigned int fb[512*H];
static unsigned char map[N][N];
static Zed z[ZN];
static Item it[IN];
static int state, px, py, dx, dy, hp, food, water, cans, bottles, ammo, bands;
static int gun, parts, bleed, tick, atk, shot, noise, hurt, tx, ty;

static void box(int x, int y, int w, int h, unsigned int c) {
  int i, j;
  for (j = y<0?0:y; j < y+h && j < H; j++)
    for (i = x<0?0:x; i < x+w && i < W; i++) fb[j*512+i] = c;
}
static void text(int x, int y, const char *s, unsigned int c) {
  static const unsigned short num[10] = {075557,026227,071747,071717,055711,074717,074757,071111,075757,075717};
  static const unsigned short abc[26] = {025755,065656,034443,065556,074647,074644,034553,055755,072227,011152,055655,044447,057755,
    065555,025552,065644,025563,065655,034216,072222,055557,055552,055775,055255,055222,071247};
  for (; *s; s++, x += 8) {
    int i, g = 0;
    if (*s >= '0' && *s <= '9') g = num[*s-'0'];
    else if (*s >= 'A' && *s <= 'Z') g = abc[*s-'A'];
    for (i = 0; i < 15; i++)
      if (g>>(14-i) & 1) box(x+(i%3)*2, y+(i/3)*2, 2, 2, c);
  }
}
static int tile(int x, int y) {
  if (x < 0 || y < 0 || x >= N*T || y >= N*T) return WALL;
  return map[y/T][x/T];
}
static int solid(int x, int y) { int t = tile(x, y); return t==TREE || t==WATER || t==WALL; }
static int blocked(int x, int y) {
  return solid(x-5,y-5) || solid(x+4,y-5) || solid(x-5,y+4) || solid(x+4,y+4);
}
static void step(int *x, int *y, int mx, int my) {
  if (!blocked(*x+mx, *y)) *x += mx;
  if (!blocked(*x, *y+my)) *y += my;
}
static void spawn(Zed *e) {
  do { e->x = rand()%(N*T); e->y = rand()%(N*T); }
  while (blocked(e->x, e->y) || abs(e->x-px)+abs(e->y-py) < 320);
  e->hp = 3; e->cd = 0;
}
static void reset(void) {
  int x, y, c, j, n = 0, k = 0;
  for (y = 0; y < N; y++) for (x = 0; x < N; x++) map[y][x] = rand()%10 ? GRASS : TREE;
  memset(it, 0, sizeof it);
  for (c = 0; c < 16; c++) {   /* one house or pond per 16x16 block */
    int hx = c%4*16+2+rand()%5, hy = c/4*16+2+rand()%5;
    int w = 5+rand()%4, h = 5+rand()%3, pond = c%5 == 2;
    for (y = -1; y <= h; y++) for (x = -1; x <= w; x++) {
      int t = GRASS;
      if (x >= 0 && y >= 0 && x < w && y < h)
        t = pond ? WATER : (!x || !y || x==w-1 || y==h-1) ? WALL : FLOOR;
      if (!pond && y == h-1 && (x == 2 || x == 3)) t = FLOOR;  /* door */
      map[hy+y][hx+x] = t;
    }
    if (pond) continue;
    for (j = 0; j < 6; j++) {
      int type = j < 4 ? 1+rand()%4 : j == 4 ? (k%4 == 0 ? GUN : NONE) : (k%4 == 3 ? PART : NONE);
      it[n].x = (hx+1+rand()%(w-2))*T+8;
      it[n].y = (hy+1+rand()%(h-2))*T+8;
      it[n++].type = type;
    }
    k++;
  }
  for (y = 0; y < 3; y++) for (x = 0; x < 3; x++) map[y][x] = GRASS;
  px = py = 24; dx = 1; dy = 0;
  hp = food = water = 100; cans = bottles = bands = 1;
  ammo = gun = parts = bleed = tick = atk = shot = noise = hurt = 0;
  for (j = 0; j < ZN; j++) spawn(&z[j]);
}
static void update(unsigned int held, unsigned int press, int ax, int ay) {
  int i, s, mx = 0, my = 0;
  int sp = (held & PSP_CTRL_LTRIGGER) && water > 0 ? 3 : 2;
  tick++;
  if (atk) atk--;
  if (shot) shot--;
  if (noise) noise--;
  if (hurt) hurt--;
  if ((held & PSP_CTRL_LEFT) || ax < 60) mx = -1;
  if ((held & PSP_CTRL_RIGHT) || ax > 195) mx = 1;
  if ((held & PSP_CTRL_UP) || ay < 60) my = -1;
  if ((held & PSP_CTRL_DOWN) || ay > 195) my = 1;
  if (mx || my) {
    dx = mx; dy = my; step(&px, &py, mx*sp, my*sp);
    if (sp == 3 && tick%20 == 0) water--;
  }
  if (food > 0 && tick%60 == 0) food--;
  if (water > 0 && tick%45 == 0) water--;
  if (water < 0) water = 0;
  if (tick%30 == 0) hp -= (!food || !water) + bleed;
  if (tick%90 == 0 && food > 50 && water > 50 && !bleed && hp < 100) hp++;
  if ((press & PSP_CTRL_SQUARE) && cans && food < 100) { cans--; food = CAP(food+40); }
  if (press & PSP_CTRL_TRIANGLE) {
    int wet = 0;
    for (i = -1; i <= 1; i++) for (s = -1; s <= 1; s++)
      if (tile(px+i*12, py+s*12) == WATER) wet = 1;
    if (wet) water = 100;
    else if (bottles && water < 100) { bottles--; water = CAP(water+40); }
  }
  if ((press & PSP_CTRL_CIRCLE) && bands && (bleed || hp < 100)) { bands--; bleed = 0; hp = CAP(hp+25); }
  if ((press & PSP_CTRL_CROSS) && !atk) {
    atk = 10;
    for (i = 0; i < ZN; i++)
      if (abs(z[i].x-px-dx*12) < 14 && abs(z[i].y-py-dy*12) < 14 && --z[i].hp <= 0) spawn(&z[i]);
  }
  if ((press & PSP_CTRL_RTRIGGER) && gun && ammo && !shot) {
    ammo--; shot = 8; noise = 150;
    for (s = 8; s < 200; s += 4) {
      tx = px+dx*s; ty = py+dy*s;
      if (tile(tx, ty) == WALL || tile(tx, ty) == TREE) break;
      for (i = 0; i < ZN; i++)
        if (abs(z[i].x-tx) < 8 && abs(z[i].y-ty) < 8) { spawn(&z[i]); s = 999; break; }
    }
  }
  for (i = 0; i < IN; i++) {
    if (!it[i].type || abs(it[i].x-px) > 10 || abs(it[i].y-py) > 10) continue;
    if (it[i].type == FOOD) cans++;
    if (it[i].type == BOTTLE) bottles++;
    if (it[i].type == AMMO) ammo += 5;
    if (it[i].type == BANDAGE) bands++;
    if (it[i].type == GUN) { gun = 1; ammo += 5; }
    if (it[i].type == PART) parts++;
    it[i].type = NONE;
  }
  for (i = 0; i < ZN; i++) {
    Zed *e = &z[i];
    int ex = px-e->x, ey = py-e->y, d = abs(ex)+abs(ey);
    int chase = d < (noise ? 320 : NIGHT ? 150 : 100);
    if (chase) {
      step(&e->x, &e->y, SGN(ex), SGN(ey));
      if (NIGHT && tick%3 == 0) step(&e->x, &e->y, SGN(ex), SGN(ey));
    } else if (tick%2 && (tick/45+i)%4 == 0) step(&e->x, &e->y, i%3-1, (i/3)%3-1);
    if (e->cd) e->cd--;
    else if (d < 14) { hp -= 10; e->cd = 30; hurt = 6; if (rand()%4 == 0) bleed = 1; }
  }
  if (parts >= 3) state = WON;
  if (hp <= 0) state = DEAD;
}
static void draw(void) {
  static const unsigned int tc[5] = {RGB(60,110,50), RGB(60,110,50), RGB(40,90,170), RGB(110,100,95), RGB(150,120,85)};
  static const unsigned int ic[7] = {0, RGB(230,130,30), RGB(90,200,255), RGB(255,230,60), RGB(255,255,255), RGB(20,20,20), RGB(240,50,240)};
  char b[80];
  int i, j, x, y;
  int cx = px-W/2, cy = py-H/2, sx, sy;
  if (cx < 0) cx = 0;
  if (cy < 0) cy = 0;
  if (cx > N*T-W) cx = N*T-W;
  if (cy > N*T-H) cy = N*T-H;
  sx = px-cx; sy = py-cy;
  for (j = cy/T; j <= (cy+H-1)/T; j++) for (i = cx/T; i <= (cx+W-1)/T; i++) {
    box(i*T-cx, j*T-cy, T, T, tc[map[j][i]]);
    if (map[j][i] == TREE) box(i*T-cx+2, j*T-cy+2, 12, 12, RGB(25,70,30));
  }
  for (i = 0; i < IN; i++) if (it[i].type) box(it[i].x-cx-3, it[i].y-cy-3, 6, 6, ic[it[i].type]);
  for (i = 0; i < ZN; i++) {
    x = z[i].x-cx; y = z[i].y-cy;
    box(x-5, y-5, 10, 10, RGB(140,165,110));
    box(x-3, y-2, 2, 2, RGB(200,0,0)); box(x+2, y-2, 2, 2, RGB(200,0,0));
  }
  box(sx-5, sy-5, 10, 10, RGB(40,60,160));
  box(sx-3, sy-3, 6, 6, RGB(230,190,150));
  box(sx+dx*8-1, sy+dy*8-1, 3, 3, RGB(255,255,255));
  if (atk > 5) box(sx+dx*13-4, sy+dy*13-4, 8, 8, RGB(220,220,220));
  if (shot > 4) for (i = 1; i <= 10; i++)
    box(sx+(tx-px)*i/10, sy+(ty-py)*i/10, 2, 2, RGB(255,240,120));
  if (NIGHT) for (y = 0; y < H; y++) for (x = 0; x < W; x++)
    if ((x-sx)*(x-sx)+(y-sy)*(y-sy) > 4900)
      fb[y*512+x] = 0xFF000000u | ((fb[y*512+x]>>2) & 0x3F3F3F);
  box(0, 0, W, 16, RGB(0,0,0)); box(0, H-16, W, 16, RGB(0,0,0));
  snprintf(b, sizeof b, "HP %d FOOD %d WATER %d DAY %d PARTS %d OF 3", hp, food, water, tick/3600+1, parts);
  text(4, 3, b, hurt ? RGB(255,60,60) : RGB(255,255,255));
  snprintf(b, sizeof b, "CANS %d BOTTLES %d AMMO %d BANDAGE %d %s", cans, bottles, ammo, bands, bleed ? "BLEEDING" : "");
  text(4, H-13, b, RGB(255,255,255));
  if (state != PLAY) {
    static const char *help[] = {"FIND 3 RADIO PARTS IN THE HOUSES", "DPAD OR STICK MOVE    L RUN",
      "CROSS HIT    R SHOOT", "SQUARE EAT   TRIANGLE DRINK", "CIRCLE BANDAGE", "PRESS START"};
    box(80, 50, 320, 170, RGB(15,15,20));
    text(200, 62, state == DEAD ? "YOU DIED" : state == WON ? "RESCUED" : "ASH VALLEY", RGB(255,80,60));
    for (i = 0; i < 6; i++) text(110, 92+i*20, help[i], RGB(255,255,255));
  }
}
static int exit_cb(int a, int b, void *c) { sceKernelExitGame(); return 0; }
static int cb_thread(SceSize args, void *argp) {
  sceKernelRegisterExitCallback(sceKernelCreateCallback("exit", exit_cb, NULL));
  sceKernelSleepThreadCB();
  return 0;
}
int main(void) {
  unsigned int last = 0, frames = 0;
  int buf = 0;
  SceCtrlData pad;
  int th = sceKernelCreateThread("cb", cb_thread, 0x11, 0xFA0, 0, NULL);
  if (th >= 0) sceKernelStartThread(th, 0, NULL);
  sceDisplaySetMode(0, W, H);
  sceCtrlSetSamplingCycle(0);
  sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);
  reset();
  while (1) {
    unsigned char *vram = (unsigned char *)0x44000000 + buf*0x88000;
    unsigned int press;
    sceCtrlPeekBufferPositive(&pad, 1);
    press = pad.Buttons & ~last; last = pad.Buttons; frames++;
    if (state == PLAY) update(pad.Buttons, press, pad.Lx, pad.Ly);
    else if (press & PSP_CTRL_START) { srand(frames); reset(); state = PLAY; }
    draw();
    memcpy(vram, fb, sizeof fb);
    sceDisplayWaitVblankStart();
    sceDisplaySetFrameBuf(vram, 512, PSP_DISPLAY_PIXEL_FORMAT_8888, PSP_DISPLAY_SETBUF_NEXTFRAME);
    sceDisplayWaitVblankStart();
    buf ^= 1;
  }
  return 0;
}

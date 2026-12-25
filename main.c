/* Ash Valley: top-down zombie survival for PSP */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspctrl.h>
#include <pspaudio.h>

PSP_MODULE_INFO("AshValley", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER);

#define W 480
#define H 272
#define N 64
#define T 16
#define ZN (30+diff*30)
#define IN 90
#define RGB(r,g,b) (0xFF000000u|((b)<<16)|((g)<<8)|(r))
#define SGN(v) (((v)>0)-((v)<0))
#define CAP(v) ((v)>100?100:(v))
#define NIGHT (tick%3600>2400)

enum { GRASS, TREE, WATER, WALL, FLOOR };
enum { NONE, FOOD, BOTTLE, AMMO, BANDAGE, GUN, PART };
enum { TITLE, PLAY, DEAD, WON, HELP, PAUSE };

typedef struct { int x, y, hp, cd; } Zed;
typedef struct { int x, y, type; } Item;

static unsigned int fb[512*H];
static unsigned char map[N][N];
static Zed z[90];
static Item it[IN];
static unsigned int tex[6][256];
static int blx[40], bly[40], nb, walk, ts = 2;
static int hr[16][4], nh, sel, diff = 1, sc = 1;
static volatile int sfx, sfxt;
static const char *msg;
static int msgt;
static unsigned int shirt = RGB(115,70,95);
static void play(int k) { sfxt = 0; sfx = k; }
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
  for (; *s; s++, x += ts*4) {
    int i, g = 0;
    if (*s >= '0' && *s <= '9') g = num[*s-'0'];
    else if (*s >= 'A' && *s <= 'Z') g = abc[*s-'A'];
    for (i = 0; i < 15; i++)
      if (g>>(14-i) & 1) box(x+(i%3)*ts, y+(i/3)*ts, ts, ts, c);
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
static void die(Zed *e) {
  blx[nb%40] = e->x; bly[nb%40] = e->y; nb++;
  spawn(e);
}
static void reset(void) {
  int x, y, c, j, n = 0, k = 0;
  for (y = 0; y < N; y++) for (x = 0; x < N; x++) map[y][x] = rand()%10 ? GRASS : TREE;
  memset(it, 0, sizeof it);
  nh = 0;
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
    hr[nh][0] = hx; hr[nh][1] = hy; hr[nh][2] = w; hr[nh][3] = h; nh++;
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
  msgt = nb = walk = ammo = gun = parts = bleed = tick = atk = shot = noise = hurt = 0;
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
    walk++; dx = mx; dy = my; for (i = 0; i < sp; i++) step(&px, &py, mx, my);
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
    atk = 10; play(2);
    for (i = 0; i < ZN; i++)
      if (abs(z[i].x-px-dx*12) < 14 && abs(z[i].y-py-dy*12) < 14 && --z[i].hp <= 0) die(&z[i]);
  }
  if ((press & PSP_CTRL_RTRIGGER) && gun && ammo && !shot) {
    ammo--; shot = 8; noise = 150; play(1);
    for (s = 8; s < 200; s += 4) {
      tx = px+dx*s; ty = py+dy*s;
      if (tile(tx, ty) == WALL || tile(tx, ty) == TREE) break;
      for (i = 0; i < ZN; i++)
        if (abs(z[i].x-tx) < 8 && abs(z[i].y-ty) < 8) { die(&z[i]); s = 999; break; }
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
    {
      static const char *got[7] = {"", "FOUND FOOD", "FOUND WATER", "FOUND AMMO", "FOUND BANDAGE", "FOUND A GUN", "FOUND A RADIO PART"};
      msg = got[it[i].type]; msgt = 60; play(3);
    }
    it[i].type = NONE;
  }
  for (i = 0; i < ZN; i++) {
    Zed *e = &z[i];
    int ex = px-e->x, ey = py-e->y, d = abs(ex)+abs(ey);
    int chase = d < (noise ? 320 : NIGHT ? 150 : 100);
    if (chase) {
      step(&e->x, &e->y, SGN(ex), SGN(ey));
      if ((i%7 == 0 && tick%2) || (NIGHT && tick%3 == 0)) step(&e->x, &e->y, SGN(ex), SGN(ey));
    } else if (tick%2 && (tick/45+i)%4 == 0) step(&e->x, &e->y, i%3-1, (i/3)%3-1);
    if (e->cd) e->cd--;
    else if (d < 14) { hp -= 10; e->cd = 30; hurt = 6; play(4); if (rand()%4 == 0) bleed = 1; }
  }
  if (msgt) msgt--;
  if (tick%200 == 0) for (i = 0; i < ZN; i++) if (abs(z[i].x-px)+abs(z[i].y-py) < 200) { play(5); break; }
  if (parts >= 3) state = WON;
  if (hp <= 0) state = DEAD;
}
static void shade(int x, int y, int w, int h) {
  int i, j;
  for (j = y<0?0:y; j < y+h && j < H; j++) for (i = x<0?0:x; i < x+w && i < W; i++)
    fb[j*512+i] = 0xFF000000u | ((fb[j*512+i]>>1) & 0x7F7F7F);
}
static void disk(int x, int y, int r, unsigned int c) {
  int j, w;
  for (j = -r; j <= r; j++) { for (w = r; w*w+j*j > r*r+r/2; w--); box(x-w, y+j, w*2+1, 1, c); }
}
static unsigned int pal(char c) {
  switch (c) {
    case 'k': return RGB(22,18,24);    case 's': return RGB(232,184,140);
    case 'h': return RGB(95,55,30);    case 'j': return RGB(60,115,200);
    case 'p': return RGB(70,62,85);    case 'b': return RGB(165,110,50);
    case 'g': return RGB(145,175,100); case 'q': return shirt;
    case 'r': return RGB(225,40,40);   case 'w': return RGB(245,245,235);
    case 'y': return RGB(250,210,60);  case 'o': return RGB(230,120,40);
    case 'c': return RGB(90,200,255);  default: return RGB(130,135,150);
  }
}
static void spr(int x, int y, const char *s, int w, int flip) {
  int i;
  for (i = 0; s[i]; i++) if (s[i] != '.') box(x+(flip ? w-1-i%w : i%w)*sc, y+i/w*sc, sc, sc, pal(s[i]));
}
static void maketex(void) {
  int i, n;
  for (i = 0; i < 256; i++) {
    int x = i%16, y = i/16, r;
    for (n = 0; n < 3; n++) {
      r = rand()%10;
      tex[n][i] = RGB(56+r/2, 102+r, 48);
      if (rand()%24 == 0) tex[n][i] = RGB(100,148,62);
      if (n == 2 && rand()%60 == 0) tex[n][i] = RGB(235,220,130);
    }
    r = rand()%14;
    tex[3][i] = (y%4 == 0 || (x+(y/4%2)*4)%8 == 0) ? RGB(85,78,74) : RGB(145+r,80+r,62);
    tex[4][i] = (y%5 == 0 || x == (y/5*7)%16) ? RGB(92,66,44) : RGB(146+r,110+r,72);
    tex[5][i] = ((y == 4 && x < 6) || (y == 12 && x > 7 && x < 14)) ? RGB(125,190,232) : RGB(34,92+r,160+r);
  }
}
static void blit(int x, int y, const unsigned int *t, int s) {
  int i, j;
  for (j = 0; j < 16; j++) if (y+j >= 0 && y+j < H)
    for (i = 0; i < 16; i++) if (x+i >= 0 && x+i < W) fb[(y+j)*512+x+i] = t[j*16+((i+s)&15)];
}
static void man(int x, int y, int zed, int frame, int flip) {
  static const char *body[2] = {
    "....kkkk.......khhhhk.....khhhhhhk....khsssssk....kssksksk.....kssssk.....kbkjjjk....kbbkjjjjk...kbbkjjsjk...kbbkjjjjk....kkppppk...",
    "....kkkk.......kggggk.....kggggggk....kgrggrgk....kggggggk.....kgkkgk.....kqqqqqkkk..kqqqrqqgggk.kqkqqqqkkk..kgkqqrqk.....kkppppk..."};
  static const char *legs[2] = {"...kpkkpk......kpk.kpk.....kk...kk..", "....kppk........kppk........kkkk...."};
  shade(x-5*sc, y+5*sc, 11*sc, 3*sc);
  spr(x-6*sc, y-8*sc, body[zed], 12, flip);
  spr(x-6*sc, y+3*sc, legs[frame], 12, flip);
}
static const char *icon[7] = {"",
  "..mmmm....wwww....oooo....oyyo....oyyo....oooo....mmmm..",
  "...ww......cc......cccc....cwcc....cwcc....cccc....cccc..",
  ".........y.y.y...y.y.y...o.o.o...o.o.o..kkkkkkk.kkkkkkk.",
  ".........wwwwww..wwrrww..wrrrrw..wwrrww..wwwwww.........",
  "........kkkkkkk.kmmmmmk.kkkkkkk..kmk.....khk.....kkk....",
  "......m......m..kkkkkkk.kmmkrrk.kmmkyyk.kmmkkkk.kkkkkkk."};
static void bar(int y, const char *label, int v, unsigned int c) {
  if (v < 0) v = 0;
  text(8, y, label, RGB(255,255,255));
  box(50, y, 104, 10, RGB(15,15,18)); box(52, y+2, v, 6, c); box(52, y+2, v, 2, RGB(255,255,255));
}
static void big(int y, const char *s, int size, unsigned int c) {
  int x = W/2-(int)strlen(s)*size*2;
  ts = size; text(x+size/2+1, y+size/2+1, s, RGB(0,0,0)); text(x, y, s, c); ts = 2;
}
static void roofs(int cx, int cy) {
  int k, j;
  for (k = 0; k < nh; k++) {
    int x = hr[k][0]*T, y = hr[k][1]*T, w = hr[k][2]*T, h = hr[k][3]*T;
    if (px >= x && px < x+w && py >= y && py < y+h) continue;
    x -= cx; y -= cy;
    for (j = -6; j < h-16; j++) {
      int s = j < (h-22)/2 ? 22 : 0;
      box(x-3, y+j, w+6, 1, j%5 == 0 ? RGB(60,32,35) : k&1 ? RGB(145+s,62+s,48+s) : RGB(68+s,80+s,105+s));
    }
    box(x-3, y+(h-22)/2, w+6, 2, RGB(205,170,150));
    shade(x-3, y+h-16, w+6, 5);
    box(x+w-22, y-12, 9, 14, RGB(130,80,65)); box(x+w-23, y-13, 11, 3, RGB(50,40,40));
    box(x+w-13, y+h-11, 8, 7, RGB(235,200,100)); box(x+w-10, y+h-11, 1, 7, RGB(60,40,30));
  }
}
static void menu(void) {
  static const char *mode[3] = {"EASY MODE", "NORMAL MODE", "HARD MODE"};
  static const char *help[6] = {"FIND 3 RADIO PARTS IN THE HOUSES", "DPAD OR STICK MOVE    L RUN", "CROSS HIT    R SHOOT",
    "SQUARE EAT   TRIANGLE DRINK", "CIRCLE BANDAGE   START PAUSE", "PRESS CIRCLE TO GO BACK"};
  static int t;
  int i, j, x, y;
  t++;
  for (y = 0; y < H; y++) box(0, y, W, 1, RGB(24+y/3, 14+y/10, 40+y/12));
  disk(430, 48, 30, RGB(130,65,65)); disk(430, 48, 24, RGB(250,218,175)); disk(422, 42, 5, RGB(225,188,152)); disk(439, 57, 6, RGB(225,188,152));
  for (x = 0; x < W; x += 2) {
    box(x, 135+abs(x%220-110)/2, 2, H, RGB(45,26,55));
    box(x, 175+abs((x+70)%130-65)/2, 2, H, RGB(24,16,34));
  }
  for (j = 0; j < 130; j++) {
    box(45-j/8, 75+j, 2, 1, RGB(10,8,14)); box(45+j/8, 75+j, 2, 1, RGB(10,8,14));
    if (j%14 == 0) box(45-j/8, 75+j, j/4+2, 2, RGB(10,8,14));
  }
  if (t/20&1) disk(46, 73, 3, RGB(255,50,40));
  for (i = 0; i < 24; i++) {
    int h = 30+i*37%25;
    for (j = 0; j < h; j++) box(i*22-j/3, 240-h+j, j*2/3+2, 1, RGB(9,9,14));
  }
  box(0, 236, W, H-236, RGB(9,9,14));
  sc = 3;
  man(20+t/4%110, 236, 1, t/12&1, 0); man(80+t/6%60, 242, 1, t/15&1, 0); man(420, 236, 0, 0, 1);
  sc = 1;
  for (i = 0; i < 60; i++) box((i*97+t/2)%W, (i*53+t*(1+i%3)/2)%H, 1+(i%5 == 0), 1+(i%5 == 0), RGB(170,145,150));
  if (state == HELP) {
    shade(0, 0, W, H); shade(0, 0, W, H);
    for (i = 0; i < 6; i++) big(50+i*32, help[i], 2, i == 5 ? RGB(250,210,60) : RGB(240,240,240));
    return;
  }
  big(20, "ASH VALLEY", 8, RGB(240,95,55));
  for (i = 0; i < 4; i++) {
    const char *s = i == 0 ? "NEW GAME" : i == 1 ? mode[diff] : i == 2 ? "HOW TO PLAY" : "QUIT";
    y = 92+i*26;
    shade(140, y-6, 200, 22);
    if (i == sel) { box(140, y-6, 200, 22, RGB(150,50,40)); box(148, y+2, 6, 6, RGB(250,210,60)); box(326, y+2, 6, 6, RGB(250,210,60)); }
    big(y, s, 2, i == sel ? RGB(255,240,180) : RGB(200,195,200));
  }
}
static void draw(void) {
  if (state == TITLE || state == HELP) { menu(); return; }
  char b[40];
  int i, j, x, y, p = tick%3600, amt;
  int cx = px-W/2, cy = py-H/2, sx, sy;
  if (cx < 0) cx = 0;
  if (cy < 0) cy = 0;
  if (cx > N*T-W) cx = N*T-W;
  if (cy > N*T-H) cy = N*T-H;
  sx = px-cx; sy = py-cy;
  for (j = cy/T; j <= (cy+H-1)/T; j++) for (i = cx/T; i <= (cx+W-1)/T; i++) {
    int t = map[j][i], hs = (i*i*3+j*7+i*j)%9;
    x = i*T-cx; y = j*T-cy;
    blit(x, y, tex[t == WATER ? 5 : t == WALL ? 3 : t == FLOOR ? 4 : hs == 0 ? 2 : hs&1], t == WATER ? tick/5 : 0);
    if (t == WATER) {
      unsigned int sand = RGB(190,170,115);
      if (tile(i*T, j*T-1) != WATER) box(x, y, 16, 3, sand);
      if (tile(i*T, j*T+16) != WATER) box(x, y+13, 16, 3, sand);
      if (tile(i*T-1, j*T) != WATER) box(x, y, 3, 16, sand);
      if (tile(i*T+16, j*T) != WATER) box(x+13, y, 3, 16, sand);
    }
    if (t == WALL && tile(i*T, j*T-1) != WALL) box(x, y, 16, 3, RGB(200,175,150));
    if (t != WALL && j && map[j-1][i] == WALL) shade(x, y, 16, 6);
  }
  for (i = 0; i < nb && i < 40; i++) {
    x = blx[i]-cx; y = bly[i]-cy;
    disk(x, y, 4, RGB(120,15,20)); disk(x+6, y+3, 2, RGB(120,15,20)); box(x-7, y-4, 2, 2, RGB(150,20,25));
  }
  for (i = 0; i < IN; i++) if (it[i].type) {
    x = it[i].x-cx; y = it[i].y-cy;
    shade(x-4, y+4, 8, 2);
    if (it[i].type == PART && (tick/8)&1) disk(x, y, 7, RGB(250,230,140));
    spr(x-4, y-4-((tick/12+i)&1), icon[it[i].type], 8, 0);
  }
  for (i = 0; i < ZN; i++) {
    shirt = i%7 ? RGB(115,70,95) : RGB(210,45,35);
    man(z[i].x-cx, z[i].y-cy, 1, (tick/(i%7 ? 8 : 4)+i)&1, z[i].x > px);
  }
  shirt = RGB(115,70,95);
  man(sx, sy, 0, (walk/5)&1, dx < 0);
  if (gun) box(sx+(dx<0?-9:3), sy, 7, 2, RGB(30,30,35));
  if (atk > 4) for (i = -2; i <= 2; i++) box(sx+dx*14-dy*i*3, sy+dy*14+dx*i*3, 3, 3, RGB(255,255,255));
  if (shot > 5) {
    for (i = 2; i <= 12; i++) box(sx+(tx-px)*i/12, sy+(ty-py)*i/12, 2, 2, RGB(255,240,150));
    disk(sx+dx*11, sy+dy*11, 4, RGB(255,190,50)); disk(sx+dx*11, sy+dy*11, 2, RGB(255,255,220));
  }
  for (j = cy/T; j <= (cy+H-1)/T; j++) for (i = cx/T; i <= (cx+W-1)/T; i++) if (map[j][i] == TREE) {
    x = i*T-cx; y = j*T-cy;
    shade(x+3, y+11, 16, 6); box(x+6, y+8, 4, 7, RGB(90,60,35));
    disk(x+8, y+5, 9, RGB(22,62,34)); disk(x+7, y+4, 7, RGB(38,95,42)); disk(x+5, y+2, 3, RGB(75,135,52));
  }
  roofs(cx, cy);
  for (i = 0; i < 30; i++) box((i*97+tick/2)%W, (i*61+tick*(1+i%2)/2)%H, 2, 1, RGB(185,180,170));
  amt = p < 2200 ? 0 : p < 2500 ? (p-2200)/2 : p < 3450 ? 150 : 3600-p;
  if (shot > 5) amt /= 2;
  if (amt) for (y = 0; y < H; y++) for (x = 0; x < W; x++) {
    unsigned int c = fb[y*512+x];
    int f = ((x-sx)*(x-sx)+(y-sy)*(y-sy)-1600)>>5, k;
    f = f < 0 ? 0 : f > 256 ? 256 : f;
    k = 256-((amt*f)>>8);
    fb[y*512+x] = (0xFF000000u | ((((c&0xFF00FF)*k)>>8)&0xFF00FF) | ((((c&0xFF00)*k)>>8)&0xFF00)) + (((f*amt)>>11)<<16);
  }
  if (hurt) { box(0,0,W,5,RGB(200,20,20)); box(0,H-5,W,5,RGB(200,20,20)); box(0,0,5,H,RGB(200,20,20)); box(W-5,0,5,H,RGB(200,20,20)); }
  shade(4, 4, 156, 46); shade(W-112, 4, 108, 32); shade(4, H-22, 250, 18);
  bar(8, "HP", hp, RGB(220,50,60)); bar(22, "FOOD", food, RGB(230,140,40)); bar(36, "H2O", water, RGB(50,160,240));
  snprintf(b, sizeof b, "DAY %d", tick/3600+1); text(W-106, 8, b, RGB(255,230,150));
  snprintf(b, sizeof b, "PARTS %d OF 3", parts); text(W-106, 22, b, RGB(255,255,255));
  {
    int n[4] = {cans, bottles, ammo, bands};
    for (i = 0; i < 4; i++) {
      spr(10+i*56, H-17, icon[i+1], 8, 0);
      snprintf(b, sizeof b, "%d", n[i]); text(22+i*56, H-18, b, RGB(255,255,255));
    }
    if (gun) spr(236, H-17, icon[GUN], 8, 0);
  }
  shade(W-70, 40, 68, 68);
  for (j = 0; j < N; j++) for (i = 0; i < N; i++) {
    int t = map[j][i];
    if (t == WALL || t == WATER || t == FLOOR) fb[(42+j)*512+W-68+i] = t == WATER ? RGB(60,130,220) : t == WALL ? RGB(220,200,180) : RGB(140,100,70);
  }
  if (tick/8&1) box(W-69+px/T, 41+py/T, 3, 3, RGB(255,255,0));
  for (i = 0; i < IN; i++) if (it[i].type == PART) box(W-69+it[i].x/T, 41+it[i].y/T, 3, 3, RGB(255,60,255));
  if (msgt && state == PLAY) big(228, msg, 2, RGB(255,235,120));
  if (bleed && (tick/10)&1) text(8, 56, "BLEEDING", RGB(255,60,60));
  if (state != PLAY) {
    shade(0, 0, W, H);
    big(70, state == DEAD ? "YOU DIED" : state == WON ? "RESCUED" : "PAUSED", 8, RGB(240,80,50));
    snprintf(b, sizeof b, "DAY %d   KILLS %d", tick/3600+1, nb); big(140, b, 3, RGB(240,240,240));
    big(190, state == PAUSE ? "START RESUME    SELECT MENU" : "PRESS START", 2, RGB(250,210,60));
  }
}
static void input(unsigned int held, unsigned int press, int ax, int ay, unsigned int frames) {
  if (state == PLAY) {
    if (press & PSP_CTRL_START) state = PAUSE;
    else update(held, press, ax, ay);
  } else if (state == TITLE) {
    if (press) play(2);
    if (press & PSP_CTRL_UP) sel = (sel+3)%4;
    if (press & PSP_CTRL_DOWN) sel = (sel+1)%4;
    if (sel == 1 && (press & (PSP_CTRL_LEFT|PSP_CTRL_RIGHT|PSP_CTRL_CROSS))) diff = (diff+(press & PSP_CTRL_LEFT ? 2 : 1))%3;
    else if (press & PSP_CTRL_CROSS) {
      if (sel == 0) { srand(frames); reset(); state = PLAY; }
      if (sel == 2) state = HELP;
      if (sel == 3) sceKernelExitGame();
    }
  } else if (state == PAUSE) {
    if (press & PSP_CTRL_START) state = PLAY;
    if (press & PSP_CTRL_SELECT) state = TITLE;
  } else if (press & (state == HELP ? PSP_CTRL_CIRCLE : PSP_CTRL_START)) state = TITLE;
}
static int exit_cb(int a, int b, void *c) { sceKernelExitGame(); return 0; }
static int cb_thread(SceSize args, void *argp) {
  sceKernelRegisterExitCallback(sceKernelCreateCallback("exit", exit_cb, NULL));
  sceKernelSleepThreadCB();
  return 0;
}
static int snd_thread(SceSize args, void *argp) {
  static short out[512] __attribute__((aligned(64)));
  static const int len[6] = {0, 9000, 3000, 6000, 8000, 26000};
  int ch = sceAudioChReserve(PSP_AUDIO_NEXT_CHANNEL, 512, PSP_AUDIO_FORMAT_MONO);
  unsigned int r = 1, ph = 0, t = 0;
  int wind = 0;
  while (ch >= 0) {
    int i;
    for (i = 0; i < 512; i++, t++) {
      int k = sfx, v, n;
      r = r*1103515245u + 12345u;
      n = (int)((r>>16) & 0x3FFF) - 0x2000;
      wind += (n-wind) >> 6;
      v = wind * (int)(2 + ((t>>16) & 1)) / 2;
      if (k && sfxt < len[k]) {   /* 1 shot, 2 swing, 3 pickup, 4 hurt, 5 groan */
        int s;
        ph += k == 3 ? (sfxt < 3000 ? 86000000u : 128000000u) : k == 4 ? 14000000u : 9000000u;
        s = k == 1 ? n : k == 2 ? n/3 : (ph>>31) ? 4000 : -4000;
        if (k == 5) s = (int)(ph>>19) - 4096 + n/4;
        v += s * ((len[k]-sfxt)>>4) / (len[k]>>4);
        sfxt++;
      }
      out[i] = v > 32767 ? 32767 : v < -32768 ? -32768 : v;
    }
    sceAudioOutputBlocking(ch, PSP_AUDIO_VOLUME_MAX/2, out);
  }
  return 0;
}
int main(void) {
  unsigned int last = 0, frames = 0;
  int buf = 0;
  SceCtrlData pad;
  int th = sceKernelCreateThread("cb", cb_thread, 0x11, 0xFA0, 0, NULL);
  if (th >= 0) sceKernelStartThread(th, 0, NULL);
  th = sceKernelCreateThread("snd", snd_thread, 0x12, 0x2000, PSP_THREAD_ATTR_USER, NULL);
  if (th >= 0) sceKernelStartThread(th, 0, NULL);
  sceDisplaySetMode(0, W, H);
  sceCtrlSetSamplingCycle(0);
  sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);
  maketex();
  reset();
  while (1) {
    unsigned char *vram = (unsigned char *)0x44000000 + buf*0x88000;
    unsigned int press;
    sceCtrlPeekBufferPositive(&pad, 1);
    press = pad.Buttons & ~last; last = pad.Buttons; frames++;
    input(pad.Buttons, press, pad.Lx, pad.Ly, frames);
    draw();
    memcpy(vram, fb, sizeof fb);
    sceDisplayWaitVblankStart();
    sceDisplaySetFrameBuf(vram, 512, PSP_DISPLAY_PIXEL_FORMAT_8888, PSP_DISPLAY_SETBUF_NEXTFRAME);
    sceDisplayWaitVblankStart();
    buf ^= 1;
  }
  return 0;
}

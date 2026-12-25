/* Ash Valley: top-down zombie survival for PSP */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspctrl.h>
#include <pspaudio.h>
#include <psppower.h>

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
static int blx[40], bly[40], nb, walk, ts = 1;
static int hr[16][4], nh, sel, diff = 1, sc = 1;
static volatile int sfx, sfxt;
static const char *msg;
static int msgt;
static void play(int k) { sfxt = 0; sfx = k; }
static int state, px, py, dx, dy, hp, food, water, cans, bottles, ammo, bands;
static int gun, parts, bleed, tick, atk, shot, noise, hurt, tx, ty;

static void box(int x, int y, int w, int h, unsigned int c) {
  int i, j;
  for (j = y<0?0:y; j < y+h && j < H; j++)
    for (i = x<0?0:x; i < x+w && i < W; i++) fb[j*512+i] = c;
}
static void text(int x, int y, const char *s, unsigned int c) {
  static const char *f =
    "3E5149453E00427F400042615149462141454B311814127F1027454545393C4A49493001710905033649494936064949291E"
    "7E1111117E7F494949363E414141227F4141221C7F494949417F090909013E4149497A7F0808087F00417F41002040413F017F08142241"
    "7F404040407F020C027F7F0408107F3E4141413E7F090909063E4151215E7F09192946464949493101017F01013F4040403F"
    "1F2040201F3F4038403F631408146307087008076151494543";
  for (; *s; s++, x += 7*ts) {
    int g = *s >= '0' && *s <= '9' ? *s-'0' : *s >= 'A' && *s <= 'Z' ? *s-'A'+10 : -1, i, j;
    if (g < 0) continue;
    for (i = 0; i < 5; i++) {
      const char *h = f+g*10+i*2;
      int bits = (h[0] <= '9' ? h[0]-'0' : h[0]-55)*16 + (h[1] <= '9' ? h[1]-'0' : h[1]-55);
      for (j = 0; j < 7; j++) if ((bits>>j) & 1) {
        box(x+i*ts+1, y+j*ts+1, ts, ts, RGB(0,0,0)); box(x+i*ts, y+j*ts, ts, ts, c);
      }
    }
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
static const char *icon[7] = {"",
  "..mmmm....wwww....oooo....oyyo....oyyo....oooo....mmmm..",
  "...ww......cc......cccc....cwcc....cwcc....cccc....cccc..",
  ".........y.y.y...y.y.y...o.o.o...o.o.o..kkkkkkk.kkkkkkk.",
  ".........wwwwww..wwrrww..wrrrrw..wwrrww..wwwwww.........",
  "........kkkkkkk.kmmmmmk.kkkkkkk..kmk.....khk.....kkk....",
  "......m......m..kkkkkkk.kmmkrrk.kmmkyyk.kmmkkkk.kkkkkkk."};
static const float CS[16] = {1,.924f,.707f,.383f,0,-.383f,-.707f,-.924f,-1,-.924f,-.707f,-.383f,0,.383f,.707f,.924f};
#define SN(a) CS[((a)+12)&15]
typedef struct { float x1, y1, x2, y2, r; unsigned int c; } Cap;
static unsigned int chr[3][16][2][1024], tree[2][2304];
static int dir16(int x, int y) {
  int a, best = 0; float bv = -1e9f;
  for (a = 0; a < 16; a++) { float v = x*CS[a]+y*SN(a); if (v > bv) { bv = v; best = a; } }
  return best;
}
static void mix(int x, int y, unsigned int c, int a) {
  unsigned int d;
  if (x < 0 || y < 0 || x >= W || y >= H) return;
  d = fb[y*512+x];
  fb[y*512+x] = 0xFF000000u | ((((d&0xFF00FF)*(256-a)+(c&0xFF00FF)*a)>>8)&0xFF00FF)
              | ((((d&0xFF00)*(256-a)+(c&0xFF00)*a)>>8)&0xFF00);
}
static void fade(int x, int y, int w, int h, unsigned int c, int a) {
  int i, j;
  for (j = y; j < y+h; j++) for (i = x; i < x+w; i++) mix(i, j, c, a);
}
static void soft(int x, int y, int r, unsigned int c, int a) {
  int i, j;
  for (j = -r; j <= r; j++) for (i = -r; i <= r; i++) {
    int d = i*i+j*j;
    if (d < r*r) mix(x+i, y+j, c, a*(r*r-d)/(r*r));
  }
}
/* anti-aliased shapes (capsules), rotated and baked once at startup */
static void bake(unsigned int *out, int n, const Cap *s, int ns, int a) {
  int x, y, i, k;
  for (y = 0; y < n; y++) for (x = 0; x < n; x++) {
    int r = 0, g = 0, b = 0, hit = 0;
    for (i = 0; i < 4; i++) {
      float wx = x+(i&1)*.5f+.25f-n/2, wy = y+(i>>1)*.5f+.25f-n/2;
      float lx = wx*CS[a]+wy*SN(a), ly = wy*CS[a]-wx*SN(a);
      for (k = ns-1; k >= 0; k--) {
        float ax = s[k].x2-s[k].x1, ay = s[k].y2-s[k].y1, l = ax*ax+ay*ay, ex, ey;
        float t = l > 0 ? ((lx-s[k].x1)*ax+(ly-s[k].y1)*ay)/l : 0;
        t = t < 0 ? 0 : t > 1 ? 1 : t;
        ex = lx-s[k].x1-ax*t; ey = ly-s[k].y1-ay*t;
        if (ex*ex+ey*ey <= s[k].r*s[k].r) { r += s[k].c&255; g += (s[k].c>>8)&255; b += (s[k].c>>16)&255; hit++; break; }
      }
    }
    out[y*n+x] = hit ? ((unsigned)(hit*255/4)<<24) | ((b/hit)<<16) | ((g/hit)<<8) | (r/hit) : 0;
  }
}
static void stamp(int x, int y, const unsigned int *s, int n, int op) {
  int i, j;
  for (j = 0; j < n; j++) for (i = 0; i < n; i++) {
    int a = s[j*n+i]>>24;
    if (a) mix(x-n/2+i, y-n/2+j, s[j*n+i], (a*op)>>8);
  }
}
static void maketex(void) {
  int i, t, a, f;
  scePowerSetClockFrequency(333, 333, 166);
  for (t = 0; t < 3; t++) {
    for (i = 0; i < 256; i++) {
      int r = rand()%9, x = i%16, y = i/16;
      tex[t][i] = RGB(66+r, 77+r, 45+r/2);
      r = rand()%12;
      tex[3][i] = (y%5 == 4 || (x+(y/5%2)*5)%10 == 0) ? RGB(77,69,59) : RGB(112+r,68+r,54);
      tex[4][i] = (y%8 == 7 || x == (y/8*11)%16) ? RGB(54,38,27) : RGB(104+r,77+r/2,50);
      tex[5][i] = ((y == 4 && x > 1 && x < 8) || (y == 12 && x > 9 && x < 15)) ? RGB(74,114,124) : RGB(44,74+r/3,84+r/3);
    }
    for (i = 0; i < 12; i++) {
      int p = rand()%208;
      unsigned int c = i&1 ? RGB(100,112,62) : RGB(52,62,38);
      tex[t][p] = tex[t][p+16] = tex[t][p+32] = c;
    }
  }
  for (t = 0; t < 3; t++) for (a = 0; a < 16; a++) for (f = 0; f < 2; f++) {
    float s = f ? 4 : -4, hx = t ? 10 : 9, h1 = t ? -5-s/4 : 0, h2 = t ? 5-s/4 : 3;
    unsigned int k = RGB(18,16,14), sh = t == 0 ? RGB(74,100,128) : t == 1 ? RGB(100,92,70) : RGB(136,50,40);
    unsigned int skin = t ? RGB(132,150,104) : RGB(214,166,128), pants = RGB(62,60,50);
    Cap c[] = {
      {-2,-4,s-1,-4,2.8f,k}, {-2,4,-s-1,4,2.8f,k}, {-2,-4,s-1,-4,1.9f,pants}, {-2,4,-s-1,4,1.9f,pants},
      {-7,-3,-7,3,t ? 0 : 3.8f,RGB(120,88,48)}, {0,-5,0,5,5.8f,k}, {0,-5,0,5,4.7f,sh},
      {1,-7,hx-1,h1,2.8f,k}, {1,7,hx-1,h2,2.8f,k}, {1,-7,hx-1,h1,1.9f,sh}, {1,7,hx-1,h2,1.9f,sh},
      {hx,h1,hx,h1,2,skin}, {hx,h2,hx,h2,2,skin}, {0,0,0,0,5.2f,k}, {0,0,0,0,4.2f,skin},
      {-1.6f,0,-.6f,0,3.4f,t ? RGB(70,82,56) : RGB(78,52,30)}};
    bake(chr[t][a][f], 32, c, 16, a);
  }
  for (t = 0; t < 2; t++) {
    Cap c[48];
    for (i = 0; i < 48; i++) {
      int l = i/16, d = i%16;
      float len = (18-l*5)*((d&1) ? .65f : 1);
      unsigned int col = l == 0 ? RGB(26,42,29) : l == 1 ? RGB(38,60,38) : RGB(56,82,48);
      if (t) col = l == 0 ? RGB(44,56,30) : l == 1 ? RGB(62,74,35) : RGB(88,98,46);
      c[i] = (Cap){0, 0, CS[d]*len, SN(d)*len, t ? 5.0f-l : 3.5f-l*.7f, col};
    }
    bake(tree[t], 48, c, 48, 0);
  }
}
static void blit(int x, int y, const unsigned int *t, int s) {
  int i, j;
  for (j = 0; j < 16; j++) if (y+j >= 0 && y+j < H)
    for (i = 0; i < 16; i++) if (x+i >= 0 && x+i < W) fb[(y+j)*512+x+i] = t[j*16+((i+s)&15)];
}
static unsigned int pal(char c) {
  switch (c) {
    case 'k': return RGB(22,18,24);   case 'w': return RGB(225,225,215);
    case 'y': return RGB(216,184,96); case 'o': return RGB(178,96,50);
    case 'c': return RGB(111,147,168); case 'r': return RGB(178,69,58);
    case 'h': return RGB(95,60,35);   default: return RGB(128,132,140);
  }
}
static void spr(int x, int y, const char *s, int w, int z_) {
  int i;
  for (i = 0; s[i]; i++) if (s[i] != '.') box(x+i%w*z_, y+i/w*z_, z_, z_, pal(s[i]));
}
static void world(int cx, int cy) {
  static int ox[90], oy[90], face[90];
  int i, j, k, x, y, j0 = cy/T, j1 = (cy+H-1)/T, i0 = cx/T, i1 = (cx+W-1)/T;
  for (j = j0; j <= j1; j++) for (i = i0; i <= i1; i++) {
    int t = map[j][i];
    x = i*T-cx; y = j*T-cy;
    blit(x, y, tex[t == WATER ? 5 : t == WALL ? 3 : t == FLOOR ? 4 : (i*i*3+j*7+i*j)%3], t == WATER ? tick/6 : 0);
    if (t == WATER) for (k = 0; k < 16; k++) {
      int e = 2+(k*7+i*13+j*5)%4;
      unsigned int sand = RGB(146,132,98);
      if (tile(i*T, j*T-1) != WATER) box(x+k, y, 1, e, sand);
      if (tile(i*T, j*T+16) != WATER) box(x+k, y+16-e, 1, e, sand);
      if (tile(i*T-1, j*T) != WATER) box(x, y+k, e, 1, sand);
      if (tile(i*T+16, j*T) != WATER) box(x+16-e, y+k, e, 1, sand);
    }
    if (t == WALL && tile(i*T, j*T-1) != WALL) fade(x, y, 16, 3, RGB(255,245,220), 50);
    if (t != WALL && j && map[j-1][i] == WALL) fade(x, y, 16, 7, 0, 90);
  }
  for (j = j0; j <= j1; j++) for (i = i0; i <= i1; i++)
    if (map[j][i] == GRASS && (i*31+j*17+i*j)%13 == 0) soft(i*T-cx+8, j*T-cy+8, 18, RGB(108,88,58), 210);
  for (k = 0; k < nb && k < 40; k++) {
    x = blx[k]-cx; y = bly[k]-cy;
    if (x < -20 || y < -20 || x > W+20 || y > H+20) continue;
    soft(x, y, 11, RGB(82,12,9), 256); soft(x+8, y+4, 5, RGB(92,18,12), 230); soft(x-6, y-7, 3, RGB(74,13,10), 256);
  }
  for (k = 0; k < IN; k++) if (it[k].type) {
    x = it[k].x-cx; y = it[k].y-cy;
    soft(x+1, y+2, 8, 0, 160);
    if (it[k].type == PART) soft(x, y, 14, RGB(255,200,90), 80+((tick/4)&15)*8);
    spr(x-4, y-4, icon[it[k].type], 8, 1);
  }
  for (k = 0; k < ZN; k++) {
    int mx = z[k].x-ox[k], my = z[k].y-oy[k];
    ox[k] = z[k].x; oy[k] = z[k].y;
    if (mx || my) face[k] = dir16(mx, my);
    x = z[k].x-cx; y = z[k].y-cy;
    if (x < -16 || y < -16 || x > W+16 || y > H+16) continue;
    soft(x+3, y+4, 10, 0, 170);
    stamp(x, y, chr[k%7 ? 1 : 2][face[k]][(mx || my) ? (tick/8+k)&1 : 0], 32, 256);
  }
  if (state != TITLE && state != HELP) {
    int d = dir16(dx, dy);
    x = px-cx; y = py-cy;
    soft(x+3, y+4, 11, 0, 180);
    stamp(x, y, chr[0][d][(walk/5)&1], 32, 256);
    if (gun) for (k = 9; k < 18; k++) box(x+(int)(CS[d]*k-SN(d)*2), y+(int)(SN(d)*k+CS[d]*2), 2, 2, RGB(30,32,34));
    if (atk > 4) for (k = -3; k <= 3; k++) soft(x+(int)(CS[(d+k)&15]*18), y+(int)(SN((d+k)&15)*18), 3, RGB(235,235,215), 200);
    if (shot > 5) {
      for (k = 3; k <= 30; k++) mix(x+(tx-px)*k/30, y+(ty-py)*k/30, RGB(255,235,160), 220);
      soft(x+(int)(CS[d]*20), y+(int)(SN(d)*20), 12, RGB(255,180,64), 256);
    }
  }
  for (j = j0; j <= j1+1 && j < N; j++) for (i = i0 ? i0-1 : 0; i <= i1+1 && i < N; i++) if (map[j][i] == TREE) {
    x = i*T-cx+8; y = j*T-cy+8;
    soft(x+7, y+8, 17, 0, 170);
    stamp(x, y-2, tree[(i+j)%3 == 0], 48, abs(i*T+8-px) < 22 && abs(j*T+8-py) < 22 ? 110 : 256);
  }
  for (k = 0; k < nh; k++) {
    int w = hr[k][2]*T, h = hr[k][3]*T;
    x = hr[k][0]*T; y = hr[k][1]*T;
    if (px >= x && px < x+w && py >= y && py < y+h) continue;
    x -= cx; y -= cy;
    if (x > W || y > H+8 || x+w < -8 || y+h < -8) continue;
    fade(x+w+3, y, 7, h, 0, 110);
    for (j = -6; j < h-16; j++) {
      int top = j < (h-22)/2;
      box(x-3, y+j, w+6, 1, k&1 ? (top ? RGB(128,78,62) : RGB(98,58,48)) : (top ? RGB(98,113,120) : RGB(72,86,93)));
      if ((j+6)%7 == 6) fade(x-3, y+j, w+6, 1, 0, 110);
      else for (i = ((j+6)/7&1)*5; i < w+6; i += 10) mix(x-3+i, y+j, 0, 90);
    }
    box(x-3, y+(h-22)/2-1, w+6, 3, k&1 ? RGB(160,108,88) : RGB(130,146,152));
    fade(x-3, y+h-16, w+6, 5, 0, 130);
    box(x+w-24, y+6, 12, 12, RGB(74,69,64)); box(x+w-21, y+9, 6, 6, RGB(23,20,17));
  }
}
/* darkness, flashlight cone and vignette, in 2x2 blocks for speed */
static void light(int sx, int sy, int d, int amt) {
  int x, y, i, ux = (int)(CS[d]*256), uy = (int)(SN(d)*256);
  for (y = 0; y < H; y += 2) for (x = 0; x < W; x += 2) {
    int ex = x-sx, ey = y-sy, d2 = ex*ex+ey*ey, vx = x-W/2, vy = y-H/2;
    int l = 256-amt, v = (vx*vx+vy*vy-12000)>>9;
    if (amt) {
      int dot = (ex*ux+ey*uy)>>8, n = 256-((d2-900)>>4), cone = 0;
      n = (n > 256 ? 256 : n)*3/4;
      if (dot > 0 && d2 < 44000) {
        cone = (dot*dot*256/(d2+1)-185)*5;
        cone = cone < 0 ? 0 : cone > 256 ? 256 : cone;
        if (d2 > 20000) cone = cone*((44000-d2)>>4)/1500;
      }
      if (n > cone) cone = n;
      l += (amt*cone)>>8;
    }
    if (v > 0) l -= v > 100 ? 100 : v;
    if (l >= 256) continue;
    if (l < 0) l = 0;
    for (i = 0; i < 4; i++) {
      unsigned int *p = &fb[(y+(i>>1))*512+x+(i&1)], c = *p;
      *p = 0xFF000000u | ((((c&0xFF00FF)*l)>>8)&0xFF00FF) | ((((c&0xFF00)*l)>>8)&0xFF00);
    }
  }
}
static void panel(int x, int y, int w, int h, unsigned int edge) {
  fade(x, y, w, h, RGB(16,19,17), 205);
  box(x, y, w, 1, edge); box(x, y+h-1, w, 1, edge); box(x, y, 1, h, edge); box(x+w-1, y, 1, h, edge);
}
static void mid(int y, const char *s, int size, unsigned int c) {
  ts = size; text(W/2-((int)strlen(s)*7-2)*size/2, y, s, c); ts = 1;
}
static void bar(int y, const char *label, int v, unsigned int c) {
  char b[8];
  if (v < 0) v = 0;
  text(10, y, label, RGB(189,187,176));
  box(50, y+1, 76, 5, RGB(5,6,5)); box(51, y+2, v*74/100, 3, c);
  snprintf(b, sizeof b, "%d", v); text(132, y, b, RGB(216,214,203));
}
static void menu(void) {
  static const char *mode[3] = {"EASY MODE", "NORMAL MODE", "HARD MODE"};
  static const char *help[6] = {"FIND 3 RADIO PARTS IN THE HOUSES", "DPAD OR STICK MOVE    L RUN", "CROSS HIT    R SHOOT",
    "SQUARE EAT   TRIANGLE DRINK", "CIRCLE BANDAGE   START PAUSE", "PRESS CIRCLE TO GO BACK"};
  static int t;
  int i, q, y;
  t++; q = (t/2)%960;
  world(32+(q < 480 ? q : 960-q), 200);
  light(W/2, H/2, 0, 60);
  fade(0, 0, W, H, 0, 100);
  if (state == HELP) {
    panel(110, 50, 260, 170, RGB(75,82,71));
    for (i = 0; i < 6; i++) mid(70+i*25, help[i], 1, i == 5 ? RGB(199,164,90) : RGB(216,214,203));
    return;
  }
  mid(35, "ASH VALLEY", 5, RGB(0,0,0)); mid(32, "ASH VALLEY", 5, RGB(216,214,203));
  box(150, 76, 180, 1, RGB(199,164,90));
  mid(83, "QUARANTINE  FIND THE SIGNAL", 1, RGB(199,164,90));
  for (i = 0; i < 4; i++) {
    y = 108+i*30;
    panel(160, y, 160, 23, i == sel ? RGB(199,164,90) : RGB(75,82,71));
    if (i == sel) fade(161, y+1, 158, 21, RGB(90,72,36), 150);
    mid(y+8, i == 0 ? "NEW GAME" : i == 1 ? mode[diff] : i == 2 ? "HOW TO PLAY" : "QUIT", 1, i == sel ? RGB(255,255,255) : RGB(170,170,160));
  }
}
static void draw(void) {
  char b[48];
  int i, j, x, p = tick%3600, amt, d = dir16(dx, dy);
  int cx = px-W/2, cy = py-H/2;
  if (state == TITLE || state == HELP) { menu(); return; }
  if (cx < 0) cx = 0;
  if (cy < 0) cy = 0;
  if (cx > N*T-W) cx = N*T-W;
  if (cy > N*T-H) cy = N*T-H;
  world(cx, cy);
  if ((tick/1800)%3 == 1) for (i = 0; i < 90; i++) {
    int rx = (i*97+tick*2)%W, ry = (i*61+tick*11)%H;
    for (j = 0; j < 8; j++) mix(rx+j/3, ry+j, RGB(170,190,205), 100);
  }
  amt = p < 2200 ? 0 : p < 2500 ? (p-2200)*7/10 : p < 3300 ? 210 : (3600-p)*7/10;
  if (shot > 5) amt /= 2;
  light(px-cx, py-cy, d, amt);
  if (hurt || hp < 30) for (i = 0; i < 14; i++) {
    unsigned int red = RGB(140,8,4);
    j = (14-i)*16;
    fade(0, i, W, 1, red, j); fade(0, H-1-i, W, 1, red, j); fade(i, 0, 1, H, red, j); fade(W-1-i, 0, 1, H, red, j);
  }
  panel(5, 5, 68, 68, RGB(52,58,51));
  for (j = 0; j < N; j++) for (i = 0; i < N; i++) {
    int t = map[j][i];
    if (t != GRASS) fb[(7+j)*512+7+i] = t == WATER ? RGB(70,120,150) : t == WALL ? RGB(216,214,203) : t == FLOOR ? RGB(120,92,62) : RGB(40,62,38);
  }
  for (i = 0; i < IN; i++) if (it[i].type == PART) box(6+it[i].x/T, 6+it[i].y/T, 3, 3, RGB(255,190,60));
  if (tick/8&1) box(6+px/T, 6+py/T, 3, 3, RGB(255,255,255));
  snprintf(b, sizeof b, "PARTS %d OF 3", parts); text(7, 77, b, RGB(199,164,90));
  panel(190, 4, 100, 15, RGB(52,58,51));
  for (i = 0; i < 4; i++) {
    int rel = ((i*4-d+24)&15)-8;
    if (abs(rel) <= 4) text(238+rel*10, 8, i == 0 ? "E" : i == 1 ? "S" : i == 2 ? "W" : "N", i == 3 ? RGB(199,164,90) : RGB(216,214,203));
  }
  panel(W-82, 5, 77, 34, RGB(52,58,51));
  snprintf(b, sizeof b, "%02d %02d", (8+p/150)%24, (p%150)*2/5);
  ts = 2; text(W-77, 9, b, RGB(216,214,203)); ts = 1;
  box(W-47, 12, 2, 2, RGB(216,214,203)); box(W-47, 18, 2, 2, RGB(216,214,203));
  snprintf(b, sizeof b, "DAY %d", tick/3600+1); text(W-60, 28, b, RGB(139,141,130));
  panel(5, H-42, 150, 37, RGB(52,58,51));
  bar(H-37, "HP", hp, RGB(178,69,58)); bar(H-27, "FOOD", food, RGB(199,164,90)); bar(H-17, "WATER", water, RGB(111,147,168));
  {
    int n[5] = {cans, bottles, ammo, bands, gun};
    for (i = 0; i < 5; i++) {
      x = 180+i*34;
      panel(x, H-37, 31, 32, i == 4 && gun ? RGB(199,164,90) : RGB(52,58,51));
      if (i < 4 || gun) spr(x+7, H-33, icon[i+1], 8, 2);
      snprintf(b, sizeof b, "%d", n[i]); if (i < 4) text(x+4, H-15, b, RGB(216,214,203));
    }
  }
  if (bleed) { panel(5, H-58, 68, 13, RGB(178,69,58)); text(11, H-55, "BLEEDING", RGB(255,141,124)); }
  if (msgt && state == PLAY) mid(H-52, msg, 1, RGB(255,235,150));
  if (state != PLAY) {
    fade(0, 0, W, H, 0, 180);
    mid(75, state == DEAD ? "YOU DIED" : state == WON ? "RESCUED" : "PAUSED", 4, state == DEAD ? RGB(178,69,58) : RGB(216,214,203));
    snprintf(b, sizeof b, "DAY %d   KILLS %d", tick/3600+1, nb); mid(130, b, 2, RGB(216,214,203));
    mid(185, state == PAUSE ? "START RESUME    SELECT MENU" : "PRESS START", 1, RGB(199,164,90));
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
  unsigned int seen = 0;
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
    sceDisplaySetFrameBuf(vram, 512, PSP_DISPLAY_PIXEL_FORMAT_8888, PSP_DISPLAY_SETBUF_NEXTFRAME);
    do sceDisplayWaitVblankStart(); while (sceDisplayGetVcount()-seen < 2);
    seen = sceDisplayGetVcount();
    buf ^= 1;
  }
  return 0;
}

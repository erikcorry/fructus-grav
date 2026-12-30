/* grav.c - planets spinning around a pulsar, after xscreensaver's grav.

     make run

   It never ends: `make run' shows it at the board's speed until its window
   is closed.

   Twelve planets fall around a star, each leaving a trail of dots.  THE
   PLANETS AND THE STAR ARE SPRITES, at the full 640x480, one pattern for each
   size of planet; the nearer ones have the lower numbers, and so are in
   front.  THE TRAILS ARE PIXELS, 320x240 at 3 bpp, black and seven colours,
   which takes all of a frame buffer below its background table.

   The buffer shown changes every frame.  A dot lit or put out is a `struct
   dot' in the list of its frame, and each list is drawn twice, once into each
   buffer, in order: so the two hold the same picture a frame apart, and
   nothing is ever copied.  Five pixels share a word, so a dot is a load and
   a store of the buffer, which is what DISPLAY_BLIT is for.

   What differs from the original:

   - Fixed point, in place of double.
   - Its planets rubbed out the trails they crossed.  Sprites do not touch
     the pixels, so a dot is put out when it is TRAIL dots old.
   - A planet that gets away is replaced.
   - Shaded planets that hide each other by distance: they were flat discs.

   The original is:

   Copyright (c) 1993 by Greg Boewring <gb@pobox.com>

   Permission to use, copy, modify, and distribute this software and its
   documentation for any purpose and without fee is hereby granted,
   provided that the above copyright notice appear in all copies and that
   both that copyright notice and this permission notice appear in
   supporting documentation.

   This file is provided AS IS with no warranties of any kind.  The author
   shall have no liability with respect to the infringement of copyrights,
   trade secrets or any patents by this file or any part thereof.  In no
   event will the author be liable for any lost revenue or profits or
   other special, indirect and consequential damages.  */
#include <stdlib.h>
#include <fructus/cycles.h>
#include <fructus/display.h>

#define PLANETS   12
#define TRAIL     700                   /* dots a planet: 12 s if it never stops */
#define HUES      7

/* Positions, velocities and accelerations have 24 bits of fraction.  */
#define FIX(x)    ((int32_t)((x) * 16777216.0))
#define GRAV      FIX (0.02)
#define MAX_A     FIX (0.1)             /* the most acceleration along an axis */
#define DIST      16                    /* from the eye to the star */
#define ESCAPED   FIX (48)

/* Diameters.  Patterns 0-14 are planets of 3 to 17 pixels, 15 the star.  */
#define SMALLEST  3
#define LARGEST   17
#define STAR_PATTERN 15
#define STAR_MAX  15

/* The sprites' colours: 1-7 the hues, 8-14 their shades, 15 white.  */
#define WHITE     15
static const uint8_t sprite_colours[15] = {
  DISPLAY_RGB (5, 1, 0), DISPLAY_RGB (5, 3, 0), DISPLAY_RGB (5, 5, 0), DISPLAY_RGB (1, 5, 1),
  DISPLAY_RGB (0, 5, 5), DISPLAY_RGB (1, 2, 5), DISPLAY_RGB (5, 1, 5),
  DISPLAY_RGB (2, 0, 0), DISPLAY_RGB (3, 1, 0), DISPLAY_RGB (2, 2, 0), DISPLAY_RGB (0, 2, 0),
  DISPLAY_RGB (0, 2, 2), DISPLAY_RGB (0, 0, 3), DISPLAY_RGB (2, 0, 2),
  DISPLAY_RGB (5, 5, 5),
};
/* The pixels' colours: black, and the trail of each hue.  */
static const uint8_t trail_colours[1 + HUES] = {
  DISPLAY_RGB (0, 0, 0),
  DISPLAY_RGB (4, 0, 0), DISPLAY_RGB (4, 2, 0), DISPLAY_RGB (3, 3, 0), DISPLAY_RGB (0, 3, 0),
  DISPLAY_RGB (0, 3, 3), DISPLAY_RGB (0, 1, 4), DISPLAY_RGB (3, 0, 3),
};

struct planet {
  int32_t p[3], v[3];
  int x, y;                             /* on the screen, if d is not 0 */
  unsigned d;                           /* diameter there, 0 out of sight */
  unsigned hue;                         /* 1-7 */
  uint16_t **at;                        /* its trail, a ring of TRAIL dots: the */
  uint8_t *shift;                       /*   word, or null for none, and bit */
  unsigned next;
};

struct dot {
  uint16_t *at;
  uint8_t shift;
  uint8_t hue;
  uint8_t lit;                          /* 0 to put it out */
};
struct dots {
  unsigned n;
  struct dot dot[2 * PLANETS];
};

static inline uint32_t random32 (uint32_t *seed)
{
  uint32_t s = *seed;
  s ^= s << 13; s ^= s >> 17; s ^= s << 5;
  return *seed = s;
}

static unsigned square_root (uint32_t v)
{
  uint32_t root = 0;
  for (uint32_t bit = 1ul << 30; bit; bit >>= 2) {
    if (v >= root + bit) { v -= root + bit; root = (root >> 1) + bit; }
    else root >>= 1;
  }
  return root;
}

/* The mode, for loads and stores through pointers into the buffer.  A load
   sees the new mode from the fourth instruction after the write, and the
   compiler must move none across it.  */
static inline void set_mode (unsigned mode)
{
  __asm__ volatile ("" : : : "memory");
  DISPLAY_MODE = mode;
  __asm__ volatile ("nop\n\tnop\n\tnop" : : : "memory");
}

/* A ball of diameter d in the pattern's top left corner: 1 the lit side, 2
   the highlight, 3 the shade.  Or a ring of 2.  In half pixels from the
   centre, so an even diameter is as round as an odd one.  */
static void make_pattern (uint16_t *words, int d, int ring)
{
  for (int r = 0; r < 21; r++)
    for (int w = 0; w < 3; w++) {
      unsigned v = 0;
      for (int j = 7; j >= 0; j--) {
        int x = 2 * (8 * w + j) - (d - 1), y = 2 * r - (d - 1);
        int from_centre = x * x + y * y, px = 0;
        if (from_centre < d * d) {
          int lx = x + d / 3, ly = y + d / 3, from_light = lx * lx + ly * ly;
          if (ring) px = from_centre >= (d - 2) * (d - 2) ? 2 : 0;
          else px = 16 * from_light < d * d ? 2 : from_light < d * d ? 1 : 3;
        }
        v = v << 2 | px;
      }
      *words++ = v;
    }
}

static void new_planet (struct planet *planet, uint32_t *seed)
{
  for (int c = 0; c < 3; c++) {
    planet->p[c] = (int32_t)(random32 (seed) >> 4) - FIX (8);
    planet->v[c] = (int32_t)((random32 (seed) >> 16) * 41 >> 1) - FIX (0.04);
  }
}

/* One step of the orbit.  The acceleration is GRAV / r^2 towards the star.  */
static void move_planet (struct planet *planet, uint32_t *seed)
{
  int q[3];                             /* the position, 8 bits of fraction */
  uint32_t r2 = 0;
  for (int c = 0; c < 3; c++) {
    q[c] = planet->p[c] >> 16;
    r2 += (int32_t)q[c] * q[c];
  }
  unsigned r = square_root (r2);
  if (r == 0) r = 1;
  /* Nearer than 1/4 the strength no longer matters: MAX_A limits it.  */
  uint32_t near = r2 >> 4 < 256 ? 256 : r2 >> 4;
  uint32_t g = ((uint32_t)GRAV << 12) / near;
  int high = g >> 14, low = g & 0x3fff;

  for (int c = 0; c < 3; c++) {
    int unit = (int32_t)q[c] * 16384 / (int32_t)r;
    int32_t a = -((int32_t)high * unit + ((int32_t)low * unit >> 14));
    if (a > MAX_A) a = MAX_A;
    if (a < -MAX_A) a = -MAX_A;
    planet->v[c] += a;
    planet->p[c] += planet->v[c];
  }
  if (labs (planet->p[0]) > ESCAPED || labs (planet->p[1]) > ESCAPED
      || labs (planet->p[2]) > ESCAPED)
    new_planet (planet, seed);
}

/* Where it is seen, in perspective.  */
static void project (struct planet *planet)
{
  int32_t depth = (planet->p[2] >> 12) + ((int32_t)DIST << 12);
  planet->d = 0;
  if (depth < 1 << 10) return;          /* beside the eye or behind it */
  int32_t x = 320 + (planet->p[0] >> 12) * 640 / depth;
  int32_t y = 240 + (planet->p[1] >> 12) * 480 / depth;
  if (x < -LARGEST || x >= 640 + LARGEST || y < -LARGEST || y >= 480 + LARGEST) return;
  unsigned d = ((int32_t)(480 / 5) << 12) / depth;
  planet->x = x;
  planet->y = y;
  planet->d = d < SMALLEST ? SMALLEST : d > LARGEST ? LARGEST : d;
}

/* A dot where the planet is, if it has left the last one, and the oldest
   one out.  Out of sight it leaves none, and its trail goes on fading.  */
static void leave_dot (struct planet *planet, struct dots *dots)
{
  unsigned next = planet->next, last = (next ? next : TRAIL) - 1;
  uint16_t *at = 0;
  uint8_t shift = 0;
  if (planet->d && planet->x >= 0 && planet->x < 640 && planet->y >= 0 && planet->y < 480) {
    unsigned x = (unsigned)planet->x / 2, y = (unsigned)planet->y / 2;
    at = (uint16_t *)DISPLAY_FB + 64 * y + x / 5;
    shift = x % 5 * 3;
    if (planet->at[last] == at && planet->shift[last] == shift) return;
  }

  if (planet->at[next])
    dots->dot[dots->n++] = (struct dot) { planet->at[next], planet->shift[next], planet->hue, 0 };
  if (at)
    dots->dot[dots->n++] = (struct dot) { at, shift, planet->hue, 1 };
  planet->at[next] = at;
  planet->shift[next] = shift;
  planet->next = next + 1 == TRAIL ? 0 : next + 1;
}

/* In BLIT mode, so nothing here may read a constant or a global.  A dot is
   put out only if it still has its colour: another trail may have crossed.  */
static void draw_dots (const struct dots *dots)
{
  const struct dot *dot = dots->dot;
  for (unsigned n = dots->n; n; n--, dot++) {
    unsigned word = *dot->at, hue = dot->hue << dot->shift, mask = 7 << dot->shift;
    if (dot->lit) *dot->at = (word & ~mask) | hue;
    else if ((word & mask) == hue) *dot->at = word & ~mask;
  }
}

/* The buffer not shown, in WRITETHRU mode: black, and its line tables.  */
static void clear_buffer (void)
{
  uint16_t *fb = (uint16_t *)DISPLAY_FB;
  for (unsigned i = 0; i < 64 * 240; i++) fb[i] = 0;
  for (unsigned n = 0; n < 480; n++) {
    DISPLAY_BACKGROUND[n] = (uint16_t)(fb + 64 * (n / 2)) | DISPLAY_NO_TEXT;
    DISPLAY_LINEMODE[n] = DISPLAY_3BPP | DISPLAY_WIDTH (2);
  }
}

int main (void)
{
  /* All of it on the stack or the heap, below 0x8000: BLIT hides the rest.  */
  struct planet planets[PLANETS];
  struct planet *order[PLANETS];        /* nearest first */
  struct dots dots[2];                  /* this frame's and the last one's */
  uint16_t star[63];
  uint32_t seed = fructus_cycles () * 2 + 1;

  for (int d = SMALLEST; d <= LARGEST; d++) {
    make_pattern (star, d, 0);
    display_set_pattern (d - SMALLEST, star);
  }
  display_set_palette (DISPLAY_SPRITE_COLOUR (1), sprite_colours, sizeof sprite_colours);
  display_set_palette (DISPLAY_3BPP_PALETTE, trail_colours, sizeof trail_colours);

  /* Two blocks and not two a planet: the heap is in 256-byte pages.  */
  uint16_t **at = calloc (PLANETS * TRAIL, sizeof *at);
  uint8_t *shift = calloc (PLANETS * TRAIL, sizeof *shift);
  if (!at || !shift) return 1;
  for (unsigned i = 0; i < PLANETS; i++) {
    struct planet *planet = order[i] = &planets[i];
    planet->hue = 1 + i % HUES;
    planet->next = 0;
    planet->at = at + i * TRAIL;
    planet->shift = shift + i * TRAIL;
    new_planet (planet, &seed);
  }
  dots[0].n = dots[1].n = 0;

  /* B is shown at power-up.  Clear A, show it, and clear B.  */
  unsigned shown = 0;
  for (int i = 0; i < 2; i++) {
    set_mode (shown | DISPLAY_WRITETHRU);
    clear_buffer ();
    shown ^= DISPLAY_SHOW_A;
    set_mode (shown | DISPLAY_CPU);
    display_sync ();
  }

  int star_size = STAR_MAX;
  for (unsigned frame = 0; ; frame ^= 1) {
    struct dots *now = &dots[frame];
    now->n = 0;
    for (unsigned i = 0; i < PLANETS; i++) {
      move_planet (&planets[i], &seed);
      project (&planets[i]);
      leave_dot (&planets[i], now);
    }

    /* Nearest first: it changes little from frame to frame.  */
    for (unsigned i = 1; i < PLANETS; i++) {
      struct planet *planet = order[i];
      unsigned j = i;
      for (; j && order[j - 1]->p[2] > planet->p[2]; j--) order[j] = order[j - 1];
      order[j] = planet;
    }

    /* The pulsar pulses at random.  */
    unsigned pulse = random32 (&seed) >> 30;
    if (pulse == 0 && star_size < STAR_MAX) star_size++;
    if (pulse == 1 && star_size > 2) star_size--;
    make_pattern (star, star_size, 1);

    /* This buffer has not had the last frame's dots, nor this one's.  */
    set_mode (shown | DISPLAY_BLIT);
    draw_dots (&dots[frame ^ 1]);
    draw_dots (now);
    set_mode (shown | DISPLAY_CPU);

    display_vblank ();
    display_set_pattern (STAR_PATTERN, star);
    unsigned sprite = 0;
    int star_done = 0;
    for (unsigned i = 0; i <= PLANETS; i++) {
      if (!star_done && (i == PLANETS || order[i]->p[2] > 0)) {
        display_set_sprite (sprite++, 320 - star_size / 2, 240 - star_size / 2,
                            STAR_PATTERN, 0, 0, WHITE, 0);
        star_done = 1;
      }
      if (i == PLANETS) break;
      const struct planet *planet = order[i];
      if (planet->d)
        display_set_sprite (sprite, planet->x - (int)planet->d / 2,
                            planet->y - (int)planet->d / 2, planet->d - SMALLEST, 0,
                            planet->hue, WHITE, planet->hue + HUES);
      else
        display_set_sprite (sprite, 0, 480, 0, 0, 0, 0, 0);
      sprite++;
    }
    shown ^= DISPLAY_SHOW_A;
    set_mode (shown | DISPLAY_CPU);
    while (DISPLAY_STATUS & DISPLAY_VBLANK) ;   /* past the sync: they have changed */
  }
}

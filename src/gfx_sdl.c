/*
 * gfx_sdl.c - the C900 tile and text screen (c9gfx.h) in an SDL2 window.
 *
 * The canvas is drawn exactly as c9gfx.c draws the C900's 1024x800
 * monochrome bitmap: the same tile art at 2x, the same 8x16 font, the
 * same positions and rules. Under it is the desktop toolbar strip,
 * which gui.c draws through the overlay calls. SDL scales the canvas
 * to the window by whole multiples, with nearest-neighbour sampling, so
 * the 1-bit art stays crisp.
 *
 * The map view grows with the window. The scale is the largest whole
 * multiple at which the classic C900 canvas fits; whatever room is left
 * at that scale shows more squares, a whole tile at a time, up to the
 * 66 x 22 that Umoria draws. A window at the classic size (or smaller)
 * is the C900 screen, pixel for pixel.
 * MACMORIA_MAP=COLSxROWS fixes the map size instead (used by the tests).
 *
 * Zooming out (gx_zoom, Ctrl/Cmd and minus) uses a smaller whole scale
 * than that, so a high-DPI screen can show the whole 66 x 22 panel with
 * smaller tiles. A window smaller than the classic canvas is scaled
 * down smoothly, since dropping rows of pixels garbles the text.
 *
 * Copyright (C) 2026; GPL-3.0-or-later, like the Umoria sources.
 */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <SDL.h>
#include "c9gfx.h"

extern const int mm_ntiles;
extern const unsigned char mm_tiles[];
extern const unsigned char mm_font[];
void gui_overlay(void);		/* gui.c */

static SDL_Window *win;
static SDL_Renderer *ren;
static SDL_Texture *tex;
int gx_mapw = 24, gx_maph = 19, gx_tilepx = GX_TILE_MIN;
static int laid_tile = GX_TILE_MIN;	/* the tile size the texture is for */

static unsigned char fb[GX_H_MAX][GX_W_MAX];	/* 0 or 1; GX_W x GX_H used */
static Uint32 rgba[GX_H_MAX * GX_W_MAX];
static int fixed_map;		/* MACMORIA_MAP set: don't follow the window */
static int zoom_out;		/* scale steps below the largest that fits */
static int fixed_w = 24, fixed_h = 19;	/* the squares MACMORIA_MAP asked for */

static unsigned char mapt[GX_MAPH_MAX][GX_MAPW_MAX];
static char ptext[GX_PROWS][GX_PCOLS];
static char mtext[GX_MROWS][GX_MCOLS];
static char pgtext[GX_PGROWS][GX_PGCOLS];
static int pgmode;

/* the phosphor: white like the C900 monitor, or green or amber */
static const struct { const char *name; Uint32 ink; } tints[] = {
	{ "white", 0xFFE8E8E8u }, { "green", 0xFF33FF66u },
	{ "amber", 0xFFFFB000u },
};
#define NTINTS	(int)(sizeof tints / sizeof tints[0])
static int tint;
#define INK	(tints[tint].ink)
#define PAPER	0xFF000000u

/* ---------------------------------------------------------------- */
/* settings kept between games: the phosphor, the tile size and zoom */

char *mm_file();	/* sys.c */

static void load_settings(void)
{
	FILE *f = fopen(mm_file("settings"), "r");
	char k[32], v[32];
	int i;

	if (f == NULL)
		return;
	while (fscanf(f, "%31s %31s", k, v) == 2) {
		if (!strcmp(k, "tint"))
			for (i = 0; i < NTINTS; i++)
				if (!strcmp(v, tints[i].name))
					tint = i;
		if (!strcmp(k, "tile") && (atoi(v) == 32 || atoi(v) == 48 ||
		    atoi(v) == 64))
			gx_tilepx = atoi(v);
		if (!strcmp(k, "zoomout") && atoi(v) >= 0 && atoi(v) < 8)
			zoom_out = atoi(v);
	}
	fclose(f);
}

static void save_settings(void)
{
	FILE *f = fopen(mm_file("settings"), "w");

	if (f == NULL)
		return;
	fprintf(f, "tint %s\ntile %d\nzoomout %d\n", tints[tint].name,
	    gx_tilepx, zoom_out);
	fclose(f);
	if (getenv("MACMORIA_TRACE"))
		fprintf(stderr, "[settings] tint %s, tile %d, zoom out %d\n",
		    tints[tint].name, gx_tilepx, zoom_out);
}

void gx_tint(void)
{
	tint = (tint + 1) % NTINTS;
	save_settings();
	gx_present();
}

static int clamp(int v, int lo, int hi)
{
	return v < lo ? lo : v > hi ? hi : v;
}

/* the largest whole scale at which the classic canvas fits w x h */
static int fit_scale(int w, int h)
{
	int s = 1;

	while (GX_CLASSIC_W * (s + 1) <= w && GX_CLASSIC_H * (s + 1) <= h)
		s++;
	return s;
}

/* the map size that fills w x h canvas pixels */
static void map_for(int w, int h, int *mw, int *mh)
{
	*mw = clamp((w - GX_PANEL_W) / GX_TILE, GX_MAPW_MIN, GX_MAPW_LIM);
	*mh = clamp((h - GX_LOWER_H - GX_BAR_H) / GX_TILE,
	    GX_MAPH_MIN, GX_MAPH_MAX);
}

/* use a mw x mh map; returns 0, or -1 if the texture can't be made */
static int set_map(int mw, int mh)
{
	if (tex != NULL && mw == gx_mapw && mh == gx_maph &&
	    laid_tile == gx_tilepx)
		return 0;
	gx_mapw = mw;
	gx_maph = mh;
	laid_tile = gx_tilepx;
	memset(mapt, 0, sizeof mapt);
	if (ren == NULL)
		return 0;
	if (tex)
		SDL_DestroyTexture(tex);
	tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888,
	    SDL_TEXTUREACCESS_STREAMING, GX_W, GX_H);
	SDL_RenderSetLogicalSize(ren, GX_W, GX_H);
	return tex == NULL ? -1 : 0;
}

/* after the window changes size: show as many squares as now fit */
static void relayout(void)
{
	int ow, oh, s, mw, mh;

	if (fixed_map || SDL_GetRendererOutputSize(ren, &ow, &oh) != 0)
		return;
	s = fit_scale(ow, oh) - zoom_out;
	if (s < 1)
		s = 1;
	map_for(ow / s, oh / s, &mw, &mh);
	if (mw == gx_mapw && mh == gx_maph && laid_tile == gx_tilepx)
		return;
	if (set_map(mw, mh) < 0) {
		/* no texture that big: stay at the C900 size from now on */
		fixed_map = 1;
		set_map(GX_MAPW_MIN, GX_MAPH_MIN);
	}
	io_repaint();
}

int gx_open(void)
{
	SDL_DisplayMode dm;
	int scale = 1, mw = GX_MAPW_MIN, mh = GX_MAPH_MIN, ew, eh;
	int room_w = 1 << 15, room_h = 1 << 15;	/* the desktop, less margins */
	const char *e = getenv("MACMORIA_MAP");

	SDL_SetMainReady();
	if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS) != 0)
		return -1;
	SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "nearest");
	load_settings();
	if (SDL_GetDesktopDisplayMode(0, &dm) == 0) {
		room_w = dm.w - 64;
		room_h = dm.h - 96;
	}
	if (e != NULL && sscanf(e, "%dx%d", &ew, &eh) == 2) {
		fixed_map = 1;
		mw = fixed_w = clamp(ew, GX_MAPW_MIN, GX_MAPW_MAX);
		mh = fixed_h = clamp(eh, GX_MAPH_MIN, GX_MAPH_MAX);
	} else if (room_w < (1 << 15)) {
		/* as big a window as the desktop has room for */
		scale = fit_scale(room_w, room_h) - zoom_out;
		if (scale < 1)
			scale = 1;
		map_for(room_w / scale, room_h / scale, &mw, &mh);
	}
	gx_mapw = mw = clamp(mw, GX_MAPW_MIN, GX_MAPW_LIM);
	gx_maph = mh = clamp(mh, GX_MAPH_MIN, GX_MAPH_MAX);
	win = SDL_CreateWindow("MacMoria", SDL_WINDOWPOS_CENTERED,
	    SDL_WINDOWPOS_CENTERED, GX_W * scale, GX_H * scale,
	    SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
	if (win == NULL)
		return -1;
	ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_PRESENTVSYNC);
	if (ren == NULL)
		ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_SOFTWARE);
	if (ren == NULL)
		return -1;
	SDL_RenderSetIntegerScale(ren, SDL_TRUE);
	/* no smaller than the C900 screen, where the desktop has room */
	SDL_SetWindowMinimumSize(win,
	    GX_CLASSIC_W <= room_w ? GX_CLASSIC_W : GX_CLASSIC_W / 2,
	    GX_CLASSIC_H <= room_h ? GX_CLASSIC_H : GX_CLASSIC_H / 2);
	if (set_map(mw, mh) < 0) {
		/* no texture that big (an old GPU): the C900 size, fixed */
		fixed_map = 1;
		if (set_map(GX_MAPW_MIN, GX_MAPH_MIN) < 0)
			return -1;
		SDL_SetWindowSize(win, GX_W * scale, GX_H * scale);
	}
	SDL_StartTextInput();
	gx_clrpanel();
	gx_clrmsg();
	return 0;
}

void gx_close(void)
{
	if (tex) SDL_DestroyTexture(tex);
	if (ren) SDL_DestroyRenderer(ren);
	if (win) SDL_DestroyWindow(win);
	tex = NULL; ren = NULL; win = NULL;
	SDL_Quit();
}

/* one ladder of sizes: zooming in first undoes any zoom out, then makes
 * the tiles bigger (3x, 4x art) with the text as it is; zooming out
 * first makes them smaller again, then uses a smaller whole scale for
 * everything, to show more of the map */
void gx_zoom(int d)
{
	int ow, oh, s;

	if (ren == NULL || SDL_GetRendererOutputSize(ren, &ow, &oh) != 0)
		return;
	s = fit_scale(ow, oh);
	if (d == 0) {
		zoom_out = 0;
		gx_tilepx = GX_TILE_MIN;
	} else if (d > 0) {
		if (zoom_out > 0)
			zoom_out--;
		else if (gx_tilepx < GX_TILE_MAX)
			gx_tilepx += 16;
	} else {
		if (gx_tilepx > GX_TILE_MIN)
			gx_tilepx -= 16;
		else if (zoom_out < s - 1)
			zoom_out++;
	}
	/* a fixed map keeps its squares; only the tiles change */
	if (fixed_map && set_map(clamp(fixed_w, GX_MAPW_MIN, GX_MAPW_LIM),
	    clamp(fixed_h, GX_MAPH_MIN, GX_MAPH_MAX)) < 0) {
		gx_tilepx = GX_TILE_MIN;	/* no texture that big */
		set_map(clamp(fixed_w, GX_MAPW_MIN, GX_MAPW_LIM),
		    clamp(fixed_h, GX_MAPH_MIN, GX_MAPH_MAX));
	}
	save_settings();
	io_repaint();
	gx_present();
}

void gx_toggle_fullscreen(void)
{
	Uint32 f = SDL_GetWindowFlags(win);

	SDL_SetWindowFullscreen(win,
	    (f & SDL_WINDOW_FULLSCREEN_DESKTOP) ? 0 : SDL_WINDOW_FULLSCREEN_DESKTOP);
}

void gx_resize_window(int w, int h)
{
	SDL_SetWindowSize(win, w, h);
}

void gx_redraw(void) { }

void gx_tile(int x, int y, int t)
{
	if (x >= 0 && y >= 0 && x < GX_MAPW && y < GX_MAPH)
		mapt[y][x] = (unsigned char)t;
}

static void puttext(char *line, int cols, int col, const char *s)
{
	while (*s && col < cols)
		line[col++] = *s++;
}

void gx_panel(int row, int col, const char *s)
{
	if (row >= 0 && row < GX_PROWS)
		puttext(ptext[row], GX_PCOLS, col, s);
}

void gx_msg(int row, int col, const char *s)
{
	if (row >= 0 && row < GX_MROWS)
		puttext(mtext[row], GX_MCOLS, col, s);
}

void gx_clrpanel(void)
{
	memset(ptext, ' ', sizeof ptext);
}

void gx_clrmsg(void)
{
	memset(mtext, ' ', sizeof mtext);
}

void gx_page(int on)
{
	if (on != pgmode && on)
		memset(pgtext, ' ', sizeof pgtext);
	pgmode = on;
}

void gx_ptext(int row, int col, const char *s)
{
	if (row >= 0 && row < GX_PGROWS)
		puttext(pgtext[row], GX_PGCOLS, col, s);
}

/* ---------------------------------------------------------------- */
/* drawing on the canvas                                             */

void gx_fill(int x, int y, int w, int h, int v)
{
	int i, j;

	for (j = y; j < y + h; j++)
		if (j >= 0 && j < GX_H)
			for (i = x; i < x + w; i++)
				if (i >= 0 && i < GX_W)
					fb[j][i] = (unsigned char)v;
}

void gx_xor(int x, int y, int w, int h)
{
	int i, j;

	for (j = y; j < y + h; j++)
		if (j >= 0 && j < GX_H)
			for (i = x; i < x + w; i++)
				if (i >= 0 && i < GX_W)
					fb[j][i] ^= 1;
}

void gx_frame(int x, int y, int w, int h)
{
	gx_fill(x, y, w, 1, 1);
	gx_fill(x, y + h - 1, w, 1, 1);
	gx_fill(x, y, 1, h, 1);
	gx_fill(x + w - 1, y, 1, h, 1);
}

static void glyph(int x, int y, int ch)
{
	int c = ch & 0x7F, gy, b, v;

	if (c < 32 || c > 126)
		c = ' ';
	for (gy = 0; gy < 16; gy++) {
		v = mm_font[(c - 32) * 16 + gy];
		if (ch & GX_INVERSE)
			v ^= 0xFF;
		if (y + gy < 0 || y + gy >= GX_H)
			continue;
		for (b = 0; b < 8; b++)
			if (x + b >= 0 && x + b < GX_W)
				fb[y + gy][x + b] = (v >> (7 - b)) & 1;
	}
}

void gx_text(int x, int y, const char *s, int inverse)
{
	for (; *s; s++, x += 8)
		glyph(x, y, (unsigned char)*s | (inverse ? GX_INVERSE : 0));
}

static void textrow(int x, int y, const char *t, int n)
{
	int i;

	for (i = 0; i < n; i++)
		glyph(x + 8 * i, y, (unsigned char)t[i]);
}

static void tile(int tx, int ty, int t)
{
	const unsigned char *a;
	int row, bit, v, i, j, k = GX_TILE / 16;	/* 2x on the C900 */
	int x0 = tx * GX_TILE, y0 = ty * GX_TILE;

	if ((t & 0x7F) >= mm_ntiles)
		t = 0;
	a = &mm_tiles[(t & 0x7F) * 32];
	for (row = 0; row < 16; row++) {
		v = (a[2 * row] << 8) | a[2 * row + 1];
		for (bit = 0; bit < 16; bit++) {
			unsigned char p = (v >> (15 - bit)) & 1;
			int x = x0 + k * bit, y = y0 + k * row;

			for (j = 0; j < k; j++)
				for (i = 0; i < k; i++)
					fb[y + j][x + i] = p;
		}
	}
}

/* the C900 screen, as c9gfx.c's band() draws it */
static void c900(void)
{
	int r, x, y;

	for (r = 0; r < GX_H; r++)
		memset(fb[r], 0, GX_W);
	if (pgmode) {
		for (r = 0; r < GX_PGROWS; r++)
			textrow(GX_PG_X, GX_PG_Y + r * GX_PG_PITCH,
			    pgtext[r], GX_PGCOLS);
	} else {
		for (y = 0; y < GX_MAPH; y++)
			for (x = 0; x < GX_MAPW; x++)
				tile(x, y, mapt[y][x]);
	}
	gx_fill(GX_MAP_PX_W + 4, 0, 2, GX_MAP_PX_H, 1);	/* panel rule */
	for (r = 0; r < GX_PROWS; r++)
		if (GX_PANEL_Y + r * GX_ROW_PITCH + 16 <= GX_MAP_PX_H)
			textrow(GX_PANEL_X, GX_PANEL_Y + r * GX_ROW_PITCH,
			    ptext[r], GX_PCOLS);
	gx_fill(0, GX_MAP_PX_H + 4, GX_W, 2, 1);	/* message rule */
	for (r = 0; r < GX_MROWS; r++)
		textrow(0, GX_MSG_Y + r * GX_ROW_PITCH, mtext[r], GX_MCOLS);
}

void gx_present(void)
{
	int i, j, ow, oh;

	if (ren == NULL)
		return;
	relayout();
	if (tex == NULL)
		return;
	/* whole multiples when the window is big enough, else fit it,
	 * smoothly: nearest-neighbour shrinking drops rows of the font */
	if (SDL_GetRendererOutputSize(ren, &ow, &oh) == 0) {
		int fits = ow >= GX_W && oh >= GX_H;

		SDL_RenderSetIntegerScale(ren, fits ? SDL_TRUE : SDL_FALSE);
		SDL_SetTextureScaleMode(tex,
		    fits ? SDL_ScaleModeNearest : SDL_ScaleModeLinear);
	}
	c900();
	gui_overlay();
	for (j = 0; j < GX_H; j++)
		for (i = 0; i < GX_W; i++)
			rgba[j * GX_W + i] = fb[j][i] ? INK : PAPER;
	SDL_UpdateTexture(tex, NULL, rgba, GX_W * 4);
	SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
	SDL_RenderClear(ren);
	SDL_RenderCopy(ren, tex, NULL, NULL);
	SDL_RenderPresent(ren);
}

void gx_flush(void)
{
	gx_present();
}

/* the canvas as a PGM picture, for the scripted tests (gui.c) */
int gx_save(const char *path)
{
	FILE *f = fopen(path, "wb");
	int i, j;

	if (f == NULL)
		return -1;
	c900();
	gui_overlay();
	fprintf(f, "P5\n%d %d\n255\n", GX_W, GX_H);
	for (j = 0; j < GX_H; j++)
		for (i = 0; i < GX_W; i++)
			fputc(fb[j][i] ? 232 : 0, f);
	fclose(f);
	return 0;
}

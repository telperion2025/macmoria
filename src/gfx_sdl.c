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
 * Copyright (C) 2026; GPL-3.0-or-later, like the Umoria sources.
 */
#include <stdio.h>
#include <string.h>
#include <SDL.h>
#include "c9gfx.h"

extern const int mm_ntiles;
extern const unsigned char mm_tiles[];
extern const unsigned char mm_font[];
void gui_overlay(void);		/* gui.c */

static SDL_Window *win;
static SDL_Renderer *ren;
static SDL_Texture *tex;
static unsigned char fb[GX_H][GX_W];	/* 0 or 1 */
static Uint32 rgba[GX_H * GX_W];

static unsigned char mapt[GX_MAPH][GX_MAPW];
static char ptext[GX_PROWS][GX_PCOLS];
static char mtext[GX_MROWS][GX_MCOLS];
static char pgtext[GX_PGROWS][GX_PGCOLS];
static int pgmode;

/* white phosphor on black, like the C900 monitor */
#define INK	0xFFE8E8E8u
#define PAPER	0xFF000000u

int gx_open(void)
{
	SDL_DisplayMode dm;
	int scale = 1, r, c;

	SDL_SetMainReady();
	if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS) != 0)
		return -1;
	SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "nearest");
	if (SDL_GetDesktopDisplayMode(0, &dm) == 0)
		while (GX_W * (scale + 1) <= dm.w - 64 &&
		    GX_H * (scale + 1) <= dm.h - 96)
			scale++;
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
	SDL_RenderSetLogicalSize(ren, GX_W, GX_H);
	SDL_RenderSetIntegerScale(ren, SDL_TRUE);
	SDL_SetWindowMinimumSize(win, GX_W / 2, GX_H / 2);
	tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888,
	    SDL_TEXTUREACCESS_STREAMING, GX_W, GX_H);
	if (tex == NULL)
		return -1;
	SDL_StartTextInput();
	gx_clrpanel();
	gx_clrmsg();
	for (r = 0; r < GX_MAPH; r++)
		for (c = 0; c < GX_MAPW; c++)
			mapt[r][c] = 0;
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

void gx_toggle_fullscreen(void)
{
	Uint32 f = SDL_GetWindowFlags(win);

	SDL_SetWindowFullscreen(win,
	    (f & SDL_WINDOW_FULLSCREEN_DESKTOP) ? 0 : SDL_WINDOW_FULLSCREEN_DESKTOP);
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
	int row, bit, v, x0 = tx * GX_TILE, y0 = ty * GX_TILE;

	if ((t & 0x7F) >= mm_ntiles)
		t = 0;
	a = &mm_tiles[(t & 0x7F) * 32];
	for (row = 0; row < 16; row++) {
		v = (a[2 * row] << 8) | a[2 * row + 1];
		for (bit = 0; bit < 16; bit++) {
			unsigned char p = (v >> (15 - bit)) & 1;
			int x = x0 + 2 * bit, y = y0 + 2 * row;
			fb[y][x] = fb[y][x + 1] = p;
			fb[y + 1][x] = fb[y + 1][x + 1] = p;
		}
	}
}

/* the C900 screen, as c9gfx.c's band() draws it */
static void c900(void)
{
	int r, x, y;

	memset(fb, 0, sizeof fb);
	if (pgmode) {
		for (r = 0; r < GX_PGROWS; r++)
			textrow(GX_PG_X, GX_PG_Y + r * GX_PG_PITCH,
			    pgtext[r], GX_PGCOLS);
	} else {
		for (y = 0; y < GX_MAPH; y++)
			for (x = 0; x < GX_MAPW; x++)
				tile(x, y, mapt[y][x]);
	}
	gx_fill(772, 0, 2, GX_MAP_PX_H, 1);		/* panel rule */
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
	int i;
	const unsigned char *p = &fb[0][0];

	int ow, oh;

	if (ren == NULL)
		return;
	/* whole multiples when the window is big enough, else fit it */
	if (SDL_GetRendererOutputSize(ren, &ow, &oh) == 0)
		SDL_RenderSetIntegerScale(ren,
		    (ow >= GX_W && oh >= GX_H) ? SDL_TRUE : SDL_FALSE);
	c900();
	gui_overlay();
	for (i = 0; i < GX_W * GX_H; i++)
		rgba[i] = p[i] ? INK : PAPER;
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
	int i;

	if (f == NULL)
		return -1;
	c900();
	gui_overlay();
	fprintf(f, "P5\n%d %d\n255\n", GX_W, GX_H);
	for (i = 0; i < GX_W * GX_H; i++)
		fputc((&fb[0][0])[i] ? 232 : 0, f);
	fclose(f);
	return 0;
}

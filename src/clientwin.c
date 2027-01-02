/* Skippy-xd
 *
 * Copyright (C) 2004 Hyriand <hyriand@thegraveyard.org>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 */

#include "skippy.h"
#include <strings.h>
#include <locale.h>

#define INTERSECTS(x1, y1, w1, h1, x2, y2, w2, h2) \
	(((x1 >= x2 && x1 < (x2 + w2)) || (x2 >= x1 && x2 < (x1 + w1))) && \
	 ((y1 >= y2 && y1 < (y2 + h2)) || (y2 >= y1 && y2 < (y1 + h1))))

static int
clientwin_action(ClientWin *cw, enum cliop action);

int
clientwin_cmp_func(dlist *l, void *data) {
	ClientWin *cw = (ClientWin *) l->data;
	return cw->src.window == (Window) data
		|| cw->wid_client == (Window) data
		|| cw == (ClientWin *) data;
}

void XRoundedRectTint(session_t *ps,
		Picture dst,
		XRenderColor *tint,
		int x, int y,
		int w, int h,
		int radius);

void clientwin_round_corners(ClientWin *cw);

static void
clientwin_render_desktop_cover_tint_border(ClientWin *cover, ClientWin *cw,
		XRenderColor *tint, int border)
{
	MainWin *mw = cover->mainwin;
	session_t *ps = mw->ps;

	if (!tint || !tint->alpha || border <= 0 || !cw->mapped || !cover->destination)
		return;

	int x = cw->mini.x - border - cover->src.x + mw->x - ps->o.leftFrameBorder;
	int y = cw->mini.y - border - cover->src.y + mw->y - ps->o.topFrameBorder;
	int w = cw->mini.width + border * 2 - ps->o.leftFrameBorder;
	int h = cw->mini.height + border * 2 - ps->o.topFrameBorder;
	if (x >= cover->mini.width || y >= cover->mini.height || x + w <= 0 || y + h <= 0)
		return;

	XRenderTintBorder(ps, cover->mini.window, cover->destination, tint,
			x, y, cw->mini.width, cw->mini.height, border,
			ps->o.cornerRadius * mw->multiplier);
}

static void
clientwin_render_desktop_cover_tint_borders(ClientWin *cover)
{
	MainWin *mw = cover->mainwin;
	session_t *ps = mw->ps;
	XRenderColor *focus_tint = ps->o.multiselect?
			&mw->multiselectTint : &mw->highlightTint;

	if (ps->o.highlight_tintBorder <= 0)
		return;

	foreach_dlist (mw->clients) {
		ClientWin *cw = iter->data;
		if (cw->focused)
			clientwin_render_desktop_cover_tint_border(cover, cw,
					focus_tint, ps->o.highlight_tintBorder);
		if (cw->multiselect)
			clientwin_render_desktop_cover_tint_border(cover, cw,
					&mw->highlightTint, ps->o.highlight_tintBorder);
	}

	foreach_dlist (mw->dminis) {
		ClientWin *cw = iter->data;
		if (cw->focused)
			clientwin_render_desktop_cover_tint_border(cover, cw,
					focus_tint, ps->o.highlight_tintBorder);
		if (cw->multiselect)
			clientwin_render_desktop_cover_tint_border(cover, cw,
					&mw->highlightTint, ps->o.highlight_tintBorder);
	}
}

int
clientwin_validate_panel(dlist *l, void *data) {
	ClientWin *cw = l->data;
	session_t *ps = cw->mainwin->ps;
	cw->paneltype = wm_identify_panel(ps, cw->wid_client);
	// Exclude only the requested dock from both the captured background
	// and the interactive panel list. Leave the actual dock untouched.
	const char *excluded = getenv("SKIPPY_SKIP_DOCK_CLASS");
	if (excluded && *excluded && cw->paneltype == WINTYPE_PANEL) {
		XClassHint hint = {0};
		if (XGetClassHint(ps->dpy, cw->wid_client, &hint)) {
			bool skip = hint.res_class && !strcasecmp(hint.res_class, excluded);
			if (getenv("SKIPPY_TIMING"))
				fprintf(stderr, "dock %s %s\n", hint.res_class ? hint.res_class : "?",
						skip ? "excluded" : "kept");
			if (hint.res_name) XFree(hint.res_name);
			if (hint.res_class) XFree(hint.res_class);
			if (skip) return false;
		}
	}
	return cw->paneltype == WINTYPE_PANEL? ps->o.panel_show:
			cw->paneltype == WINTYPE_DESKTOP? ps->o.panel_show_desktop:
			0;
}

int
clientwin_filter_func(dlist *l, void *data) {
	ClientWin *cw = l->data;
	MainWin *mw = cw->mainwin;
	session_t *ps = mw->ps;

#ifdef CFG_XINERAMA
	if (mw->xin_active && !INTERSECTS(
			cw->src0.x, cw->src0.y, cw->src0.width, cw->src0.height,
			mw->xin_active->x_org, mw->xin_active->y_org,
			mw->xin_active->width, mw->xin_active->height))
		return false;
#endif

	CARD32 current_desktop = (*(CARD32 *)data);
	CARD32 w_desktop = wm_get_window_desktop(ps, cw->wid_client);
	bool filtered_in = true;

	if (ps->o.desktops == NULL) {
		if (w_desktop != -1) {
			if (ps->o.mode == PROGMODE_PAGING)
				filtered_in = true;
			else
				filtered_in = w_desktop == current_desktop;
		}
	}
	else {
		bool filter_matched = false;
		bool matched_any_rule = false;
		bool has_positive_rule = false;

		// Sticky windows always shown
		if (w_desktop == (CARD32) -1)
			return wm_validate_window(mw->ps, cw->wid_client);

		const char *str = ps->o.desktops;
		int len = strlen(str);
		int anchor = 0;

		for (int i = 0; i <= len; i++) {
			if (str[i] == ',' || str[i] == '\0') {
				int token_len = i - anchor;
				bool negate = false;
				int start = anchor;

				if (str[start] == '!') {
					negate = true;
					start++;
					token_len--;
				}
				else
					has_positive_rule = true;

				char buffer[32];
				if (token_len >= (int)sizeof(buffer))
					token_len = sizeof(buffer) - 1;

				memcpy(buffer, str + start, token_len);
				buffer[token_len] = '\0';

				int desktop = atoi(buffer);

				bool rule_matches =
					(desktop == -1) ||
					(w_desktop == (CARD32)desktop);

				if (rule_matches) {
					matched_any_rule = true;
					filter_matched = !negate;
				}
				anchor = i + 1;
			}
		}

		filtered_in = matched_any_rule? filter_matched: !has_positive_rule;
	}

	if (filtered_in)
		return wm_validate_window(mw->ps, cw->wid_client);
	else
		return false;
}

int
clientwin_check_group_leader_func(dlist *l, void *data)
{
	ClientWin *cw = (ClientWin *)l->data;
	return wm_get_group_leader(cw->mainwin->ps->dpy, cw->wid_client) == *((Window*)data);
}

ClientWin *
clientwin_create(MainWin *mw, Window client, Window frame) {
	session_t *ps = mw->ps;
	ClientWin *cw = NULL;

	cw = smalloc(1, ClientWin);
	{
		static const ClientWin CLIENTWT_DEF = CLIENTWT_INIT;
		memcpy(cw, &CLIENTWT_DEF, sizeof(ClientWin));
	}

    cw->slots = 0;
	cw->mainwin = mw;
	cw->wid_client = client;
	cw->origin = None;
	cw->destination = None;
	cw->shadow = None;
	cw->pixmap = None;
	cw->cpixmap = None;

	if (ps->o.includeFrame)
		cw->src.window = frame ? frame : wm_find_frame(ps, client);
	if (!cw->src.window)
		cw->src.window = client;
	cw->mini.format = mw->format;

	{
		XSetWindowAttributes sattr = {
			.border_pixel = 0,
			.background_pixel = 0,
			.colormap = mw->colormap,
			.event_mask = ButtonPressMask | ButtonReleaseMask | KeyPressMask
				| KeyReleaseMask | PointerMotionMask | PropertyChangeMask | FocusChangeMask,
			.override_redirect = !ps->o.pseudoTrans,
		};
		cw->mini.window = XCreateWindow(ps->dpy,
				ps->o.pseudoTrans ? mw->window : ps->root,
				ps->o.pseudoTrans ? mw->x : 0, ps->o.pseudoTrans ? mw->y : 0,
				1, 1, 0,
				mw->depth, InputOutput, mw->visual,
				CWColormap | CWBackPixel | CWBorderPixel | CWEventMask | CWOverrideRedirect, &sattr);
	}
	if (!cw->mini.window)
		goto clientwin_create_err;

	{
		static const char *PREFIX = "skippy-xd preview window ";
		const int len = strlen(PREFIX) + 20;
		char *str = allocchk(malloc(len));
		snprintf(str, len, "%s%#010lx", PREFIX, cw->src.window);
		wm_wid_set_info(cw->mainwin->ps, cw->mini.window, str, None);
		free(str);
	}

	// Listen to events on the window. We don't want to miss any changes so
	// this is to be done as early as possible
	//XSelectInput(cw->mainwin->ps->dpy, cw->src.window, SubstructureNotifyMask | StructureNotifyMask);

	return cw;

clientwin_create_err:
	if (cw)
		clientwin_destroy(cw, False);

	return NULL;
}

client_disp_mode_t
clientwin_get_disp_mode(session_t *ps, ClientWin *cw, bool isViewable) {
	for (client_disp_mode_t *p = ps->o.clientDisplayModes; *p; p++) {
		switch (*p) {
			case CLIDISP_THUMBNAIL_ICON:
				if (isViewable && cw->origin && cw->icon_pict)
					return *p;
				break;
			case CLIDISP_THUMBNAIL:
				if (isViewable && cw->origin)
					return *p;
				break;
			case CLIDISP_ZOMBIE_ICON:
				if (cw->shadow && cw->icon_pict != NULL)
					return *p;
				break;
			case CLIDISP_ZOMBIE:
				if (cw->shadow) return *p;
				break;
			case CLIDISP_ICON:
				if (cw->icon_pict) return *p;
				break;
			case CLIDISP_FILLED:
			case CLIDISP_NONE:
				return *p;
			case CLIDISP_DESKTOP:
				return *p;
		}
	}

	return CLIDISP_NONE;
}

bool
clientwin_update(ClientWin *cw) {
	session_t *ps = cw->mainwin->ps;

	XWindowAttributes wattr = { };
	XGetWindowAttributes(ps->dpy, cw->src.window, &wattr);

	// wm_find_frame returns a direct child of the root.
	if (ps->o.includeFrame && wattr.width && wattr.height && wattr.root == ps->root) {
		cw->src.x = wattr.x;
		cw->src.y = wattr.y;
	} else {
		Window tmpwin = None;
		XTranslateCoordinates(ps->dpy, cw->src.window, wattr.root,
				-wattr.border_width, -wattr.border_width,
				&cw->src.x, &cw->src.y, &tmpwin);

		if (wattr.width == 0 && wattr.height == 0) {
			XGetWindowAttributes(ps->dpy, cw->wid_client, &wattr);
			XTranslateCoordinates(ps->dpy, cw->wid_client, wattr.root,
					-wattr.border_width, -wattr.border_width,
					&cw->src.x, &cw->src.y, &tmpwin);
		}
	}

	cw->src.width = wattr.width;
	cw->src.height = wattr.height;
	cw->x = cw->src0.x = cw->src.x;
	cw->y = cw->src0.y = cw->src.y;
	cw->src0.width = cw->src.width;
	cw->src0.height = cw->src.height;

	return true;
}

static void load_icons(ClientWin *cw)
{
	session_t *ps = cw->mainwin->ps;
	// Get window icon
	if (cw->icon_pict)
		free_pictw(ps, &cw->icon_pict);
	cw->icon_pict = simg_load_icon(ps, cw->wid_client, ps->o.iconSize);
	// Fetch and scale a shared icon just once when both sizes match.
	// Keep distinct fallback images and independent picture lifetimes.
	if (cw->icon_pict_filler)
		free_pictw(ps, &cw->icon_pict_filler);
	if (ps->o.iconSize == ps->o.fillerIconSize)
		cw->icon_pict_filler = clone_pictw(ps, cw->icon_pict);
	else
		cw->icon_pict_filler = simg_load_icon(ps, cw->wid_client, ps->o.fillerIconSize);
	if (!cw->icon_pict && ps->o.iconDefault)
		cw->icon_pict = clone_pictw(ps, ps->o.iconDefault);
	if (!cw->icon_pict_filler && ps->o.iconFiller)
		cw->icon_pict_filler = clone_pictw(ps, ps->o.iconFiller);

}

void clientwin_finish_icon(ClientWin *cw)
{
	if (!cw->icon_pending) return;
	cw->icon_pending = false;
	session_t *ps = cw->mainwin->ps;
	if (ps->o.clientDisplayModes[0] != CLIDISP_THUMBNAIL_ICON) return;
	load_icons(cw);
	cw->mode = clientwin_get_disp_mode(ps, cw, !cw->zombie);
}

bool
clientwin_update3(ClientWin *cw) {
	session_t *ps = cw->mainwin->ps;

	clientwin_free_res2(ps, cw);

	XWindowAttributes wattr = { };
	if (cw->visible_visual) {
		wattr.visual = cw->visible_visual;
		wattr.map_state = IsViewable;
		cw->visible_visual = NULL;
	} else XGetWindowAttributes(ps->dpy, cw->src.window, &wattr);
	bool isViewable = wattr.map_state == IsViewable;

	cw->zombie = !isViewable;

	cw->src.format = XRenderFindVisualFormat(ps->dpy, wattr.visual);

	if (ps->o.tooltip_show && !cw->tooltip)
		cw->tooltip = tooltip_create(cw->mainwin);

	if (isViewable) {
		static XRenderPictureAttributes pa = { .subwindow_mode = IncludeInferiors };

		if (cw->origin)
			free_picture(ps, &cw->origin);
		cw->origin = XRenderCreatePicture(ps->dpy,
				cw->src.window, cw->src.format, CPSubwindowMode, &pa);
		XRenderSetPictureFilter(ps->dpy, cw->origin, FilterBest, 0, 0);

		if (!cw->redirected) {
			XCompositeRedirectWindow(ps->dpy, cw->src.window,
					CompositeRedirectAutomatic);
			cw->redirected = true;
		}

		if (cw->cpixmap)
			free_pixmap(ps, &cw->cpixmap);
		cw->cpixmap = XCompositeNameWindowPixmap(ps->dpy, cw->src.window);

		if (cw->shadow)
			free_picture(ps, &cw->shadow);
		cw->shadow = XRenderCreatePicture(ps->dpy,
			cw->cpixmap, cw->src.format, CPSubwindowMode, &pa);
		XRenderSetPictureFilter(ps->dpy, cw->shadow, FilterBest, 0, 0);
	}

	else if (!cw->shadow && cw->paneltype == WINTYPE_WINDOW) {
		Display *d = ps->dpy;
		const char *owners[] = {"_DEQ_SKIPPY_BUTTON_V1", "_DEQ_SKIPPY_FRAME_CACHE_V1"};
		Atom cache = XInternAtom(d, "_DEQ_MINIMIZED_FRAMES", True);
		for (int k = 0; cache && !cw->shadow && k < 2; ++k) {
			Window owner = XGetSelectionOwner(d, XInternAtom(d, owners[k], False));
			if (!owner) continue;
			winprop_t list = wid_get_prop(ps, owner, cache, 512, XA_CARDINAL, 32);
			for (unsigned long i = 0; i+1 < list.nitems; i += 2) {
				if (list.data32[i] != cw->src.window) continue;
				Pixmap saved = list.data32[i+1];
				Window root;
				int x, y;
				unsigned w, h, b, depth;
				if (XGetGeometry(d, saved, &root, &x, &y, &w, &h, &b, &depth) &&
						w == wattr.width && h == wattr.height && depth == wattr.depth) {
					if (getenv("SKIPPY_TIMING"))
							fprintf(stderr, "minimized cache hit %lx %s\n", cw->wid_client, owners[k]);
						cw->shadow = XRenderCreatePicture(d, saved, cw->src.format, 0, NULL);
					XRenderSetPictureFilter(d, cw->shadow, FilterBest, NULL, 0);
				}
				break;
			}
			free_winprop(&list);
		}
	}

	// Visible thumbnails do not draw icons until the interactive mosaic.
	cw->icon_pending = isViewable && cw->origin && cw->paneltype == WINTYPE_WINDOW &&
			!cw->mainwin->mapped && !ps->o.runAsDaemon && ps->o.pseudoTrans &&
			ps->o.mode == PROGMODE_EXPOSE && ps->o.animationDuration > 0 &&
			getenv("SKIPPY_PRESENT");
	if (!cw->icon_pending) load_icons(cw);

	// modes are CLIDISP_THUMBNAIL_ICON, CLIDISP_THUMBNAIL, CLIDISP_ZOMBIE,
	// CLIDISP_ZOMBIE_ICON, CLIDISP_ICON, CLIDISP_FILLED, CLIDISP_NONE
	// if we ever got a thumbnail for the window,
	// the mode for that window always will be thumbnail
	cw->mode = clientwin_get_disp_mode(ps, cw, isViewable);
	printfdf(false, "(): (%#010lx): %d", cw->wid_client, cw->mode);

	return true;
}

static inline bool
clientwin_update2_desktop(session_t *ps, MainWin *mw, ClientWin *cw) {
	if (cw->pict_filled)
		free_pictw(ps, &cw->pict_filled);
	cw->pict_filled = simg_postprocess(ps,
			clone_pictw(ps, ps->o.fillSpec.img),
			ps->o.fillSpec.mode,
			1, 1,
			ps->o.fillSpec.alg, ps->o.fillSpec.valg,
			&ps->o.fillSpec.c);
	return cw->pict_filled;
}

// Rasterize the caption once per overview, including its one-pixel frame.
static const XRenderColor minimize_blue = {0x9898, 0xcaca, 0xffff, 0xffff};

static void
prepare_minimized_label(MainWin *mw)
{
	if (mw->minimized_label || mw->minimized_width) return;
	mw->minimized_width = -1;
	Display *d = mw->ps->dpy;
	const char *lang = getenv("LANGUAGE");
	if (!lang || !*lang) lang = getenv("LC_ALL");
	if (!lang || !*lang) lang = getenv("LC_MESSAGES");
	if (!lang || !*lang) lang = getenv("LANG");
	const FcChar8 *text = (const FcChar8 *)(lang && !strncasecmp(lang, "es", 2) && (!lang[2] || strchr("_:.-", lang[2]))
			? "Minimizado" : "Minimized");
	int len = strlen((const char *)text);
	XftFont *font = XftFontOpenName(d, DefaultScreen(d), "sans:bold:pixelsize=14");
	if (!font) return;
	XGlyphInfo ext;
	XftTextExtentsUtf8(d, font, text, len, &ext);
	int w = ext.xOff + 22, h = font->ascent + font->descent + 10;
	Pixmap pix = XCreatePixmap(d, mw->window, w, h, mw->depth);
	XftDraw *draw = XftDrawCreate(d, pix, mw->visual, mw->colormap);
	XftColor color;
	if (draw && XftColorAllocValue(d, mw->visual, mw->colormap, &minimize_blue, &color)) {
		Picture label = XRenderCreatePicture(d, pix, XRenderFindVisualFormat(d, mw->visual), 0, NULL);
		XRenderColor dark = {0x1717, 0x2121, 0x3030, 0xffff};
		XRenderFillRectangle(d, PictOpSrc, label, &minimize_blue, 0, 0, w, h);
		XRenderFillRectangle(d, PictOpSrc, label, &dark, 1, 1, w-2, h-2);
		XftDrawStringUtf8(draw, &color, font, 11, 5 + font->ascent, text, len);
		XftColorFree(d, mw->visual, mw->colormap, &color);
		mw->minimized_label = label;
		mw->minimized_width = w;
		mw->minimized_height = h;
	}
	if (draw) XftDrawDestroy(draw);
	XFreePixmap(d, pix);
	XftFontClose(d, font);
}

static void
paint_minimized(ClientWin *cw, Picture target, int x, int y)
{
	Display *dpy = cw->mainwin->ps->dpy;
	int w = cw->mini.width, h = cw->mini.height;
	XRenderColor bg = cw->mainwin->ps->o.fillSpec.c;
	bool saved = cw->mode == CLIDISP_ZOMBIE || cw->mode == CLIDISP_ZOMBIE_ICON;
	if (saved) {
		// Blend black over the image without reducing its opacity.
		XRenderColor shade = {0, 0, 0, 0x3333};
		XRenderFillRectangle(dpy, PictOpOver, target, &shade, x, y, w, h);
	} else {
		bg.alpha = 0xffff;
		XRenderFillRectangle(dpy, PictOpSrc, target, &bg, x, y, w, h);
	}
	MainWin *mw = cw->mainwin;
	prepare_minimized_label(mw);
	int lw = mw->minimized_width, lh = mw->minimized_height;
	if (mw->minimized_label && w >= lw + 4 && h >= lh + 36) {
		int slot = MIN(65, h - lh - 12);
		int top = y + (h - slot - lh - 7)/2;
		XRenderComposite(dpy, PictOpSrc, mw->minimized_label, None, target, 0, 0, 0, 0,
				x + (w - lw)/2, top + slot + 7, lw, lh);
		y = top;
		h = slot;
	}
	pictw_t *icon = cw->icon_pict_filler ? cw->icon_pict_filler : cw->icon_pict;
	if (cw->mode == CLIDISP_ICON && icon && icon->width <= w && icon->height <= h) {
		XRenderComposite(dpy, PictOpOver, icon->pict, None, target, 0, 0, 0, 0,
				x + (w - icon->width)/2, y + (h - icon->height)/2, icon->width, icon->height);
		return;
	}
	int u = MIN(w / 16, h / 13);
	if (u > 5) u = 5;
	if (!u) return;
	x += w/2 - 7*u;
	y += (h - 13*u)/2 + u;
	if (saved) {
		bg = (XRenderColor){0x1414, 0x1c1c, 0x2626, 0xe000};
		XRenderFillRectangle(dpy, PictOpOver, target, &bg, x-u, y-u, 16*u, 13*u);
	}
	XRenderColor ink = bg.green < 0x8000
		? minimize_blue
		: (XRenderColor){0x1717, 0x3838, 0x5656, 0xffff};
	XRectangle lines[] = {
		{x,y,14*u,2*u}, {x,y+2*u,u,8*u}, {x+13*u,y+2*u,u,8*u},
		{x,y+10*u,14*u,u}, {x+4*u,y+7*u,6*u,u}
	};
	XRenderFillRectangles(dpy, PictOpSrc, target, &ink, lines, 5);
}

static bool
minimized_tile(const ClientWin *cw)
{
	return cw->zombie && cw->paneltype == WINTYPE_WINDOW &&
			(cw->mode == CLIDISP_FILLED || cw->mode == CLIDISP_ICON);
}

static inline bool
clientwin_update2_filled(session_t *ps, MainWin *mw, ClientWin *cw) {
	float scale = cw->paneltype == WINTYPE_PANEL
			   || cw->paneltype == WINTYPE_DESKTOP
		? 1.0f : cw->mainwin->multiplier;
	int width = cw->mini.width > 0 ? cw->mini.width
				: cw->src.width * scale;
	int height = cw->mini.height > 0 ? cw->mini.height
				: cw->src.height * scale;

	if (cw->pict_filled)
		free_pictw(ps, &cw->pict_filled);
	cw->pict_filled = simg_postprocess(ps,
			clone_pictw(ps, ps->o.fillSpec.img),
			ps->o.fillSpec.mode,
			width, height,
			ps->o.fillSpec.alg, ps->o.fillSpec.valg,
			&ps->o.fillSpec.c);
	return cw->pict_filled;
}

static inline bool
clientwin_update2_icon(session_t *ps, MainWin *mw, ClientWin *cw) {
	float scale = cw->paneltype == WINTYPE_PANEL
			   || cw->paneltype == WINTYPE_DESKTOP
		? 1.0f : cw->mainwin->multiplier;
	int width = cw->mini.width > 0 ? cw->mini.width
				: cw->src.width * scale;
	int height = cw->mini.height > 0 ? cw->mini.height
				: cw->src.height * scale;

	if (cw->icon_pict_filled)
		free_pictw(ps, &cw->icon_pict_filled);

	cw->icon_pict_filled = simg_postprocess(ps,
			clone_pictw(ps, cw->icon_pict_filler),
			ps->o.iconFillSpec.mode,
			width, height,
			ps->o.iconFillSpec.alg, ps->o.iconFillSpec.valg,
			&ps->o.iconFillSpec.c);
	return cw->icon_pict_filled;
}

bool
clientwin_update2(ClientWin *cw) {
	MainWin *mw = cw->mainwin;
	session_t *ps = mw->ps;

	clientwin_free_res2(ps, cw);

	if (minimized_tile(cw)) return true;

	switch (cw->mode) {
		case CLIDISP_DESKTOP:
			if (!ps->o.pseudoTrans)
				clientwin_update2_desktop(ps, mw, cw);
			break;
		case CLIDISP_NONE:
			break;
		case CLIDISP_FILLED:
			clientwin_update2_filled(ps, mw, cw);
			break;
		case CLIDISP_ICON:
			clientwin_update2_icon(ps, mw, cw);
			break;
		case CLIDISP_ZOMBIE:
		case CLIDISP_ZOMBIE_ICON:
		case CLIDISP_THUMBNAIL:
		case CLIDISP_THUMBNAIL_ICON:
			break;
	}

	return true;
}

void
clientwin_destroy(ClientWin *cw, bool destroyed) {
	MainWin *mw = cw->mainwin;
	session_t * const ps = mw->ps;

	if (ps->o.pseudoTrans || cw->mode != CLIDISP_DESKTOP)
		free_picture(ps, &cw->origin);
	free_picture(ps, &cw->snapshot);
	free_picture(ps, &cw->destination);
	free_picture(ps, &cw->shadow);
	free_pixmap(ps, &cw->pixmap);
	cw->pixmap_width = 0;
	cw->pixmap_height = 0;
	free_pixmap(ps, &cw->cpixmap);
	free_pictw(ps, &cw->icon_pict);
	free_pictw(ps, &cw->icon_pict_filler);
	free_pictw(ps, &cw->icon_pict_filled);
	free_pictw(ps, &cw->pict_filled);

	if (cw->tooltip)
		tooltip_destroy(cw->tooltip);

	if (cw->src.window && !destroyed) {
		free_damage(ps, &cw->damage);
		// Stop listening to events, this should be safe because we don't
		// monitor window re-map anyway
		XSelectInput(ps->dpy, cw->src.window, 0);

		if (cw->redirected)
			XCompositeUnredirectWindow(ps->dpy, cw->src.window, CompositeRedirectAutomatic);
	}

	if (cw->mini.window) {
		// Somehow it doesn't work without unmapping firstly
		XUnmapWindow(ps->dpy, cw->mini.window);
		XDestroyWindow(ps->dpy, cw->mini.window);
	}

	free(cw);
}

static void
clientwin_repaint(ClientWin *cw, const XRectangle *pbound)
{
	MainWin *mw = cw->mainwin;
	session_t *ps = mw->ps;
	Picture source = None;
	int s_x = 0, s_y = 0, s_w = cw->mini.width, s_h = cw->mini.height;
	// Repaint the complete frozen image so shading never accumulates.
	bool frozen = cw->paneltype == WINTYPE_WINDOW &&
			(cw->mode == CLIDISP_ZOMBIE || cw->mode == CLIDISP_ZOMBIE_ICON);
	if (frozen) pbound = NULL;
	if (pbound) {
		s_x = pbound->x;
		s_y = pbound->y;
		s_w = pbound->width;
		s_h = pbound->height;
	}

	if (minimized_tile(cw)) {
		if (mw->animation_buffer) {
			paint_minimized(cw, mw->animation_buffer, cw->mini.x, cw->mini.y);
			return;
		}
		paint_minimized(cw, cw->destination, 0, 0);
		goto tint;
	}

	switch (cw->mode) {
		case CLIDISP_DESKTOP:
			source = cw->origin;
			break;
		case CLIDISP_NONE:
			break;
		case CLIDISP_FILLED:
			if (!cw->pict_filled) return;
			source = cw->pict_filled->pict;
			break;
		case CLIDISP_ICON:
			if (!cw->icon_pict_filled) return;
			source = cw->icon_pict_filled->pict;
			break;
		case CLIDISP_ZOMBIE:
		// We will draw the icon later
		case CLIDISP_ZOMBIE_ICON:
			source = cw->shadow;
			break;
		case CLIDISP_THUMBNAIL:
		// We will draw the icon later
		case CLIDISP_THUMBNAIL_ICON:
			source = cw->origin;
			break;
	}

	if (!source) return;

	// Drawing main picture
	{
		Picture mask = mw->normalPicture;
		if (cw->zombie)
			mask = (source == cw->shadow) ? None : mw->shadowPicture;

		if (mw->animation_buffer && cw->paneltype == WINTYPE_WINDOW) {
			if (source == cw->origin || source == cw->shadow) {
				XRenderPictureAttributes pad = { .repeat = RepeatPad };
				if (!cw->snapshot) {
					cw->sample_step = 1;
					// Read the named backing pixmap until the first mip level.
					// Freeze the reverse transition before focus changes.
					if (!mw->exit_layer && !cw->zombie && cw->cpixmap) {
						cw->snapshot = XRenderCreatePicture(ps->dpy, cw->cpixmap,
								cw->src.format, CPRepeat, &pad);
					} else {
						// Reuse the backing pixmap until live previews are mapped.
						bool same = !mw->exit_layer && cw->src.format->id == cw->mini.format->id;
						Pixmap store = same ? cw->pixmap : XCreatePixmap(ps->dpy, mw->window,
								cw->src.width, cw->src.height, cw->src.format->depth);
						cw->snapshot = XRenderCreatePicture(ps->dpy, store, cw->src.format, CPRepeat, &pad);
						if (!same) XFreePixmap(ps->dpy, store);
						XTransform identity = { .matrix = {{65536,0,0},{0,65536,0},{0,0,65536}} };
						XRenderSetPictureTransform(ps->dpy, source, &identity);
						XRenderComposite(ps->dpy, PictOpSrc, source, None, cw->snapshot,
								0, 0, 0, 0, 0, 0, cw->src.width, cw->src.height);
					}
					XRenderSetPictureFilter(ps->dpy, cw->snapshot, FilterBilinear, NULL, 0);
				}
				// Expose shrinks monotonically. Each 2x reduction averages a
				// 2x2 pixel footprint before the final fractional resampling.
				while (!mw->exit_layer && cw->factor > 0 && cw->factor * cw->sample_step < 0.70f &&
						cw->sample_step < 64) {
					int step = cw->sample_step * 2;
					int w = (cw->src.width + step - 1) / step;
					int h = (cw->src.height + step - 1) / step;
					Pixmap store = XCreatePixmap(ps->dpy, mw->window, w, h, cw->src.format->depth);
					Picture half = XRenderCreatePicture(ps->dpy, store, cw->src.format, CPRepeat, &pad);
					XFreePixmap(ps->dpy, store);
					XTransform down = { .matrix = {{131072,0,0},{0,131072,0},{0,0,65536}} };
					XRenderSetPictureTransform(ps->dpy, cw->snapshot, &down);
					XRenderComposite(ps->dpy, PictOpSrc, cw->snapshot, None, half,
							0, 0, 0, 0, 0, 0, w, h);
					free_picture(ps, &cw->snapshot);
					cw->snapshot = half;
					cw->sample_step = step;
					XRenderSetPictureFilter(ps->dpy, half, FilterBilinear, NULL, 0);
				}
				source = cw->snapshot;
				if (mw->exit_layer && mw->exit_start && mw->exit_alpha == 65535 &&
						!mw->format->direct.alphaMask) return;
				double ratio = 1.0 / (cw->factor * cw->sample_step);
				XTransform t = mw->transform;
				t.matrix[0][0] = t.matrix[1][1] = XDoubleToFixed(ratio);
				t.matrix[0][2] = XDoubleToFixed(-cw->fraction_x * ratio);
				t.matrix[1][2] = XDoubleToFixed(-cw->fraction_y * ratio);
				XRenderSetPictureTransform(ps->dpy, source, &t);
			}
			// A fully opaque uniform mask contributes nothing. Preserve the
			// source alpha so XFWM's rounded frame corners stay transparent.
			if (!cw->zombie && ps->o.normal_opacity == 255) mask = None;
			XRenderComposite(ps->dpy, PictOpOver, source, mask,
					mw->animation_buffer, 0, 0, 0, 0,
					cw->mini.x, cw->mini.y, s_w, s_h);
			if (frozen) paint_minimized(cw, mw->animation_buffer, cw->mini.x, cw->mini.y);
			return;
		}
		if (!ps->o.pseudoTrans) {
			XRenderComposite(ps->dpy, PictOpSrc, source, mask,
					cw->destination, s_x, s_y, 0, 0, s_x, s_y, s_w, s_h);
		}
		else {
			XRenderComposite(ps->dpy, PictOpSrc, mw->background, None,
					cw->destination, cw->mini.x + s_x, cw->mini.y + s_y, 0, 0,
					s_x, s_y, s_w, s_h);
			XRenderComposite(ps->dpy, PictOpOver, source, mask,
					cw->destination, s_x, s_y, 0, 0, s_x, s_y, s_w, s_h);
		}

		if (frozen) paint_minimized(cw, cw->destination, 0, 0);

		if (ps->o.background
				 && ((cw->paneltype == WINTYPE_PANEL && ps->o.panel_tinting)
				 || (cw->paneltype == WINTYPE_DESKTOP && ps->o.desktopTinting)))
			XRenderComposite(ps->dpy, PictOpOver, ps->o.background->pict, None,
					cw->destination, s_x, s_y, 0, 0, s_x, s_y, s_w, s_h);

		if (!ps->o.pseudoTrans && cw->paneltype == WINTYPE_DESKTOP)
			clientwin_render_desktop_cover_tint_borders(cw);

		if (ps->o.mode == PROGMODE_PAGING && cw->paneltype == WINTYPE_DESKTOP
				&& mw->ps->o.preservePages && ps->o.desktopTinting) {
			foreach_dlist (mw->dminis) {
				ClientWin *dwin = (ClientWin *) iter->data;

				int leftborder = 0, topborder = 0;
				if (wm_get_fullscreen(ps, cw->wid_client)) {
					leftborder = ps->o.leftFrameBorder;
					topborder = ps->o.topFrameBorder;
				}

#ifdef CFG_XINERAMA
				XineramaScreenInfo *iter = mw->xin_info;
				for (int i = 0; i < mw->xin_screens; ++i)
				{
					int x = dwin->mini.x + iter->x_org - cw->mini.x + leftborder;
					int y = dwin->mini.y + iter->y_org - cw->mini.y + topborder;
					int width = iter->width * mw->multiplier;
					int height = iter->height * mw->multiplier;

					XRoundedRectComposite(mw->ps,
							source, cw->destination,
							x, y, x, y, width, height,
							ps->o.cornerRadius * mw->multiplier);
					iter++;
				}
#else
				int x = dwin->mini.x - cw->mini.x + leftborder;
				int y = dwin->mini.y - cw->mini.y + topborder;
				int width = dwin->src.width * mw->multiplier;
				int height = dwin->src.height * mw->multiplier;

				XRoundedRectComposite(mw->ps,
						source, cw->destination,
						x, y, x, y, width, height,
						ps->o.cornerRadius * mw->multiplier);
#endif /* CFG_XINERAMA */
			}
		}

		if ((CLIDISP_ZOMBIE_ICON == cw->mode || CLIDISP_THUMBNAIL_ICON == cw->mode)
		&& cw->paneltype == WINTYPE_WINDOW) {
			assert(cw->icon_pict && cw->icon_pict->pict);
			img_composite_params_t params = IMG_COMPOSITE_PARAMS_INIT;
			simg_get_composite_params(cw->icon_pict,
					cw->mini.width, cw->mini.height,
					ps->o.iconSpec.mode, ps->o.iconSpec.alg, ps->o.iconSpec.valg,
					&params);
			simg_composite(ps, cw->icon_pict, cw->destination,
					cw->mini.width, cw->mini.height, &params, NULL, mask, pbound);
		}
	}

tint:
	// Tinting
	if (cw->paneltype == WINTYPE_WINDOW)
	{
		for (int j=0; j<2; j++) {
			XRenderColor *tint = None;
			bool tint_window = false;
			if (j == 0 && cw->focused) {
				if (ps->o.multiselect) {
					tint = &mw->multiselectTint;
					tint_window = ps->o.highlight_tintWindow;
				}
				else {
					tint = &mw->highlightTint;
					tint_window = ps->o.highlight_tintWindow;
				}
			}
			if (j == 1 && cw->multiselect) {
				tint = &mw->highlightTint;
				tint_window = ps->o.highlight_tintWindow;
			}

			if (tint && tint->alpha && tint_window) {
#ifdef CFG_XINERAMA
				if (cw->mode == CLIDISP_DESKTOP)
				{
					XineramaScreenInfo *iter = mw->xin_info;
					for (int i = 0; i < mw->xin_screens; ++i)
					{
						s_x = iter->x_org * mw->multiplier;
						s_y = iter->y_org * mw->multiplier;
						s_w = iter->width * mw->multiplier;
						s_h = iter->height * mw->multiplier;

						XRoundedRectTint(mw->ps,
								cw->destination, tint,
								s_x, s_y, s_w, s_h, ps->o.cornerRadius * mw->multiplier);

						XClearArea(mw->ps->dpy, cw->mini.window, s_x, s_y, s_w, s_h, False);
						iter++;
					}
				}
				else {
#endif /* CFG_XINERAMA */
					XRenderFillRectangle(mw->ps->dpy, PictOpOver,
							cw->destination, tint, s_x, s_y, s_w, s_h);
					XClearArea(mw->ps->dpy, cw->mini.window, s_x, s_y, s_w, s_h, False);
#ifdef CFG_XINERAMA
				}
#endif /* CFG_XINERAMA */
			}
		}

		if (ps->o.tooltip_show && ps->o.mode != PROGMODE_PAGING)
			tooltip_draw(cw->tooltip, ps->o.multiselect? cw->multiselect: cw->focused);
	}

	XClearArea(mw->ps->dpy, cw->mini.window, s_x, s_y, s_w, s_h, False);
}

// A minimized window has no visible starting rectangle. Composite its
// final tile once, including the badge, and fade the entire tile together.
void
clientwin_fade_minimized(ClientWin *cw, float progress)
{
	MainWin *mw = cw->mainwin;
	Display *d = mw->ps->dpy;
	int w = cw->mini.width, h = cw->mini.height;
	if (!cw->mode || !cw->destination || w <= 0 || h <= 0 || progress <= 0.12f) return;
	if (!cw->minimized_ready) {
		if (cw->shadow && (cw->mode == CLIDISP_ZOMBIE || cw->mode == CLIDISP_ZOMBIE_ICON)) {
			XTransform scale = {0};
			scale.matrix[0][0] = scale.matrix[1][1] = XDoubleToFixed(1.0 / cw->factor);
			scale.matrix[2][2] = XDoubleToFixed(1.0);
			XRenderSetPictureTransform(d, cw->shadow, &scale);
			XRenderComposite(d, PictOpSrc, cw->shadow, None, cw->destination,
					0, 0, 0, 0, 0, 0, w, h);
		}
		paint_minimized(cw, cw->destination, 0, 0);
		cw->minimized_ready = true;
	}
	float alpha = MIN(1.0f, (progress - 0.12f) / 0.78f);
	Picture mask = None;
	if (alpha < 1.0f) {
		XRenderColor color = {0, 0, 0, (unsigned short)(65535 * alpha)};
		mask = XRenderCreateSolidFill(d, &color);
	}
	XRenderComposite(d, PictOpOver, cw->destination, mask, mw->animation_buffer,
			0, 0, 0, 0, cw->mini.x, cw->mini.y, w, h);
	if (mask) XRenderFreePicture(d, mask);
}

void
clientwin_render(ClientWin *cw) {
	clientwin_repaint(cw, NULL);
}

void
clientwin_repair(ClientWin *cw) {
	session_t *ps = cw->mainwin->ps;

	int nrects = 0;
	XRectangle *rects = NULL;

	{
		XserverRegion rgn = XFixesCreateRegion(ps->dpy, 0, 0);
		XDamageSubtract(ps->dpy, cw->damage, None, rgn);
		if (cw->mode >= CLIDISP_ZOMBIE)
			rects = XFixesFetchRegion(ps->dpy, rgn, &nrects);
		XFixesDestroyRegion(ps->dpy, rgn);
	}
	// Round damage outwards, including the filter footprint. A zero
	// extent in XClearArea means "to the edge", not an empty region.
	int left = cw->mini.width, top = cw->mini.height, right = 0, bottom = 0;
	for (int i = 0; i < nrects; i++) {
		XRectangle r = rects[i];
		if (!r.width || !r.height) continue;
		left = MIN(left, (int)(r.x * cw->factor) - 1);
		top = MIN(top, (int)(r.y * cw->factor) - 1);
		right = MAX(right, (int)((r.x + r.width) * cw->factor) + 2);
		bottom = MAX(bottom, (int)((r.y + r.height) * cw->factor) + 2);
	}
	left = MAX(0, left);
	top = MAX(0, top);
	right = MIN(right, cw->mini.width);
	bottom = MIN(bottom, cw->mini.height);
	if (right > left && bottom > top) {
		XRectangle area = {left, top, right - left, bottom - top};
		clientwin_repaint(cw, &area);
	}

	if (rects)
		XFree(rects);
	
	cw->damaged = false;
}

void
clientwin_schedule_repair(ClientWin *cw, XRectangle *area)
{
	cw->damaged = true;
}

void XRoundedRectTint(session_t *ps,
		Picture dst,
		XRenderColor *tint,
		int x, int y,
		int w, int h,
		int radius)
{
	if (radius == 0)
		return XRenderFillRectangle(ps->dpy,
				PictOpOver, dst, tint,
				x, y, w, h);

	Pixmap pm;
	Picture mask = XRoundedRectMask(ps, w, h, radius, &pm);
	Picture src = XRenderCreateSolidFill(ps->dpy, tint);

	XRenderComposite(ps->dpy, PictOpOver, src, mask, dst,
			0, 0, 0, 0, x, y, w, h);

	XRenderFreePicture(ps->dpy, src);
	XRenderFreePicture(ps->dpy, mask);
	XFreePixmap(ps->dpy, pm);
}

void clientwin_round_corners(ClientWin *cw) {
	session_t* ps = cw->mainwin->ps;
	int radius = ps->o.cornerRadius * cw->mainwin->multiplier;
	if (radius <= 0) {
		XShapeCombineMask(ps->dpy, cw->mini.window, ShapeBounding, 0, 0, None, ShapeSet);
		return;
	}
	int dia = 2 * radius;
	int w = cw->mini.width;
	int h = cw->mini.height;
	XGCValues xgcv;
	Pixmap mask = XCreatePixmap(ps->dpy, cw->mini.window, w, h, 1);
	GC shape_gc = XCreateGC(ps->dpy, mask, 0, &xgcv);

	XSetForeground(ps->dpy, shape_gc, 0);
	XFillRectangle(ps->dpy, mask, shape_gc, 0, 0, w, h);
	XSetForeground(ps->dpy, shape_gc, 1);
	if (dia > 0) {
		XFillArc(ps->dpy, mask, shape_gc, 0, 0, dia, dia, 0, 360 * 64);
		XFillArc(ps->dpy, mask, shape_gc, w-dia-1, 0, dia, dia, 0, 360 * 64);
		XFillArc(ps->dpy, mask, shape_gc, 0, h-dia-1, dia, dia, 0, 360 * 64);
		XFillArc(ps->dpy, mask, shape_gc, w-dia-1, h-dia-1, dia, dia, 0, 360 * 64);
	}
	XFillRectangle(ps->dpy, mask, shape_gc, radius, 0, w-dia, h);
	XFillRectangle(ps->dpy, mask, shape_gc, 0, radius, w, h-dia);
	XShapeCombineMask(ps->dpy, cw->mini.window, ShapeBounding, 0, 0, mask, ShapeSet);
	XFreePixmap(ps->dpy, mask);
	XFreeGC(ps->dpy, shape_gc);
}

void clientwin_prepmove(ClientWin *cw)
{
	cw->minimized_ready = false;
	int width = MAX(cw->src.width, cw->src.width * cw->mainwin->multiplier);
	int height = MAX(cw->src.height, cw->src.height * cw->mainwin->multiplier);

	if (width <= 0 || height <= 0)
		return;

	if (cw->pixmap && cw->destination
			&& cw->pixmap_width == width && cw->pixmap_height == height)
		return;

	if (cw->pixmap)
		XFreePixmap(cw->mainwin->ps->dpy, cw->pixmap);

	if (cw->destination)
		XRenderFreePicture(cw->mainwin->ps->dpy, cw->destination);

	cw->pixmap = XCreatePixmap(cw->mainwin->ps->dpy, cw->mini.window,
			width, height, cw->mainwin->depth);
	XSetWindowBackgroundPixmap(cw->mainwin->ps->dpy,
			cw->mini.window, cw->pixmap);

	cw->destination = XRenderCreatePicture(cw->mainwin->ps->dpy,
			cw->pixmap, cw->mini.format, 0, 0);
	cw->pixmap_width = width;
	cw->pixmap_height = height;
}

void
clientwin_move(ClientWin *cw, float f, int x, int y, float timeslice)
{
	MainWin *mw = cw->mainwin;
	session_t *ps = mw->ps;

	if (mw->exit_layer && cw->paneltype == WINTYPE_WINDOW) {
		const SkippyWindow *from = &cw->exit_from;
		const double t = 1.0 - timeslice;
		const double px = from->x + t * (cw->src0.x - mw->x - from->x);
		const double py = from->y + t * (cw->src0.y - mw->y - from->y);
		cw->mini.x = (int)(px + (px < 0 ? -0.5 : 0.5));
		cw->mini.y = (int)(py + (py < 0 ? -0.5 : 0.5));
		cw->fraction_x = px - cw->mini.x;
		cw->fraction_y = py - cw->mini.y;
		cw->mini.width = (int)(from->width + t * (cw->src.width - from->width) + 0.5);
		cw->mini.height = (int)(from->height + t * (cw->src.height - from->height) + 0.5);
		cw->factor = f;
		return;
	}

	if (mw->animation_buffer && !mw->exit_layer && cw->zombie && cw->paneltype == WINTYPE_WINDOW) {
		f = mw->multiplier;
		timeslice = 1.0f;
	}
	float px = cw->src.x + (cw->x - cw->src.x + x) * timeslice;
	float py = cw->src.y + (cw->y - cw->src.y + y) * timeslice;
	if (mw->animation_buffer && cw->paneltype == WINTYPE_WINDOW) {
		const bool fixed = mw->fixed_size;
		if (fixed) {
			px += (f - mw->multiplier) * cw->src.width * 0.5f;
			py += (f - mw->multiplier) * cw->src.height * 0.5f;
			f = mw->multiplier;
		}
		cw->mini.x = (int)(px + (px < 0 ? -0.5f : 0.5f));
		cw->mini.y = (int)(py + (py < 0 ? -0.5f : 0.5f));
		cw->fraction_x = fixed ? 0 : px - cw->mini.x;
		cw->fraction_y = fixed ? 0 : py - cw->mini.y;
	} else {
		cw->mini.x = (int)px;
		cw->mini.y = (int)py;
		if (!ps->o.pseudoTrans) {
			cw->mini.x += mw->x;
			cw->mini.y += mw->y;
		}
	}
	cw->factor = f;
	cw->mini.width = cw->src.width * f;
	cw->mini.height = cw->src.height * f;

	int leftborder = ps->o.leftFrameBorder, topborder = ps->o.topFrameBorder;
	if ((leftborder || topborder) && wm_get_fullscreen(ps, cw->wid_client))
		leftborder = topborder = 0;

	cw->mini.x += leftborder;
	cw->mini.y += topborder;
	if (mw->animation_buffer && cw->paneltype == WINTYPE_WINDOW)
		return;
	XMoveResizeWindow(cw->mainwin->ps->dpy, cw->mini.window,
			cw->mini.x, cw->mini.y,
			cw->mini.width, cw->mini.height);

	if (cw->paneltype == WINTYPE_WINDOW)
		clientwin_round_corners(cw);
}

void
clientwin_map(ClientWin *cw) {
	clientwin_finish_icon(cw);
	session_t *ps = cw->mainwin->ps;
	free_picture(ps, &cw->snapshot);
	
	if (!cw->mode)
		return;

	if ((cw->origin || cw->shadow) && !cw->damage && !getenv("SKIPPY_STILL"))
		cw->damage = XDamageCreate(ps->dpy, cw->src.window, XDamageReportDeltaRectangles);
	if (cw->paneltype == WINTYPE_WINDOW) {
		if (cw->origin)
			XRenderSetPictureTransform(ps->dpy, cw->origin, &cw->mainwin->transform);
		if (cw->shadow)
			XRenderSetPictureTransform(ps->dpy, cw->shadow, &cw->mainwin->transform);
	}

	clientwin_render(cw);

	mainwin_show_child(cw->mainwin, cw->mini.window);
	cw->mapped = true;

	if (ps->o.tooltip_show && ps->o.mode != PROGMODE_PAGING
			&& cw->paneltype == WINTYPE_WINDOW && cw->tooltip && !cw->tooltip->text)
		clientwin_tooltip(cw);
}

void
clientwin_unmap(ClientWin *cw) {
	session_t *ps = cw->mainwin->ps;

	free_damage(ps, &cw->damage);
	free_picture(ps, &cw->snapshot);
	free_picture(ps, &cw->destination);
	free_pixmap(ps, &cw->pixmap);
	cw->pixmap_width = 0;
	cw->pixmap_height = 0;

	XUnmapWindow(ps->dpy, cw->mini.window);
	XSetWindowBackgroundPixmap(ps->dpy, cw->mini.window, None);
	cw->mapped = false;

	cw->focused = false;

	if (cw->tooltip)
		tooltip_unmap(cw->tooltip);
}

void
childwin_focus(ClientWin *cw) {
	if (!cw)
		return;

	session_t * const ps = cw->mainwin->ps;

	if (ps->o.moveMouse)
		XWarpPointer(ps->dpy, None, cw->wid_client,
				0, 0, 0, 0, cw->src.width / 2, cw->src.height / 2);
	XRaiseWindow(ps->dpy, cw->wid_client);
	wm_activate_window(ps, cw->wid_client);
	XFlush(ps->dpy);
}

void
clientwin_tooltip(ClientWin *cw) {
	MainWin *mw = cw->mainwin;
	session_t *ps = mw->ps;

	if (cw->tooltip) {
		int len = 0;
		FcChar8 *label = NULL;

		if (cw->mode == CLIDISP_DESKTOP) {
			label = wm_get_desktop_name(mw->ps, cw->slots);
			len = strlen((char*)label);
		}
		else if (ps->o.tooltip_option == 0 || minimized_tile(cw)) {
			label = wm_get_window_title(ps, cw->wid_client, &len);

			if (!label)
				label = wm_get_window_title(ps, cw->mini.window, &len);
		}
		else {
			XClassHint *hints = allocchk(XAllocClassHint());
			if (hints) {
				XGetClassHint(ps->dpy, cw->wid_client, hints);
				if (hints->res_class)
					label = (unsigned char*)hints->res_class;
				else if (hints->res_name) {
					label = (unsigned char*)hints->res_name;
					hints->res_name = NULL;
				}

				len = (!label) ? 0 : strlen((char*)label);

				//if (hints->res_class)
					//XFree(hints->res_class);
				if (hints->res_name)
					XFree(hints->res_name);
				if (hints)
					XFree(hints);
			}
		}

		if (label) {
			tooltip_map(cw->tooltip, cw, label, len);
			free(label);
		}
	}

	tooltip_draw(cw->tooltip, ps->o.multiselect? cw->multiselect: cw->focused);
}

void
shadow_clientwindow(ClientWin* cw, enum cliop op) {
	MainWin *mw = cw->mainwin;
	session_t *ps = mw->ps;

	if (cw == mw->client_to_focus)
		mw->client_to_focus = NULL;
	if (cw == mw->client_to_focus_on_cancel)
		mw->client_to_focus_on_cancel = NULL;

	clientwin_action(cw, op);
	clientwin_unmap(cw);

	XFlush(ps->dpy);
	usleep(10000);

	clientwin_update(cw);
	clientwin_update3(cw);

	clientwin_prepmove(cw);
	clientwin_map(cw);

	focus_miniw(ps, cw);
}

int
close_clientwindow(ClientWin* cw, enum cliop op) {
	MainWin *mw = cw->mainwin;
	session_t *ps = mw->ps;

	if (cw == mw->client_to_focus)
		mw->client_to_focus = NULL;
	if (cw == mw->client_to_focus_on_cancel)
		mw->client_to_focus_on_cancel = NULL;

	clientwin_action(cw, op);
	focus_miniw_next(ps, cw);
	mainwin_render_borders(mw);
	XFlush(ps->dpy);

	{
		dlist *del = dlist_find(mw->clientondesktop,
				clientwin_cmp_func, (void *) cw->wid_client);
		mw->clientondesktop = dlist_remove(del);
	}

	{
		dlist *del = dlist_find(mw->clients,
				clientwin_cmp_func, (void *) cw->wid_client);
		mw->clients = dlist_remove(del);
	}

	{
		dlist *del = dlist_find(mw->focuslist,
				clientwin_cmp_func, (void *) cw->wid_client);
		mw->focuslist = dlist_remove(del);
	}

	clientwin_destroy((ClientWin *) cw, True);

	if (dlist_len(mw->focuslist) == 0)
		return 1;
	return 0;
}

int
select_clientwindow(ClientWin* cw, enum cliop op) {
	session_t *ps = cw->mainwin->ps;
	if (ps->o.multiselect) {
		cw->mainwin->client_to_focus->multiselect = !cw->mainwin->client_to_focus->multiselect;
		clientwin_render(cw);
		mainwin_render_borders(cw->mainwin);
		return 0;
	}
	else {
		cw->mainwin->exit_selected = true;
		return 1;
	}
}

int
clientwin_handle(ClientWin *cw, XEvent *ev) {
	if (! cw)
		return 1;

	MainWin *mw = cw->mainwin;
	session_t *ps = mw->ps;
	XKeyEvent * const evk = &ev->xkey;

	if (ev->type == KeyPress)
	{
		report_key(ev);
		report_key_modifiers(evk);
		if (debuglog) fputs("\n", stdout);

		if (arr_keycodes_includes(cw->mainwin->keycodes_Up, evk->keycode))
			focus_up(cw->mainwin->client_to_focus);
		else if (arr_keycodes_includes(cw->mainwin->keycodes_Down, evk->keycode))
			focus_down(cw->mainwin->client_to_focus);
		else if (arr_keycodes_includes(cw->mainwin->keycodes_Left, evk->keycode))
			focus_left(cw->mainwin->client_to_focus);
		else if (arr_keycodes_includes(cw->mainwin->keycodes_Right, evk->keycode))
			focus_right(cw->mainwin->client_to_focus);
		else if (arr_keycodes_includes(cw->mainwin->keycodes_Prev, evk->keycode))
			focus_miniw_prev(ps, cw->mainwin->client_to_focus);
		else if (arr_keycodes_includes(cw->mainwin->keycodes_Next, evk->keycode))
			focus_miniw_next(ps, cw->mainwin->client_to_focus);
		cw->mainwin->pressed_key = true;
	}

	else if (ev->type == KeyRelease) {
		printfdf(false, "(): else if (ev->type == KeyRelease) {");
		printfdf(false, "(): keycode: %d:", evk->keycode);

		if (cw->mainwin->pressed_key) {
			if (arr_keycodes_includes(cw->mainwin->keycodes_Cancel, evk->keycode))
			{
				mw->refocus = true;
				return 1;
			}
			else if (arr_keycodes_includes(cw->mainwin->keycodes_Select, evk->keycode))
			{
				return select_clientwindow(cw, CLIENTOP_FOCUS);
			}

			if (mw->client_to_focus->mode != CLIDISP_DESKTOP) {
				if (arr_keycodes_includes(mw->keycodes_Iconify, evk->keycode)) {
					shadow_clientwindow(cw, CLIENTOP_ICONIFY);
				}
				else if (arr_keycodes_includes(mw->keycodes_Shade, evk->keycode)) {
					shadow_clientwindow(cw, CLIENTOP_SHADE_EWMH);
				}
				else if (arr_keycodes_includes(mw->keycodes_Close, evk->keycode)) {
					return close_clientwindow(cw, CLIENTOP_CLOSE_EWMH);
				}
			}
		}
		else
			printfdf(false, "(): KeyRelease %u ignored.", evk->keycode);
    }

	else if (ev->type == ButtonPress) {
		cw->mainwin->pressed_mouse = true;
		/* if (ev->xbutton.button == 1)
			cw->mainwin->pressed = cw; */
	}
	else if (ev->type == ButtonRelease) {
		printfdf(false, "(): else if (ev->type == ButtonRelease) {");
		const unsigned button = ev->xbutton.button;
		if (cw->mainwin->pressed_mouse) {
			if (button < MAX_MOUSE_BUTTONS) {
				if (mw->client_to_focus->mode != CLIDISP_DESKTOP) {
					if (ps->o.bindings_miwMouse[button] == CLIENTOP_DESTROY
					 || ps->o.bindings_miwMouse[button] == CLIENTOP_CLOSE_EWMH
					 || ps->o.bindings_miwMouse[button] == CLIENTOP_CLOSE_ICCCM)
						return close_clientwindow(cw, ps->o.bindings_miwMouse[button]);
					else if(ps->o.bindings_miwMouse[button] == CLIENTOP_ICONIFY
						 || ps->o.bindings_miwMouse[button] == CLIENTOP_SHADE_EWMH) {
						shadow_clientwindow(cw, ps->o.bindings_miwMouse[button]);
						return 0;
					}
				}

				//CLIENTOP_FOCUS, CLIENTOP_PREV, CLIENTOP_NEXT,
				return clientwin_action(cw,
						ps->o.bindings_miwMouse[button]);
			}
		}
		else
			printfdf(false, "(): ButtonRelease %u ignored.", button);
	}

	else if (ev->type == FocusIn) {
		printfdf(false, "(): else if (ev->type == FocusIn) {");
		XFocusChangeEvent *evf = &ev->xfocus;

		// for debugging XEvents
		// see: https://tronche.com/gui/x/xlib/events/input-focus/normal-and-grabbed.html
		printfdf(false, "(): main window id = %#010lx", cw->mainwin->window);
		printfdfWindowName(ps, "(): client window = ", cw->mainwin->window);
		printfdf(false, "(): client window id = %#010lx", cw->wid_client);
		printfdfXFocusChangeEvent(ps, evf, false);

		// printfef("(): usleep(10000);");
		// usleep(10000);

		// if (evf->detail == NotifyWhileGrabbed)
		if (evf->detail == NotifyNonlinear || evf->detail == NotifyAncestor)
			cw->focused = true;

		clientwin_render(cw);
		mainwin_render_borders(cw->mainwin);

		if (debuglog) fputs("\n", stdout);
		XFlush(ps->dpy);
	} else if (ev->type == FocusOut) {
		printfdf(false, "(): else if (ev->type == FocusOut) {");
		XFocusChangeEvent *evf = &ev->xfocus;

		// for debugging XEvents
		// see: https://tronche.com/gui/x/xlib/events/input-focus/normal-and-grabbed.html
		printfdf(false, "(): main window id = %#010lx", cw->mainwin->window);
		printfdfWindowName(ps, "(): client window = ", cw->mainwin->window);
		printfdf(false, "(): client window id = %#010lx", cw->wid_client);
		printfdfXFocusChangeEvent(ps, evf, false);

		// printfef("(): usleep(10000);");
		// usleep(10000);

		// if (evf->detail == NotifyWhileGrabbed)
		if (evf->detail == NotifyNonlinear || evf->detail == NotifyPointer)
			cw->focused = false;

		clientwin_render(cw);
		mainwin_render_borders(cw->mainwin);

		if (debuglog) fputs("\n", stdout);
		XFlush(ps->dpy);

	} else if(ev->type == MotionNotify) {
		printfdf(false, "(): else if (ev->type == MotionNotify) {");

		if (cw->mainwin->client_to_focus != cw) {
			XSetInputFocus(ps->dpy, cw->mini.window, RevertToParent, CurrentTime);
			cw->mainwin->client_to_focus = cw;
		}
	} else if(ev->type == LeaveNotify) {
		printfdf(false, "(): else if (ev->type == LeaveNotify) {");
	}
	return 0;
}

static int
clientwin_action(ClientWin *cw, enum cliop action) {
	MainWin *mw = cw->mainwin;
	session_t * const ps = mw->ps;
	const Window wid = cw->wid_client;

	switch (action) {
		case CLIENTOP_NO:
			break;
		case CLIENTOP_FOCUS:
			return select_clientwindow(cw, CLIENTOP_FOCUS);
		case CLIENTOP_ICONIFY:
			XIconifyWindow(ps->dpy, wid, ps->screen);
			break;
		case CLIENTOP_SHADE_EWMH:
			wm_shade_window_ewmh(ps, wid);
			break;
		case CLIENTOP_CLOSE_ICCCM:
			wm_close_window_icccm(ps, wid);
			break;
		case CLIENTOP_CLOSE_EWMH:
			wm_close_window_ewmh(ps, wid);
			break;
		case CLIENTOP_DESTROY:
			XDestroyWindow(cw->mainwin->ps->dpy, wid);
			break;
		case CLIENTOP_PREV:
			focus_miniw_prev(ps, cw->mainwin->client_to_focus);
			break;
		case CLIENTOP_NEXT:
			focus_miniw_next(ps, cw->mainwin->client_to_focus);
			break;
	}

	return 0;
}

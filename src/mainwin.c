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
#include <X11/extensions/Xrandr.h>

void
XRenderTintBorder(session_t *ps,
		Drawable drawable,
		Picture dst,
		XRenderColor *tint,
		int x, int y,
		int inner_w, int inner_h,
		int border,
		int radius)
{
	if (!tint || !tint->alpha || border <= 0 || inner_w <= 0 || inner_h <= 0)
		return;

	int w = inner_w + border * 2;
	int h = inner_h + border * 2;
	if (w <= 0 || h <= 0)
		return;

	Pixmap pm = XCreatePixmap(ps->dpy, drawable, w, h, 8);
	XGCValues gcv = { .foreground = 0 };
	GC gc = XCreateGC(ps->dpy, pm, GCForeground, &gcv);
	XFillRectangle(ps->dpy, pm, gc, 0, 0, w, h);

	gcv.foreground = 0xFF;
	XChangeGC(ps->dpy, gc, GCForeground, &gcv);
	if (radius > 0) {
		int outer_radius = MIN(radius + border, MIN(w / 2, h / 2));
		int inner_radius = MIN(radius, MIN(inner_w / 2, inner_h / 2));
		int outer_dia = outer_radius * 2;
		int inner_dia = inner_radius * 2;

		XFillArc(ps->dpy, pm, gc, 0, 0, outer_dia, outer_dia, 90 * 64, 90 * 64);
		XFillArc(ps->dpy, pm, gc, w - outer_dia, 0, outer_dia, outer_dia, 0, 90 * 64);
		XFillArc(ps->dpy, pm, gc, w - outer_dia, h - outer_dia, outer_dia, outer_dia, 270 * 64, 90 * 64);
		XFillArc(ps->dpy, pm, gc, 0, h - outer_dia, outer_dia, outer_dia, 180 * 64, 90 * 64);
		XFillRectangle(ps->dpy, pm, gc, outer_radius, 0, w - 2 * outer_radius, outer_radius);
		XFillRectangle(ps->dpy, pm, gc, outer_radius, h - outer_radius, w - 2 * outer_radius, outer_radius);
		XFillRectangle(ps->dpy, pm, gc, 0, outer_radius, w, h - 2 * outer_radius);

		gcv.foreground = 0;
		XChangeGC(ps->dpy, gc, GCForeground, &gcv);
		XFillArc(ps->dpy, pm, gc, border, border, inner_dia, inner_dia, 90 * 64, 90 * 64);
		XFillArc(ps->dpy, pm, gc, border + inner_w - inner_dia, border, inner_dia, inner_dia, 0, 90 * 64);
		XFillArc(ps->dpy, pm, gc, border + inner_w - inner_dia, border + inner_h - inner_dia,
				inner_dia, inner_dia, 270 * 64, 90 * 64);
		XFillArc(ps->dpy, pm, gc, border, border + inner_h - inner_dia, inner_dia, inner_dia, 180 * 64, 90 * 64);
		XFillRectangle(ps->dpy, pm, gc, border + inner_radius, border,
				inner_w - 2 * inner_radius, inner_radius);
		XFillRectangle(ps->dpy, pm, gc, border + inner_radius, border + inner_h - inner_radius,
				inner_w - 2 * inner_radius, inner_radius);
		XFillRectangle(ps->dpy, pm, gc, border, border + inner_radius,
				inner_w, inner_h - 2 * inner_radius);
	}
	else {
		XFillRectangle(ps->dpy, pm, gc, 0, 0, w, h);
		gcv.foreground = 0;
		XChangeGC(ps->dpy, gc, GCForeground, &gcv);
		XFillRectangle(ps->dpy, pm, gc, border, border, inner_w, inner_h);
	}

	XFreeGC(ps->dpy, gc);

	Picture mask = XRenderCreatePicture(ps->dpy, pm,
			XRenderFindStandardFormat(ps->dpy, PictStandardA8), 0, NULL);
	Picture src = XRenderCreateSolidFill(ps->dpy, tint);
	XRenderComposite(ps->dpy, PictOpOver, src, mask, dst, 0, 0, 0, 0, x, y, w, h);
	XRenderFreePicture(ps->dpy, src);
	XRenderFreePicture(ps->dpy, mask);
	XFreePixmap(ps->dpy, pm);
}

static void
mainwin_render_tint_border(ClientWin *cw, XRenderColor *tint, int border)
{
	MainWin *mw = cw->mainwin;
	session_t *ps = mw->ps;

	if (!tint || !tint->alpha || border <= 0 || !cw->mapped)
		return;
	if (cw->paneltype != WINTYPE_WINDOW && cw->paneltype != WINTYPE_DESKTOP)
		return;

	int x = cw->mini.x - border;
	int y = cw->mini.y - border;
	if (!ps->o.pseudoTrans) {
		x -= mw->x;
		y -= mw->y;
	}

	int w = cw->mini.width + border * 2;
	int h = cw->mini.height + border * 2;
	if (w <= 0 || h <= 0)
		return;

	Picture dst = XRenderCreatePicture(ps->dpy, mw->window, mw->format, 0, NULL);
	XRenderTintBorder(ps, mw->window, dst, tint, x, y,
			cw->mini.width, cw->mini.height, border,
			ps->o.cornerRadius * mw->multiplier);
	XRenderFreePicture(ps->dpy, dst);

	foreach_dlist (mw->panels) {
		ClientWin *cover = iter->data;
		if (!cover->mapped || !cover->destination)
			continue;
		if (!ps->o.pseudoTrans && cover->paneltype == WINTYPE_DESKTOP)
			continue;

		int local_x = 0, local_y = 0;
		if (cover->paneltype == WINTYPE_DESKTOP) {
			local_x = x - cover->src.x + mw->x;
			local_y = y - cover->src.y + mw->y;
		}
		else {
			int cover_x = cover->mini.x - (ps->o.pseudoTrans ? 0 : mw->x);
			int cover_y = cover->mini.y - (ps->o.pseudoTrans ? 0 : mw->y);
			local_x = x - cover_x;
			local_y = y - cover_y;
		}

		if (local_x >= cover->mini.width || local_y >= cover->mini.height
				|| local_x + w <= 0 || local_y + h <= 0)
			continue;

		XRenderTintBorder(ps, cover->mini.window, cover->destination, tint,
				local_x, local_y, cw->mini.width, cw->mini.height,
				border, ps->o.cornerRadius * mw->multiplier);
	}
}

/* from 'uncover': */
static Visual *
find_argb_visual (Display *dpy, int scr)
{
	XVisualInfo template = {
		.screen = scr, .depth = 32, .class = TrueColor,
	};
	int	nvi = 0;
	XVisualInfo *xvi = XGetVisualInfo (dpy,
			VisualScreenMask | VisualDepthMask | VisualClassMask,
			&template, &nvi);
	if (!xvi) return NULL;

	Visual *visual = NULL;;
	for (int i = 0; i < nvi; ++i) {
		XRenderPictFormat *format =
			XRenderFindVisualFormat (dpy, xvi[i].visual);
		if (format->type == PictTypeDirect && format->direct.alphaMask) {
			visual = xvi[i].visual;
			break;
		}
	}

	XFree (xvi);
	return visual;
}

MainWin *
mainwin_create(session_t *ps) {
	Display * const dpy = ps->dpy;

	// Get ARGB visual.
	// FIXME: Move this to skippy.c?
	if (!ps->argb_visual)
		ps->argb_visual = find_argb_visual(dpy, ps->screen);

	// calloc() makes sure it's filled with zero
	MainWin *mw = allocchk(calloc(1, sizeof(MainWin)));

	mw->ps = ps;
	mw->bg_pixmap = None;
	mw->background = None;

#ifdef CFG_XINERAMA
	mw->xin_info = mw->xin_active = 0;
	mw->xin_screens = 0;
#endif /* CFG_XINERAMA */
	
	// mw->pressed = mw->focus = 0;
	mw->pressed = mw->client_to_focus = 0;
	mw->clientondesktop = 0;
	mw->focuslist = 0;
	mw->refocus = false;

	XWindowAttributes rootattr;
	XGetWindowAttributes(dpy, ps->root, &rootattr);
	mw->x = mw->y = 0;
	mw->width = rootattr.width;
	mw->height = rootattr.height;

	if (!ps->o.pseudoTrans) {
		mw->depth  = 32;
		mw->visual = ps->argb_visual;
		if (!mw->visual) {
			printfef(true, "(): Couldn't find ARGB visual, lazy transparency can't work.");
			goto mainwin_create_err;
		}
	}
    else {
		mw->depth = DefaultDepth(dpy, ps->screen);
		mw->visual = DefaultVisual(dpy, ps->screen);
	}

	mw->colormap = XCreateColormap(dpy, ps->root, mw->visual, AllocNone);
	mw->format = XRenderFindVisualFormat(dpy, mw->visual);

	mw = mainwin_reload(ps, mw);
	if (!mw)
		goto mainwin_create_err;

	XSetWindowAttributes wattr;
	wattr.colormap = mw->colormap;
	wattr.background_pixel = wattr.border_pixel = 0;
	wattr.override_redirect = True;
	// I have no idea why, but seemingly without ButtonPressMask, we can't
	// receive ButtonRelease events in some cases
	wattr.event_mask = VisibilityChangeMask | ButtonPressMask
		| ButtonReleaseMask | KeyPressMask | KeyReleaseMask | FocusChangeMask;

	mw->window = XCreateWindow(dpy, ps->root, 0, 0, mw->width, mw->height, 0,
			mw->depth, InputOutput, mw->visual,
			CWBackPixel | CWBorderPixel | CWColormap | CWEventMask | CWOverrideRedirect, &wattr);
	if (!mw->window)
		goto mainwin_create_err;

	wm_wid_set_info(ps, mw->window, "skippy-xd fullscreen window", None);

	mainwin_create_pixmap(mw);

	XCompositeRedirectSubwindows (ps->dpy, ps->root, CompositeRedirectAutomatic);

	return mw;

mainwin_create_err:
	if (mw)
		free(mw);
	return NULL;
}

MainWin *
mainwin_reload(session_t *ps, MainWin *mw) {
	Display * const dpy = ps->dpy;

	// convert the keybindings settings strings into arrays of KeySyms
	keys_str_syms(ps->o.bindings_keysUp, &mw->keysyms_Up);
	keys_str_syms(ps->o.bindings_keysDown, &mw->keysyms_Down);
	keys_str_syms(ps->o.bindings_keysLeft, &mw->keysyms_Left);
	keys_str_syms(ps->o.bindings_keysRight, &mw->keysyms_Right);
	keys_str_syms(ps->o.bindings_keysPrev, &mw->keysyms_Prev);
	keys_str_syms(ps->o.bindings_keysNext, &mw->keysyms_Next);
	keys_str_syms(ps->o.bindings_keysCancel, &mw->keysyms_Cancel);
	keys_str_syms(ps->o.bindings_keysSelect, &mw->keysyms_Select);
	keys_str_syms(ps->o.bindings_keysIconify, &mw->keysyms_Iconify);
	keys_str_syms(ps->o.bindings_keysShade, &mw->keysyms_Shade);
	keys_str_syms(ps->o.bindings_keysClose, &mw->keysyms_Close);

	// convert the arrays of KeySyms into arrays of KeyCodes, for this specific Display
	keysyms_arr_keycodes(dpy, mw->keysyms_Up, &mw->keycodes_Up);
	keysyms_arr_keycodes(dpy, mw->keysyms_Down, &mw->keycodes_Down);
	keysyms_arr_keycodes(dpy, mw->keysyms_Left, &mw->keycodes_Left);
	keysyms_arr_keycodes(dpy, mw->keysyms_Right, &mw->keycodes_Right);
	keysyms_arr_keycodes(dpy, mw->keysyms_Prev, &mw->keycodes_Prev);
	keysyms_arr_keycodes(dpy, mw->keysyms_Next, &mw->keycodes_Next);
	keysyms_arr_keycodes(dpy, mw->keysyms_Cancel, &mw->keycodes_Cancel);
	keysyms_arr_keycodes(dpy, mw->keysyms_Select, &mw->keycodes_Select);
	keysyms_arr_keycodes(dpy, mw->keysyms_Iconify, &mw->keycodes_Iconify);
	keysyms_arr_keycodes(dpy, mw->keysyms_Shade, &mw->keycodes_Shade);
	keysyms_arr_keycodes(dpy, mw->keysyms_Close, &mw->keycodes_Close);

	// we check all possible pairs, one pair at a time. This is in a specific order, to give a more helpful error msg
	check_keybindings_conflict(ps->o.config_path, "keysUp", mw->keysyms_Up, "keysDown", mw->keysyms_Down);
	check_keybindings_conflict(ps->o.config_path, "keysUp", mw->keysyms_Up, "keysLeft", mw->keysyms_Left);
	check_keybindings_conflict(ps->o.config_path, "keysUp", mw->keysyms_Up, "keysRight", mw->keysyms_Right);
	check_keybindings_conflict(ps->o.config_path, "keysUp", mw->keysyms_Up, "keysCancel", mw->keysyms_Cancel);
	check_keybindings_conflict(ps->o.config_path, "keysUp", mw->keysyms_Up, "keysSelect", mw->keysyms_Select);
	check_keybindings_conflict(ps->o.config_path, "keysDown", mw->keysyms_Down, "keysLeft", mw->keysyms_Left);
	check_keybindings_conflict(ps->o.config_path, "keysDown", mw->keysyms_Down, "keysRight", mw->keysyms_Right);
	check_keybindings_conflict(ps->o.config_path, "keysDown", mw->keysyms_Down, "keysCancel", mw->keysyms_Cancel);
	check_keybindings_conflict(ps->o.config_path, "keysDown", mw->keysyms_Down, "keysSelect", mw->keysyms_Select);
	check_keybindings_conflict(ps->o.config_path, "keysLeft", mw->keysyms_Left, "keysRight", mw->keysyms_Right);
	check_keybindings_conflict(ps->o.config_path, "keysLeft", mw->keysyms_Left, "keysCancel", mw->keysyms_Cancel);
	check_keybindings_conflict(ps->o.config_path, "keysLeft", mw->keysyms_Left, "keysSelect", mw->keysyms_Select);
	check_keybindings_conflict(ps->o.config_path, "keysRight", mw->keysyms_Prev, "keysCancel", mw->keysyms_Cancel);
	check_keybindings_conflict(ps->o.config_path, "keysRight", mw->keysyms_Prev, "keysSelect", mw->keysyms_Select);
	check_keybindings_conflict(ps->o.config_path, "keysPrev", mw->keysyms_Prev, "keysCancel", mw->keysyms_Cancel);
	check_keybindings_conflict(ps->o.config_path, "keysPrev", mw->keysyms_Prev, "keysSelect", mw->keysyms_Select);
	check_keybindings_conflict(ps->o.config_path, "keysNext", mw->keysyms_Next, "keysCancel", mw->keysyms_Cancel);
	check_keybindings_conflict(ps->o.config_path, "keysNext", mw->keysyms_Next, "keysSelect", mw->keysyms_Select);
	check_keybindings_conflict(ps->o.config_path, "keysCancel", mw->keysyms_Cancel, "keysSelect", mw->keysyms_Select);

	{
		unsigned short alpha = alphaconv(ps->o.highlight_tintOpacity);
		mw->highlightTint.alpha = alpha;

		XColor exact_color;
		if (!XParseColor(ps->dpy, mw->colormap, ps->o.highlight_tint, &exact_color)) {
			printfef(true, "(): Couldn't look up color '%s', reverting to #EEEEEE",
					ps->o.highlight_tint);
			mw->highlightTint.red   = 0xFF * 257 * alpha / 65535;
			mw->highlightTint.green = 0xFF * 257 * alpha / 65535;
			mw->highlightTint.blue  = 0xFF * 257 * alpha / 65535;
		} else {
			mw->highlightTint.red   = exact_color.red   * alpha / 65535;
			mw->highlightTint.green = exact_color.green * alpha / 65535;
			mw->highlightTint.blue  = exact_color.blue  * alpha / 65535;
		}
	}

	{
		unsigned short alpha = alphaconv(ps->o.multiselect_tintOpacity);
		mw->multiselectTint.alpha = alpha;

		XColor exact_color;
		if (!XParseColor(ps->dpy, mw->colormap, ps->o.multiselect_tint, &exact_color)) {
			printfef(true, "(): Couldn't look up color '%s', reverting to #66B6F6",
					ps->o.highlight_tint);
			mw->multiselectTint.red   = 0x66 * 257 * alpha / 65535;
			mw->multiselectTint.green = 0xB6 * 257 * alpha / 65535;
			mw->multiselectTint.blue  = 0xF6 * 257 * alpha / 65535;
		} else {
			mw->multiselectTint.red   = exact_color.red   * alpha / 65535;
			mw->multiselectTint.green = exact_color.green * alpha / 65535;
			mw->multiselectTint.blue  = exact_color.blue  * alpha / 65535;
		}
	}

	mw->distance = ps->o.distance;

	if (ps->o.updatetooltip) {
		if (mw->label_font) XftFontClose(ps->dpy, mw->label_font);
		mw->label_font = NULL;
		foreach_dlist (mw->clients) {
			ClientWin *cw = (ClientWin *) iter->data;
			if (cw->tooltip)
				tooltip_destroy(cw->tooltip);
			cw->tooltip = tooltip_create(cw->mainwin);
		}
		ps->o.updatetooltip = false;
	}

	return mw;
}

MainWin *
mainwin_create_pixmap(MainWin *mw) {
	session_t *ps = mw->ps;

	XRenderPictureAttributes pa;
	XRenderColor clear;

	pa.repeat = True;
	clear.alpha = alphaconv(ps->o.normal_opacity);
	if(mw->normalPixmap != None)
		XFreePixmap(ps->dpy, mw->normalPixmap);
	mw->normalPixmap = XCreatePixmap(ps->dpy, mw->window, 1, 1, 8);
	if(mw->normalPicture != None)
		XRenderFreePicture(ps->dpy, mw->normalPicture);
	mw->normalPicture = XRenderCreatePicture(ps->dpy, mw->normalPixmap,
			XRenderFindStandardFormat(ps->dpy, PictStandardA8), CPRepeat, &pa);
	XRenderFillRectangle(ps->dpy, PictOpSrc, mw->normalPicture, &clear, 0, 0, 1, 1);

	clear.alpha = alphaconv(ps->o.shadow_opacity);
	if(mw->shadowPixmap != None)
		XFreePixmap(ps->dpy, mw->shadowPixmap);
	mw->shadowPixmap = XCreatePixmap(ps->dpy, mw->window, 1, 1, 8);
	if(mw->shadowPicture != None)
		XRenderFreePicture(ps->dpy, mw->shadowPicture);
	mw->shadowPicture = XRenderCreatePicture(ps->dpy, mw->shadowPixmap,
			XRenderFindStandardFormat(ps->dpy, PictStandardA8), CPRepeat, &pa);
	XRenderFillRectangle(ps->dpy, PictOpSrc, mw->shadowPicture, &clear, 0, 0, 1, 1);

	return mw;
}

void
mainwin_update_background_config(MainWin *mw) {
	session_t *ps = mw->ps;
	pictspec_t spec = ps->o.bg_spec;

	spec.twidth = mw->width;
	spec.theight = mw->height;

	pictw_t *p = simg_load_s(ps, &spec);
	if (!p)
		return;

	free_pictw(ps, &ps->o.background);
	ps->o.background = simg_postprocess(ps, p, PICTPOSP_ORIG,
			mw->width, mw->height, spec.alg, spec.valg, &spec.c);
}

void
mainwin_restore_background(MainWin *mw) {
	session_t *ps = mw->ps;

	Picture dst = XRenderCreatePicture(ps->dpy, mw->window, mw->format, 0, NULL);
	XRenderComposite(ps->dpy, PictOpSrc, mw->background, None, dst,
			0, 0, 0, 0, 0, 0, mw->width, mw->height);
	XRenderFreePicture(ps->dpy, dst);
}

void
mainwin_update_background(MainWin *mw) {
	session_t *ps = mw->ps;

	mainwin_update_background_config(mw);

	if(mw->bg_pixmap)
		XFreePixmap(ps->dpy, mw->bg_pixmap);
	mw->bg_pixmap = XCreatePixmap(ps->dpy, mw->window,
			mw->width, mw->height, mw->depth);

	XRenderPictureAttributes pa;
	pa.repeat = True;

	if(mw->background)
		XRenderFreePicture(ps->dpy, mw->background);
	mw->background = XRenderCreatePicture(ps->dpy,
			mw->bg_pixmap, mw->format, CPRepeat, &pa);
	
	Pixmap root = wm_get_root_pmap(ps->dpy);
	Picture from = XRenderCreatePicture(ps->dpy, root,
			XRenderFindVisualFormat(ps->dpy,
				DefaultVisual(ps->dpy, ps->screen)), 0, 0);
	XRenderComposite(ps->dpy,
			PictOpSrc, from,
			None, mw->background, mw->x, mw->y, 0, 0, 0, 0, mw->width, mw->height);

	if (ps->o.background)
		XRenderComposite(ps->dpy,
				PictOpOver, ps->o.background->pict,
				None, mw->background, 0, 0, 0, 0, 0, 0, mw->width, mw->height);

	if (ps->o.from)
		XRenderFreePicture(ps->dpy, ps->o.from);
	ps->o.from = from;
	XSetWindowBackgroundPixmap(ps->dpy, mw->window, mw->bg_pixmap);
	XClearWindow(ps->dpy, mw->window);
}

// A hollow sibling keeps focus decoration independent of preview damage.
static void ring_rect(Display *d, Pixmap mask, GC gc, int inset, int w, int h, int r)
{
	w -= inset * 2;
	h -= inset * 2;
	r = MIN(r, MIN(w,h) / 2);
	XFillRectangle(d, mask, gc, inset, inset + r, w, h - 2*r);
	for (int y = 0; y < r; ++y) {
		int x = 0, dy = 2*(r-y)-1;
		while (x < r && (2*(r-x)-1)*(2*(r-x)-1) + dy*dy > 4*r*r) ++x;
		XFillRectangle(d, mask, gc, inset+x, inset+y, w-2*x, 1);
		XFillRectangle(d, mask, gc, inset+x, inset+h-1-y, w-2*x, 1);
	}
}

static void clear_ring(MainWin *mw)
{
	if (mw->focus_ring) XDestroyWindow(mw->ps->dpy, mw->focus_ring);
	mw->focus_ring = mw->ring_target = None;
}

static void render_ring(MainWin *mw)
{
	ClientWin *cw = mw->client_to_focus;
	if (!cw || !cw->mapped || cw->paneltype != WINTYPE_WINDOW) {
		clear_ring(mw);
		return;
	}
	if (cw->mini.window == mw->ring_target) return;
	Display *d = mw->ps->dpy;
	const int stroke = mw->ps->o.ringWidth, gap = mw->ps->o.ringGap, radius = mw->ps->o.ringRadius, pad = gap + stroke;
	int w = cw->mini.width + 2*pad, h = cw->mini.height + 2*pad;
	Pixmap mask = XCreatePixmap(d, mw->window, w, h, 1);
	GC gc = XCreateGC(d, mask, 0, NULL);
	XSetForeground(d, gc, 0);
	XFillRectangle(d, mask, gc, 0, 0, w, h);
	XSetForeground(d, gc, 1);
	ring_rect(d, mask, gc, 0, w, h, radius);
	XSetForeground(d, gc, 0);
	ring_rect(d, mask, gc, stroke, w, h, MAX(0, radius-stroke));
	XFreeGC(d, gc);
	XColor color;
	if (!XParseColor(d, mw->colormap, mw->ps->o.ringColor, &color) ||
			!XAllocColor(d, mw->colormap, &color)) color.pixel = 0x2997ff;
	XSetWindowAttributes attr = { .background_pixel = color.pixel,
		.colormap = mw->colormap, .override_redirect = True };
	Window ring = XCreateWindow(d, mw->window, cw->mini.x-pad, cw->mini.y-pad,
			w, h, 0, mw->depth, InputOutput, mw->visual,
			CWBackPixel | CWColormap | CWOverrideRedirect, &attr);
	XStoreName(d, ring, "Skippy focus ring");
	XShapeCombineMask(d, ring, ShapeBounding, 0, 0, mask, ShapeSet);
	XFreePixmap(d, mask);
	XShapeCombineRectangles(d, ring, ShapeInput, 0, 0, NULL, 0, ShapeSet, Unsorted);
	XMapRaised(d, ring);
	clear_ring(mw);
	mw->focus_ring = ring;
	mw->ring_target = cw->mini.window;
}

void
mainwin_render_borders(MainWin *mw)
{
	session_t *ps = mw->ps;
	XRenderColor *focus_tint = ps->o.multiselect
			? &mw->multiselectTint : &mw->highlightTint;

	if (!mw->mapped)
		return;
	if (ps->o.ringEnabled && getenv("SKIPPY_RING") && ps->o.pseudoTrans && ps->o.mode == PROGMODE_EXPOSE) {
		render_ring(mw);
		return;
	}
	if (ps->o.highlight_tintBorder <= 0)
		return;

	mainwin_restore_background(mw);

	foreach_dlist (mw->panels) {
		ClientWin *cover = iter->data;
		if (!cover->mapped || !cover->destination)
			continue;
		if (!ps->o.pseudoTrans && cover->paneltype != WINTYPE_DESKTOP)
			continue;
		clientwin_render(cover);
	}

	foreach_dlist (mw->clients) {
		ClientWin *cw = iter->data;
		if (cw->focused)
			mainwin_render_tint_border(cw, focus_tint, ps->o.highlight_tintBorder);
		if (cw->multiselect)
			mainwin_render_tint_border(cw, &mw->highlightTint,
					ps->o.highlight_tintBorder);
	}

	foreach_dlist (mw->dminis) {
		ClientWin *cw = iter->data;
		if (cw->focused)
			mainwin_render_tint_border(cw, focus_tint, ps->o.highlight_tintBorder);
		if (cw->multiselect)
			mainwin_render_tint_border(cw, &mw->highlightTint,
					ps->o.highlight_tintBorder);
	}

	if (ps->o.pseudoTrans) {
		foreach_dlist (mw->panels) {
			ClientWin *cover = iter->data;
			if (cover->mapped && cover->destination)
				XClearArea(ps->dpy, cover->mini.window, 0, 0, 0, 0, False);
		}
	}
}

void
mainwin_update(MainWin *mw)
{
#ifdef CFG_XINERAMA
	session_t * const ps = mw->ps;

	XineramaScreenInfo *iter;
	int i;
	Window dummy_w;
	int root_x, root_y, dummy_i;
	unsigned int dummy_u;

	if (ps->xinfo.xinerama_exist && XineramaIsActive(ps->dpy)) {
		if(mw->xin_info)
			XFree(mw->xin_info);
		mw->xin_info = XineramaQueryScreens(ps->dpy, &mw->xin_screens);
		printfdf(false, "(): Xinerama is enabled (%d screens).", mw->xin_screens);
	}
	
	if(! mw->xin_info || ! mw->xin_screens)
	{
		mainwin_update_background(mw);
		return;
	}
	
	printfdf(false, "(): XINERAMA --> querying pointer... ");
	XQueryPointer(ps->dpy, ps->root, &dummy_w, &dummy_w, &root_x, &root_y, &dummy_i, &dummy_i, &dummy_u);
	printfdf(false, "(): XINERAMA +%i+%i\n", root_x, root_y);
	
	// Resolve the connector again on each invocation so moving the monitor
    // or unplugging it never leaves a stale set of screen coordinates.
    const char *target = ps->o.targetOutput;
    if (*target && strcmp(target, "auto")) {
        XRRScreenResources *res = XRRGetScreenResourcesCurrent(ps->dpy, ps->root);
        if (res) {
            for (int n = 0; n < res->noutput; ++n) {
                XRROutputInfo *out = XRRGetOutputInfo(ps->dpy, res, res->outputs[n]);
                if (!out) continue;
                bool match = out->crtc && out->connection == RR_Connected &&
                    strlen(target) == (size_t)out->nameLen && !memcmp(target, out->name, out->nameLen);
                if (match) {
                    XRRCrtcInfo *crtc = XRRGetCrtcInfo(ps->dpy, res, out->crtc);
                    if (crtc) {
                        root_x = crtc->x + crtc->width / 2;
                        root_y = crtc->y + crtc->height / 2;
                        XRRFreeCrtcInfo(crtc);
                    }
                }
                XRRFreeOutputInfo(out);
                if (match) break;
            }
            XRRFreeScreenResources(res);
        }
    }
	iter = mw->xin_info;
	for(i = 0; i < mw->xin_screens; ++i)
	{
		if(root_x >= iter->x_org && root_x < iter->x_org + iter->width &&
		   root_y >= iter->y_org && root_y < iter->y_org + iter->height)
		{
			printfdf(false, "(): XINERAMA screen %i %ix%i+%i+%i\n", iter->screen_number, iter->width, iter->height, iter->x_org, iter->y_org);
			break;
		}
		iter++;
	}
	if(i == mw->xin_screens)
	{
		printfdf(false, "(): XINERAMA unknown\n");
		return;
	}
	mw->x = iter->x_org;
	mw->y = iter->y_org;
	mw->width = iter->width;
	mw->height = iter->height;
	XMoveResizeWindow(ps->dpy, mw->window, iter->x_org, iter->y_org, mw->width, mw->height);

	mw->xin_active = iter;
	if (!ps->o.showOnlyCurrentMonitor)
		mw->xin_active = 0;
#endif /* CFG_XINERAMA */
	mainwin_update_background(mw);
}

void
mainwin_map(MainWin *mw) {
	session_t *ps = mw->ps;

	wm_set_fullscreen(ps, mw->window, mw->x, mw->y, mw->width, mw->height);
	mw->pressed = NULL;
	mw->pressed_key = mw->pressed_mouse = false;
	XMapWindow(ps->dpy, mw->window);
	XRaiseWindow(ps->dpy, mw->window);

	// Might because of WM reparent, XSetInputFocus() doesn't work here
	// Focus is already on mini window?
	XSetInputFocus(ps->dpy, mw->window, RevertToParent, CurrentTime);
	/* {
		int ret = XGrabKeyboard(ps->dpy, mw->window, True, GrabModeAsync,
				GrabModeAsync, CurrentTime);
		if (Success != ret)
			printfef(true, "(): Failed to grab keyboard (%d), troubles ahead.", ret);
	} */
	mw->mapped = true;
}

#include <X11/extensions/Xpresent.h>
// Keep the final animation frame above each preview until the whole
// interactive view (including labels) is ready to be revealed.
void mainwin_show_child(MainWin *mw, Window child)
{
	Display *dpy = mw->ps->dpy;
	if (mw->transition_cover) {
		XWindowChanges pos = { .sibling = mw->transition_cover, .stack_mode = Below };
		XConfigureWindow(dpy, child, CWSibling | CWStackMode, &pos);
		XMapWindow(dpy, child);
	} else {
		XMapRaised(dpy, child);
	}
}

void release_frames(MainWin *mw)
{
	mw->refresh_start = mw->refresh_last = 0;
	if (mw->spare_picture) XRenderFreePicture(mw->ps->dpy, mw->spare_picture);
	if (mw->spare_pixmap) XFreePixmap(mw->ps->dpy, mw->spare_pixmap);
	mw->spare_picture = mw->spare_pixmap = None;
	mw->staged = false;
	if (mw->frame_gc) XFreeGC(mw->ps->dpy, mw->frame_gc);
	mw->frame_gc = NULL;
	free(mw->clip_rects);
	mw->clip_rects = NULL;
	if (mw->clip_visible) XFixesDestroyRegion(mw->ps->dpy, mw->clip_visible);
	if (mw->clip_hidden) XFixesDestroyRegion(mw->ps->dpy, mw->clip_hidden);
	mw->clip_visible = mw->clip_hidden = None;
	if (mw->animation_base) {
		XRenderFreePicture(mw->ps->dpy, mw->animation_base);
		mw->animation_base = None;
	}
	if (mw->present_id)
		XPresentFreeInput(mw->ps->dpy, mw->exit_layer ? mw->exit_layer : mw->window, mw->present_id);
	if (mw->frame_pixmap)
		XFreePixmap(mw->ps->dpy, mw->frame_pixmap);
	mw->frame_pixmap = mw->present_id = None;
	mw->presented = false;
}

void
mainwin_unmap(MainWin *mw)
{
	clear_ring(mw);
	release_frames(mw);
	if (mw->animation_buffer) {
		XRenderFreePicture(mw->ps->dpy, mw->animation_buffer);
		mw->animation_buffer = None;
	}

	if(mw->bg_pixmap)
	{
		XFreePixmap(mw->ps->dpy, mw->bg_pixmap);
		mw->bg_pixmap = None;
	}
	XUngrabKeyboard(mw->ps->dpy, CurrentTime);
	XUnmapWindow(mw->ps->dpy, mw->window);
	mw->mapped = false;
}

void
mainwin_destroy(MainWin *mw) {
	if (mw->minimized_label) XRenderFreePicture(mw->ps->dpy, mw->minimized_label);
	release_frames(mw);
	if (mw->animation_buffer) {
		XRenderFreePicture(mw->ps->dpy, mw->animation_buffer);
		mw->animation_buffer = None;
	}

	session_t *ps = mw->ps; 

	// Free all clients associated with this main window
	if (mw->label_font) XftFontClose(ps->dpy, mw->label_font);
	dlist_free_with_func(mw->clients, (dlist_free_func) clientwin_destroy);

	dlist_free(mw->clientondesktop);
	dlist_free(mw->panels);

	if(mw->colormap != None)
		XFreeColormap(ps->dpy, mw->colormap);

	if(mw->background != None)
		XRenderFreePicture(ps->dpy, mw->background);

	if(mw->bg_pixmap != None)
		XFreePixmap(ps->dpy, mw->bg_pixmap);

	if(mw->normalPicture != None)
		XRenderFreePicture(ps->dpy, mw->normalPicture);

	if(mw->shadowPicture != None)
		XRenderFreePicture(ps->dpy, mw->shadowPicture);

	if(mw->normalPixmap != None)
		XFreePixmap(ps->dpy, mw->normalPixmap);

	if(mw->shadowPixmap != None)
		XFreePixmap(ps->dpy, mw->shadowPixmap);

	XDestroyWindow(ps->dpy, mw->window);
	
#ifdef CFG_XINERAMA
	if(mw->xin_info)
		XFree(mw->xin_info);
#endif /* CFG_XINERAMA */
	
	free(mw->keysyms_Up);
	free(mw->keysyms_Down);
	free(mw->keysyms_Left);
	free(mw->keysyms_Right);
	free(mw->keysyms_Prev);
	free(mw->keysyms_Next);
	free(mw->keysyms_Cancel);
	free(mw->keysyms_Select);
	free(mw->keysyms_Iconify);
	free(mw->keysyms_Shade);
	free(mw->keysyms_Close);

	free(mw->keycodes_Up);
	free(mw->keycodes_Down);
	free(mw->keycodes_Left);
	free(mw->keycodes_Right);
	free(mw->keycodes_Prev);
	free(mw->keycodes_Next);
	free(mw->keycodes_Cancel);
	free(mw->keycodes_Select);
	free(mw->keycodes_Iconify);
	free(mw->keycodes_Shade);
	free(mw->keycodes_Close);

	free(mw);
}

void
mainwin_transform(MainWin *mw, float f)
{
	mw->transform.matrix[0][0] = XDoubleToFixed(1.0 / f);
	mw->transform.matrix[0][1] = 0.0;
	mw->transform.matrix[0][2] = 0.0;
	mw->transform.matrix[1][0] = 0.0;
	mw->transform.matrix[1][1] = XDoubleToFixed(1.0 / f);
	mw->transform.matrix[1][2] = 0.0;
	mw->transform.matrix[2][0] = 0.0;
	mw->transform.matrix[2][1] = 0.0;
	mw->transform.matrix[2][2] = XDoubleToFixed(1.0);
}

int
mainwin_handle(MainWin *mw, XEvent *ev) {
	printfdf(false, "(): ");
	session_t *ps = mw->ps;

	switch(ev->type) {
		case EnterNotify:
			printfdf(false, "(): EnterNotify");
			if (!mw->client_to_focus)
				XSetInputFocus(ps->dpy, mw->window, RevertToParent, CurrentTime);
			break;
		case KeyPress:
		case KeyRelease:
			printfdf(false, "(): KeyPress or KeyRelease");
			if(mw->client_to_focus)
			{
				printfdf(false, "(): clientwin_handle(mw->client_to_focus, ev);");
				if(clientwin_handle(mw->client_to_focus, ev))
					return 1;
			}
			else
			{
				printfdf(false, "(): mw->client_to_focus == NULL");				
				XKeyEvent * const evk = &ev->xkey;
				if (arr_keycodes_includes(mw->keycodes_Cancel, evk->keycode)) {
					mw->refocus = true;
					return 1;
				}
				if (arr_keycodes_includes(mw->keycodes_Select, evk->keycode))
					return 1;
			}
			break;
		case ButtonPress:
			mw->pressed_mouse = true;
			break;
		case ButtonRelease:
			if (mw->pressed_mouse) {
				const unsigned button = ev->xbutton.button;
				if (button < MAX_MOUSE_BUTTONS) {
					enum cliop action = ps->o.bindings_miwMouse[button];
					if (action == CLIENTOP_PREV) {
						focus_miniw_prev(ps, mw->client_to_focus);
						return 0;
					}
					else if (action == CLIENTOP_NEXT) {
						focus_miniw_next(ps, mw->client_to_focus);
						return 0;
					}
					else if (action == CLIENTOP_FOCUS) {
						mw->refocus = true;
						return 1;
					}
					else if (action == CLIENTOP_NO) {
						return 0;
					}
				}
				printfdf(false, "(): Detected mouse button release on main window, "
						"exiting.");
				return 1;
			}
			else
				printfdf(false, "(): ButtonRelease %u ignored.", ev->xbutton.button);
			break;
	}

	return 0;
}

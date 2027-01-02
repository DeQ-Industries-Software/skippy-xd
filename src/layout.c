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
#include <unistd.h>
#include <sys/stat.h>
#include <fcntl.h>

// Cosmos is deterministic for the same sorted rectangles. Only the
// session listener retains these numbers, never window titles or pixels.
static void cached_cosmos(MainWin *mw, dlist *windows, unsigned *w, unsigned *h)
{
	const char *value = getenv("SKIPPY_LAYOUT_FD");
	int fd = value ? atoi(value) : -1;
	unsigned n = dlist_len(windows);
	struct stat info;
	if (fd < 10 || fstat(fd, &info) || !S_ISREG(info.st_mode) || info.st_nlink ||
			info.st_uid != getuid() || !n || n > 256 || !mw->distance) {
		layout_cosmos(mw, windows, w, h);
		return;
	}
	struct geometry { int x,y,w,h; };
	struct layout {
		unsigned count, width, height, distance, out_w, out_h;
		struct geometry input[256];
		struct { int x,y; } output[256];
	} cache;
	bool hit = pread(fd, &cache, sizeof cache, 0) == sizeof cache &&
		cache.count == n && cache.width == mw->width && cache.height == mw->height &&
		cache.distance == mw->distance;
	if (!hit) memset(&cache, 0, sizeof cache);
	unsigned i = 0;
	foreach_dlist (windows) {
		ClientWin *cw = iter->data;
		struct geometry *r = &cache.input[i++];
		if (hit && (r->x != cw->x || r->y != cw->y ||
				r->w != cw->src.width || r->h != cw->src.height)) hit = false;
		*r = (struct geometry){cw->x,cw->y,cw->src.width,cw->src.height};
	}
	if (getenv("SKIPPY_TIMING")) fprintf(stderr,"positions %s\n",hit?"hit":"miss");
	i = 0;
	if (hit) {
		*w = cache.out_w;
		*h = cache.out_h;
		foreach_dlist (windows) {
			ClientWin *cw = iter->data;
			cw->x = cache.output[i].x;
			cw->y = cache.output[i++].y;
		}
		return;
	}
	layout_cosmos(mw, windows, w, h);
	cache.count = n;
	cache.width = mw->width;
	cache.height = mw->height;
	cache.distance = mw->distance;
	cache.out_w = *w;
	cache.out_h = *h;
	foreach_dlist (windows) {
		ClientWin *cw = iter->data;
		cache.output[i].x = cw->x;
		cache.output[i++].y = cw->y;
	}
	if (pwrite(fd, &cache, sizeof cache, 0) != sizeof cache)
		return;
}

// this function redirects to different functions
// which performs the expose layout
// by calaculating cw->x, cw->y (new coordinates)
// and total_width, total_height
// given cw->src.x, cw->src.y (original coordinates)

void layout_run(MainWin *mw, dlist *windows,
		unsigned int *total_width, unsigned int *total_height,
		enum layoutmode layout) {
	if ((mw->ps->o.mode == PROGMODE_EXPOSE && mw->ps->o.exposeLayout == LAYOUT_COSMOS)
	|| (mw->ps->o.mode == PROGMODE_SWITCH && mw->ps->o.switchLayout == LAYOUT_COSMOS)) {
		int screencount = wm_get_desktops(mw->ps);
		if (screencount < 1) screencount = 1;
		int desktop_dim = ceil(sqrt(screencount));
		int current_desktop = wm_get_current_desktop(mw->ps);
		int current_desktop_x = current_desktop % desktop_dim;
		int current_desktop_y = current_desktop / desktop_dim;

		foreach_dlist (dlist_first(windows)) {
			ClientWin *cw = iter->data;

			// virtual desktop offset
			{
				int win_desktop = wm_get_window_desktop(mw->ps, cw->wid_client);
				if (win_desktop == -1)
					win_desktop = current_desktop;

				int win_desktop_x = win_desktop % desktop_dim;
				int win_desktop_y = win_desktop / desktop_dim;

				cw->src.x += (win_desktop_x - current_desktop_x) * (mw->width + mw->distance);
				cw->src.y += (win_desktop_y - current_desktop_y) * (mw->height + mw->distance);
			}

			cw->x = cw->src.x;
			cw->y = cw->src.y;
		}

		dlist *sorted_windows = dlist_dup(windows);
		dlist_sort(sorted_windows, sort_cw_by_id, 0);
		dlist_sort(sorted_windows, sort_cw_by_row, 0);
		cached_cosmos(mw, sorted_windows, total_width, total_height);
		dlist_free(sorted_windows);
	}
	else {
		// to get the proper z-order based window ordering,
		// reversing the list of windows is needed
		dlist_reverse(windows);
		layout_xd(mw, windows, total_width, total_height);
		// reversing the linked list again for proper focus ordering
		dlist_reverse(windows);
	}
}

// original legacy layout
//
//
void
layout_xd(MainWin *mw, dlist *windows,
		unsigned int *total_width, unsigned int *total_height)
{
	int sum_w = 0, max_h = 0, max_w = 0;

	dlist *slots = NULL;

	windows = dlist_first(windows);
	*total_width = *total_height = 0;

	// Get total window width and max window width/height
	foreach_dlist (windows) {
		ClientWin *cw = (ClientWin *) iter->data;
		if (!cw->mode) continue;
		sum_w += cw->src.width;
		max_w = MAX(max_w, cw->src.width);
		max_h = MAX(max_h, cw->src.height);
	}

	// Vertical layout
	foreach_dlist (windows) {
		ClientWin *cw = (ClientWin*) iter->data;
		if (!cw->mode) continue;
		dlist *slot_iter = NULL;
		if ((mw->ps->o.mode == PROGMODE_SWITCH && mw->ps->o.switch_compact)
		 || (mw->ps->o.mode == PROGMODE_EXPOSE && mw->ps->o.expose_compact))
			slot_iter = dlist_first(slots);
		for (; slot_iter; slot_iter = slot_iter->next) {
			dlist *slot = (dlist *) slot_iter->data;
			// Calculate current total height of slot
			int slot_h = - mw->distance;
			foreach_dlist_vn(slot_cw_iter, slot) {
				ClientWin *slot_cw = (ClientWin *) slot_cw_iter->data;
				slot_h = slot_h + slot_cw->src.height + mw->distance;
			}
			// Add window to slot if the slot height after adding the window
			// doesn't exceed max window height
			if (slot_h + mw->distance + cw->src.height < max_h) {
				slot_iter->data = dlist_add(slot, cw);
				break;
			}
		}
		// Otherwise, create a new slot with only this window
		if (!slot_iter)
			slots = dlist_add(slots, dlist_add(NULL, cw));
	}

	dlist *rows = dlist_add(NULL, NULL);
	{
		int row_y = 0, x = 0, row_h = 0;
		int max_row_w = sqrt(sum_w * max_h);
		foreach_dlist_vn (slot_iter, slots) {
			dlist *slot = (dlist *) slot_iter->data;
			// Max width of windows in the slot
			int slot_max_w = 0;
			foreach_dlist_vn (slot_cw_iter, slot) {
				ClientWin *cw = (ClientWin *) slot_cw_iter->data;
				slot_max_w = MAX(slot_max_w, cw->src.width);
			}
			int y = row_y;
			foreach_dlist_vn (slot_cw_iter, slot) {
				ClientWin *cw = (ClientWin *) slot_cw_iter->data;
				cw->x = x + (slot_max_w - cw->src.width) / 2;
				cw->y = y;
				y += cw->src.height + mw->distance;
				rows->data = dlist_add(rows->data, cw);
			}
			row_h = MAX(row_h, y - row_y);
			*total_height = MAX(*total_height, y);
			x += slot_max_w + mw->distance;
			*total_width = MAX(*total_width, x);
			if (x > max_row_w) {
				x = 0;
				row_y += row_h;
				row_h = 0;
				rows = dlist_add(rows, 0);
			}
			dlist_free(slot);
		}
		dlist_free(slots);
		slots = NULL;
	}

	*total_width -= mw->distance;
	*total_height -= mw->distance;

	foreach_dlist (rows) {
		dlist *row = (dlist *) iter->data;
		int row_w = 0, xoff;
		foreach_dlist_vn (slot_cw_iter, row) {
			ClientWin *cw = (ClientWin *) slot_cw_iter->data;
			row_w = MAX(row_w, cw->x + cw->src.width);
		}
		xoff = (*total_width - row_w) / 2;
		foreach_dlist_vn (cw_iter, row) {
			ClientWin *cw = (ClientWin *) cw_iter->data;
			cw->x += xoff;
		}
		dlist_free(row);
	}

	dlist_free(rows);
}

// Dimensions are constant during the iterative layout. Keep the same
// normalization and precision as the original coordinate calculations.
typedef struct {
	ClientWin *cw;
	float width, height, padded_w, padded_h, mass;
	double half_w, half_h;
} Body;

static inline bool
overlap(const Body *a, const Body *b, float padx, float pady)
{
	float x1 = a->cw->fx - padx, x2 = b->cw->fx - padx;
	if (x1 + a->padded_w <= x2 || x2 + b->padded_w <= x1) return false;
	float y1 = a->cw->fy - pady, y2 = b->cw->fy - pady;
	return y1 + a->padded_h > y2 && y2 + b->padded_h > y1;
}

static inline float
ABS(float x) {
	if (x < 0)
		return -x;
	return x;
}

static inline void
com(const Body *b, float *x, float *y)
{
	*x = b->cw->fx + b->half_w;
	*y = b->cw->fy + b->half_h;
}

static inline void
limit_speed(ClientWin *cw)
{
	float squared = cw->vx * cw->vx + cw->vy * cw->vy;
	if (squared <= 1.0f) return;
	float speed = sqrt(squared);
	if (speed > 1.0f) {
		cw->vx /= speed;
		cw->vy /= speed;
	}
}

static inline void
inverse2(float dx, float dy, float *ax, float *ay) {
	float dist = sqrt(dx*dx + dy*dy);
	if (dist < 0.01) {
		*ax = *ay = 0;
		return;
	}

	float acc = 1.0 / dist / dist;

	*ax = acc * dx / dist;
	*ay = acc * dy / dist;
}

void
layout_cosmos(MainWin *mw, dlist *windows,
		unsigned int *total_width, unsigned int *total_height)
{
	if (!windows) return;
	// convert pixel coordinates (x,y) to float coordinates (fx,fy)
	// 0 <= fx, fy <= 1
	// normalized by screen width/height
	{
		int minx = INT_MAX, maxx = INT_MIN;
		int miny = INT_MAX, maxy = INT_MIN;
		foreach_dlist (dlist_first(windows)) {
			ClientWin *cw = iter->data;
			minx = MIN(minx, cw->x);
			maxx = MAX(maxx, cw->x + cw->src.width);
			miny = MIN(miny, cw->y);
			maxy = MAX(maxy, cw->y + cw->src.height);
		}

		foreach_dlist (dlist_first(windows)) {
			ClientWin *cw = iter->data;
			cw->x -= minx;
			cw->y -= miny;
		}

		*total_width = maxx - minx;
		*total_height = maxy - miny;

		foreach_dlist (dlist_first(windows)) {
			ClientWin *cw = iter->data;
			cw->fx = (float)cw->x / (float)*total_width;
			cw->fy = (float)cw->y / (float)*total_height;
		}
	}

	int n = dlist_len(windows);
	if (!*total_width || !*total_height) return;
	Body *body = allocchk(calloc(n, sizeof(*body)));
	float padx = (float)(mw->distance / 2) / *total_width;
	float pady = (float)(mw->distance / 2) / *total_height;
	int idx = 0;
	foreach_dlist (windows) {
		ClientWin *cw = iter->data;
		Body *b = body + idx++;
		b->cw = cw;
		b->width = (float)cw->src.width / *total_width;
		b->height = (float)cw->src.height / *total_height;
		b->padded_w = b->width + 2 * padx;
		b->padded_h = b->height + 2 * pady;
		b->half_w = cw->src.width / 2.0 / *total_width;
		b->half_h = cw->src.height / 2.0 / *total_height;
		b->mass = (float)cw->src.width * cw->src.height / *total_width / *total_height;
	}

	// scatter windows with identical centre of mass
	{
		srand(0);
		int iterations = -1;
		bool colliding = true;
		while (colliding && iterations <= 1000) {
			colliding = false;

			for (int i = 0; i < n; ++i) {
				ClientWin *cw1 = body[i].cw;
				for (int j = 0; j < n; ++j) {
					if (i == j) continue;
					float x1, y1, x2, y2;
					com(body + i, &x1, &y1);
					com(body + j, &x2, &y2);
					float dx = x2 - x1;
					float dy = y2 - y1;
					float delta = 0.1;
					if (ABS(dx) <= delta && ABS(dy) <= delta) {
						colliding = true;
						float randx = (float)rand()/(float)(RAND_MAX/delta/2) - delta;
						float randy = (float)rand()/(float)(RAND_MAX/delta/2) - delta;
						cw1->fx += randx;
						cw1->fy += randy;
					}
				}
			}
			iterations++;
		}
		printfdf(false, "(): %d iterations to resolve identical COM", iterations);
		printfdf(false, "():");
	}

	// cosmic expansion
	{
		foreach_dlist (dlist_first(windows)) {
			ClientWin *cw = iter->data;
			cw->vx = cw->vy = 0;
		}

		int iterations = 0;
		float deltat = 1e-1;
		float aratio = (float)mw->width / (float)mw->height;
		bool colliding = true;
		while (colliding && iterations < 1000) {
			colliding = false;

			// Solve each pair once. Lexicographic order preserves the
			// original accumulation order for both participants.
			for (int i = 0; i < n; ++i) {
				ClientWin *a = body[i].cw;
				float x1, y1;
				com(body + i, &x1, &y1);
				for (int j = i + 1; j < n; ++j) {
					ClientWin *b = body[j].cw;
					if (!overlap(body + i, body + j, padx, pady)) continue;
					colliding = true;
					float x2, y2, vx, vy;
					com(body + j, &x2, &y2);
					inverse2(x2 - x1, y2 - y1, &vx, &vy);
					a->vx -= 1e-1 * body[j].mass * vx;
					a->vy -= 1e-1 * body[j].mass * vy / aratio;
					b->vx += 1e-1 * body[i].mass * vx;
					b->vy += 1e-1 * body[i].mass * vy / aratio;
					limit_speed(a);
					limit_speed(b);
				}
			}

			foreach_dlist (dlist_first(windows)) {
				ClientWin *cw = iter->data;
				cw->fx += cw->vx * deltat;
				cw->fy += cw->vy * deltat;
				cw->vx = 0;
				cw->vy = 0;
			}
			printfdf(false,"():");

			iterations++;
		}
		printfdf(false, "(): %d expansion iterations", iterations);
		printfdf(false, "():");
	}

	// gravitational collapse
	{
		int iterations = 0;
		float deltat = 1e-1;
		float aratio = (float)mw->width / (float)mw->height;
		bool stable = false;
		int dis = mw->distance;
		float disx = (float) dis / (float) *total_width;
		float disy = (float) dis / (float) *total_height;
		while (!stable && iterations < 10000) {
			stable = true;

			// Solve each pair once. Lexicographic order preserves the
			// original accumulation order for both participants.
			for (int i = 0; i < n; ++i) {
				ClientWin *a = body[i].cw;
				float x1, y1;
				com(body + i, &x1, &y1);
				for (int j = i + 1; j < n; ++j) {
					ClientWin *b = body[j].cw;
					float x2, y2, vx, vy;
					com(body + j, &x2, &y2);
					inverse2(x2 - x1, y2 - y1, &vx, &vy);
					a->vx += 1e-1 * body[j].mass * vx;
					a->vy += 1e-1 * body[j].mass * vy / aratio;
					b->vx -= 1e-1 * body[i].mass * vx;
					b->vy -= 1e-1 * body[i].mass * vy / aratio;
				}
			}

			for (int i = 0; i < n; ++i) {
				ClientWin *cw1 = body[i].cw;
				cw1->fx2 = cw1->fx;
				cw1->fy2 = cw1->fy;

				float speed = sqrt(cw1->vx * cw1->vx + cw1->vy * cw1->vy);
				float vx = 0, vy = 0;
				while (speed > 0) {
					vx = cw1->vx / speed * disx;
					vy = cw1->vy / speed * disx;

					cw1->fx += vx * deltat;
					cw1->fy += vy * deltat;

					for (int j = 0; j < n; ++j) {
						if (i == j || !overlap(body + i, body + j, padx, pady)) continue;
						ClientWin *cw2 = body[j].cw;

						float left1 = cw1->fx - disx/2.0;
						float left2 = cw2->fx - disx/2.0;
						float right1 = cw1->fx + body[i].width + disx/2.0;
						float right2 = cw2->fx + body[j].width + disx/2.0;

						float top1 = cw1->fy - disy/2.0;
						float top2 = cw2->fy - disy/2.0;
						float bottom1 = cw1->fy + body[i].height + disy/2.0;
						float bottom2 = cw2->fy + body[j].height + disy/2.0;

						float overlapX = MIN(right1, right2) - MAX(left1, left2);
						float overlapY = MIN(bottom1, bottom2) - MAX(top1, top2);

						if (overlapY < overlapX) {
							if (top1 < top2)
								cw1->fy -= overlapY; // push up
							else
								cw1->fy += overlapY; // push down
						} else {
							if (left1 < left2)
								cw1->fx -= overlapX; // push left
							else
								cw1->fx += overlapX; // push right
						}
					}

					float newspeed = speed - disx;
					cw1->vx *= newspeed / speed;
					cw1->vy *= newspeed / speed;
					speed = newspeed;
				}
			}

			foreach_dlist (dlist_first(windows)) {
				ClientWin *cw = iter->data;
				cw->vx = 0;
				cw->vy = 0;
			}

			for (int i = 0; i < n; ++i) {
				ClientWin *cw1 = body[i].cw;
				if (ABS(cw1->fx - cw1->fx2) > 0.01 / *total_width
				 || ABS(cw1->fy - cw1->fy2) > 0.01 / *total_height)
					stable = false;
			}
			iterations++;
		}
		printfdf(false, "(): %d collapse iterations", iterations);
		printfdf(false, "():");
	}

	free(body);

	// calculate final coordinates
	{
		int minx = INT_MAX, maxx = INT_MIN;
		int miny = INT_MAX, maxy = INT_MIN;
		foreach_dlist (dlist_first(windows)) {
			ClientWin *cw = iter->data;
			cw->x = (float)cw->fx * (float)*total_width;
			cw->y = (float)cw->fy * (float)*total_height;

			minx = MIN(minx, cw->x);
			maxx = MAX(maxx, cw->x + cw->src.width);
			miny = MIN(miny, cw->y);
			maxy = MAX(maxy, cw->y + cw->src.height);
		}

		foreach_dlist (dlist_first(windows)) {
			ClientWin *cw = iter->data;
			cw->x -= minx;
			cw->y -= miny;
		}

		*total_width = maxx - minx;
		*total_height = maxy - miny;
	}
}

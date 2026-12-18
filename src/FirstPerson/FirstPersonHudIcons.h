#pragma once

#include "../Engine/Surface.h"
#include "../Engine/Palette.h"
#include <algorithm>
#include <cmath>

namespace OpenXcom { namespace HudIcons
{
enum { Burning = 1, Bleeding = 2, Shock = 4, OutCold = 8 };
enum Style { Respective, Classic, Modern };

inline bool classic(int style, bool iso)
{
	return style == Classic || (style != Modern && iso);
}

// The same silhouettes are used on the native map, the rotated map and in first person.
inline void downed(Surface &target, int originX, int originY, int scale, int states, const Uint8 *colors, Uint8 outline)
{
	auto put = [&](int x, int y, Uint8 color) {
		const int left = originX + (x - originX) * scale, top = originY + (y - originY) * scale;
		for (int dy = 0; dy < scale; ++dy)
			for (int dx = 0; dx < scale; ++dx)
				target.setPixel(left + dx, top + dy, color);
	};
	// The icons, at most 7 pixels high: '#' their colour, '+' a second one.
	struct Icon { int state; int width; const char *rows[7]; Uint8 color, second; };
	const Icon icons[] = {
		{ Burning, 5, { "..#..", ".##..", ".###.", "##+##", "#+++#", "#+++#", ".###." }, colors[0], colors[1] },
		{ Bleeding, 5, { "..#..", "..#..", ".###.", ".###.", "#####", "#####", ".###." }, colors[2], colors[2] },
		{ Shock, 5, { "...##", "..##.", ".##..", "#####", "..##.", ".##..", "##..." }, colors[3], colors[3] },
		{ OutCold, 7, { "####...", "..#....", ".#.....", "####...", "....###", ".....#.", "....###" }, colors[4], colors[4] },
	};
	// Its icons in a row, two pixels apart, centred over it, their bottoms on the point.
	int rowWidth = -2;
	for (const Icon &icon : icons)
	{
		if (states & icon.state) rowWidth += icon.width + 2;
	}
	// First a black outline round every lit pixel, then the pixels.
	for (int pass = 0; pass < 2; ++pass)
	{
		int left = originX - rowWidth / 2;
		for (const Icon &icon : icons)
		{
			if (!(states & icon.state)) continue;
			for (int row = 0; row < 7; ++row)
			{
				for (int column = 0; column < icon.width; ++column)
				{
					const char dot = icon.rows[row][column];
					if (dot == '.') continue;
					const int x = left + column, y = originY - 7 + row;
					if (pass == 0)
					{
						for (int outlineY = -1; outlineY <= 1; ++outlineY)
							for (int outlineX = -1; outlineX <= 1; ++outlineX)
								put(x + outlineX, y + outlineY, outline);
					}
					else
					{
						put(x, y, dot == '+' ? icon.second : icon.color);
					}
				}
			}
			left += icon.width + 2;
		}
	}
}

// Same yellow and black as OXCE's arrow. Three disjoint bands keep stacked
// contacts readable even when the column has movement on all three levels.
inline void scanner(Surface &target, int x, int y, int scale, int delta)
{
	static const char *const up[] = { "...#...", "..#+#..", ".#+++#.", "#+++++#", "###+###", "..#+#..", "..###.." };
	static const char *const here[] = { "..#..", ".#+#.", "#+++#", ".#+#.", "..#.." };
	const int size = delta ? 7 : 5;
	const int center = delta > 0 ? -7 : delta < 0 ? 7 : 0;
	for (int row = 0; row < size; ++row)
	{
		const char *pixels = delta ? up[delta > 0 ? row : size - row - 1] : here[row];
		for (int col = 0; col < size; ++col)
		{
			if (pixels[col] == '.') continue;
			const Uint8 color = pixels[col] == '+' ? Palette::blockOffset(1) : 15;
			for (int dy = 0; dy < scale; ++dy)
				for (int dx = 0; dx < scale; ++dx)
					target.setPixel(x + (col - size / 2) * scale + dx, y + (center + row - size / 2) * scale + dy, color);
		}
	}
}

inline void arrow(Surface &target, int x, int y, double scale, Uint8 fill, Uint8 edge)
{
	const int half = std::max(1, (int)std::lround(4 * scale)), height = std::max(1, (int)std::lround(7 * scale));
	for (int row = 0; row <= height; ++row)
	{
		const int reach = (int)std::lround(half * (1.0 - (double)row / height));
		for (int dx = -reach - 1; dx <= reach + 1; ++dx)
			target.setPixel(x + dx, y - height + row, row == 0 || std::abs(dx) > reach ? edge : fill);
	}
}

// An OXCE icon can have transparent margins (e.g. a 32x40 floor sprite). Its entire canvas scales together.
inline void sprite(Surface &target, const Surface &frame, int x, int y, double scale)
{
	const int w = std::max(1, (int)std::lround(frame.getWidth() * scale));
	const int h = std::max(1, (int)std::lround(frame.getHeight() * scale));
	for (int dy = 0; dy < h; ++dy)
		for (int dx = 0; dx < w; ++dx)
			if (Uint8 color = frame.getPixel(dx * frame.getWidth() / w, dy * frame.getHeight() / h))
				target.setPixel(x - w / 2 + dx, y - h + dy, color);
}
} }

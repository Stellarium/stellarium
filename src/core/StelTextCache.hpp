/*
 * Stellarium
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Suite 500, Boston, MA  02110-1335, USA.
 */

#ifndef STELTEXTCACHE_HPP
#define STELTEXTCACHE_HPP

#include <QFont>

namespace StelText
{
// Labels drawn together usually share a font. Keep only the most recent scaled copy.
class RasterFontCache
{
public:
	const QFont& get(const QFont& font, qreal pixelRatio)
	{
		if (pixelRatio != lastPixelRatio || font != lastFont)
		{
			lastFont = font;
			lastPixelRatio = pixelRatio;
			rendered = font;
			rendered.setPixelSize(static_cast<int>(font.pixelSize() * pixelRatio));
			// Rotated text cannot use subpixel antialiasing.
			rendered.setStyleStrategy(QFont::NoSubpixelAntialias);
		}
		return rendered;
	}

private:
	QFont lastFont;
	QFont rendered;
	qreal lastPixelRatio = -1.;
};
}

#endif // STELTEXTCACHE_HPP

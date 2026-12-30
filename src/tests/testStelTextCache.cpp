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

#include "StelTextCache.hpp"

#include <QtTest>

class TestStelTextCache : public QObject
{
	Q_OBJECT

private slots:
	void rasterFont()
	{
		StelText::RasterFontCache cache;
		QFont font;
		font.setPixelSize(17);
		const QFont first = cache.get(font, 1.);
		QCOMPARE(first.pixelSize(), 17);
		QCOMPARE(first.styleStrategy(), QFont::NoSubpixelAntialias);
		QCOMPARE(cache.get(font, 1.5).pixelSize(), 25);
		QCOMPARE(cache.get(font, 2.).pixelSize(), 34);
		QCOMPARE(cache.get(font, 1.), first);

		font.setKerning(!first.kerning());
		QCOMPARE(cache.get(font, 1.).kerning(), font.kerning());
		font.setPixelSize(22);
		QCOMPARE(cache.get(font, 1.).pixelSize(), 22);
		font.setBold(!font.bold());
		QFont expected = font;
		expected.setStyleStrategy(QFont::NoSubpixelAntialias);
		QCOMPARE(cache.get(font, 1.), expected);
	}
};

QTEST_GUILESS_MAIN(TestStelTextCache)
#include "testStelTextCache.moc"

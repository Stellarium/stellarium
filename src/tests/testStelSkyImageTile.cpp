/*
 * Stellarium
 * Copyright (C) 2026 KainanP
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

#include "tests/testStelSkyImageTile.hpp"

#include "StelSkyImageTile.hpp"
#include "StelTexture.hpp"
#include "StelUtils.hpp"

#include <memory>

QTEST_GUILESS_MAIN(TestStelSkyImageTile)

namespace
{
// A 60° wide viewport looking at the north pole of the frame of the layer
const Vec3d viewCenter(0., 0., 1.);
const SphericalRegionP viewport(new SphericalCap(viewCenter, std::cos(30.*M_PI_180)));
}

StelSkyImageTile* TestStelSkyImageTile::makeTile(const Vec3d& center)
{
	auto* tile = new StelSkyImageTile;
	tile->skyConvexPolygons.append(SphericalRegionP(new SphericalCap(center, std::cos(1.*M_PI_180))));
	tile->tex = StelTextureSP(new StelTexture);
	return tile;
}

void TestStelSkyImageTile::setTextureLoaded(StelSkyImageTile* tile, bool loaded)
{
	// No texture manager here, so StelTexture's destructor does not delete this fake OpenGL id
	tile->tex->id = loaded ? 1 : 0;
}

void TestStelSkyImageTile::tilesOutOfViewAreSkipped()
{
	const std::unique_ptr<StelSkyImageTile> center(makeTile(viewCenter)),
	                                        edge(makeTile(Vec3d(std::sin(30.5*M_PI_180), 0., std::cos(30.5*M_PI_180)))),
	                                        opposite(makeTile(-viewCenter));
	auto* const noPolygon = new StelSkyImageTile; // covers the whole sky
	const std::unique_ptr<StelSkyImageTile> whole(noPolygon);
	QMultiMap<double, StelSkyImageTile*> selected;
	selected.insert(0.1, center.get());
	selected.insert(0.2, opposite.get());
	selected.insert(0.3, edge.get());
	selected.insert(0.4, whole.get());
	// In drawing order, i.e. from the highest minimum resolution
	QVERIFY(StelSkyImageTile::tilesInView(selected, viewport) == QList<StelSkyImageTile*>({whole.get(), edge.get(), center.get()}));
}

void TestStelSkyImageTile::progressCountsOnlyTilesInView()
{
	StelSkyImageTile layer;
	QSignalSpy loading(&layer, &StelSkyLayer::loadingStateChanged);

	// The tiles are selected on the whole sky: one is in view, the other on the opposite side.
	const std::unique_ptr<StelSkyImageTile> inView(makeTile(viewCenter)), outOfView(makeTile(-viewCenter));
	QMultiMap<double, StelSkyImageTile*> selected;
	selected.insert(0.1, inView.get());
	selected.insert(0.2, outOfView.get());

	QVERIFY(layer.selectTilesToDrawAndUpdateProgress(selected, viewport) == QList<StelSkyImageTile*>({inView.get()}));
	QCOMPARE(loading.size(), 1);
	QCOMPARE(loading.last().at(0).toBool(), true);

	// The texture in view is loaded. The other one is never requested, so the loading is over.
	setTextureLoaded(inView.get(), true);
	QVERIFY(layer.selectTilesToDrawAndUpdateProgress(selected, viewport) == QList<StelSkyImageTile*>({inView.get()}));
	QCOMPARE(loading.size(), 2);
	QCOMPARE(loading.last().at(0).toBool(), false);
}

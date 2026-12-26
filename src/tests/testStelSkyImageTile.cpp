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
#include "StelPainter.hpp"
#include "StelTexture.hpp"
#include "StelUtils.hpp"

#include <memory>
#include <vector>

QTEST_GUILESS_MAIN(TestStelSkyImageTile)

namespace
{
// The bounding cap of a 60° wide viewport looking at the north pole of the frame of the layer
const Vec3d viewCenter(0., 0., 1.);
const SphericalCap viewportCap(viewCenter, std::cos(30.*M_PI_180));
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
	QVERIFY(StelSkyImageTile::tilesInView(selected, viewportCap) == QList<StelSkyImageTile*>({whole.get(), edge.get(), center.get()}));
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

	QVERIFY(layer.selectTilesToDrawAndUpdateProgress(selected, viewportCap) == QList<StelSkyImageTile*>({inView.get()}));
	QCOMPARE(loading.size(), 1);
	QCOMPARE(loading.last().at(0).toBool(), true);

	// The texture in view is loaded. The other one is never requested, so the loading is over.
	setTextureLoaded(inView.get(), true);
	QVERIFY(layer.selectTilesToDrawAndUpdateProgress(selected, viewportCap) == QList<StelSkyImageTile*>({inView.get()}));
	QCOMPARE(loading.size(), 2);
	QCOMPARE(loading.last().at(0).toBool(), false);
}

void TestStelSkyImageTile::tilesDrawnByThePainterAreKept_data()
{
	// Bounding caps like those of StelProjector::getBoundingCap(), in the frame of the layer
	QTest::addColumn<Vec3d>("center");
	QTest::addColumn<double>("d");
	const Vec3d somewhere(0.36, -0.48, 0.8); // unit vector
	QTest::newRow("zoomed in to 0.25 deg") << somewhere << std::cos(0.15*M_PI_180);
	QTest::newRow("perspective 60 deg") << somewhere << std::cos(35.*M_PI_180);
	QTest::newRow("hemisphere") << somewhere << 0.;
	QTest::newRow("wider than a hemisphere (stereographic 235 deg)") << somewhere << std::cos(140.*M_PI_180);
	// When a corner of the screen is out of the projected sky, e.g. fisheye 180 deg in 16:9
	// or Mollweide at a wide field of view, computeBoundingCap() uses the whole sky.
	QTest::newRow("fisheye 180 deg, Mollweide: whole sky") << Vec3d(1., 0., 0.) << -1.;
	// computeBoundingCap() takes the minimum of dot products of unit vectors: rounding errors
	QTest::newRow("whole sky with a rounding error") << somewhere << -1.0000001;
}

void TestStelSkyImageTile::tilesDrawnByThePainterAreKept()
{
	QFETCH(Vec3d, center);
	QFETCH(double, d);
	const SphericalCap viewport(center, d);

	// Tiles all over the sky, and one with two polygons, only one of which may be in view
	std::vector<std::unique_ptr<StelSkyImageTile>> tiles;
	tiles.emplace_back(makeTile(center));
	tiles.emplace_back(makeTile(-center));
	for (int lat = -80; lat <= 80; lat += 20)
		for (int lon = 0; lon < 360; lon += 20)
		{
			Vec3d v;
			StelUtils::spheToRect(lon*M_PI_180, lat*M_PI_180, v);
			tiles.emplace_back(makeTile(v));
		}
	tiles.emplace_back(makeTile(-center));
	tiles.back()->skyConvexPolygons.append(SphericalRegionP(new SphericalCap(center, std::cos(1.*M_PI_180))));
	QMultiMap<double, StelSkyImageTile*> selected;
	for (std::size_t i = 0; i < tiles.size(); ++i)
		selected.insert(static_cast<double>(i), tiles[i].get());

	// A tile is skipped exactly when StelPainter::drawSphericalRegion() would draw none of its polygons
	const QList<StelSkyImageTile*> kept = StelSkyImageTile::tilesInView(selected, viewport);
	for (const auto& tile : tiles)
	{
		bool drawn = false;
		for (const auto& poly : tile->skyConvexPolygons)
			drawn = drawn || StelPainter::mayDrawSphericalRegion(viewport, *poly);
		QCOMPARE(kept.contains(tile.get()), drawn);
	}
	// The tile at the centre of the view, alone and with a polygon out of view
	QVERIFY(kept.contains(tiles.front().get()));
	QVERIFY(kept.contains(tiles.back().get()));
}

void TestStelSkyImageTile::centerTileSurvivesWideFisheye()
{
	// At 180 deg in a 16:9 viewport, the corners of the screen are beyond the 180 deg limit of
	// StelProjectorFisheye::backward(), so StelProjector::computeBoundingCap() sets this cap.
	const SphericalCap fisheye180(Vec3d(1., 0., 0.), -1.);
	// The centre of the screen, which is not the centre of that cap
	const std::unique_ptr<StelSkyImageTile> tile(makeTile(Vec3d(0., 0.6, 0.8)));
	QMultiMap<double, StelSkyImageTile*> selected;
	selected.insert(0.1, tile.get());
	QVERIFY(StelSkyImageTile::tilesInView(selected, fisheye180) == QList<StelSkyImageTile*>({tile.get()}));
}

void TestStelSkyImageTile::aberratedTilesRemainVisible()
{
	const Vec3d velocity(-0.5, 0., 0.);
	const Vec3d original(std::sin(55.*M_PI_180), 0., std::cos(55.*M_PI_180));
	Vec3d apparent = original + velocity;
	apparent.normalize();
	QVERIFY(viewportCap.contains(apparent));

	const std::unique_ptr<StelSkyImageTile> shifted(makeTile(original)), opposite(makeTile(-viewCenter));
	QMultiMap<double, StelSkyImageTile*> selected;
	selected.insert(0.1, shifted.get());
	selected.insert(0.2, opposite.get());
	QVERIFY(StelSkyImageTile::tilesInView(selected, viewportCap).isEmpty());
	QVERIFY(!StelPainter::mayDrawSphericalRegion(viewportCap, *shifted->skyConvexPolygons.first()));
	QVERIFY(StelPainter::mayDrawSphericalRegion(viewportCap, *shifted->skyConvexPolygons.first(), velocity));
	QVERIFY(StelSkyImageTile::tilesInView(selected, viewportCap.enlargedForAberration(velocity))
	        == QList<StelSkyImageTile*>({shifted.get()}));
	QCOMPARE(viewportCap.enlargedForAberration(Vec3d(1., 0., 0.)).d, -1.);
	QCOMPARE(viewportCap.enlargedForAberration(Vec3d(2., 0., 0.)).d, -1.);
	QCOMPARE(SphericalCap(viewCenter, -1.0000001).enlargedForAberration(velocity).d, -1.);
}

void TestStelSkyImageTile::aberratedPolygonVerticesAreNormalized()
{
	const QVector<Vec3d> vertices{Vec3d(1., 0., 0.), Vec3d(0., 1., 0.), Vec3d(0., 0., 1.)};
	const QVector<Vec2f> texCoords{Vec2f(0.f, 0.f), Vec2f(1.f, 0.f), Vec2f(0.f, 1.f)};
	SphericalConvexPolygon plain(vertices);
	SphericalTexturedConvexPolygon textured(vertices, texCoords);
	const Vec3d velocity(0.2, 0.1, 0.);
	for (const auto& polygon : {plain.getFillVertexArray(velocity), textured.getFillVertexArray(velocity)})
	{
		QCOMPARE(polygon.vertex.size(), vertices.size());
		for (int i = 0; i < vertices.size(); ++i)
		{
			Vec3d expected = vertices.at(i) + velocity;
			expected.normalize();
			QVERIFY((polygon.vertex.at(i) - expected).norm() < 1e-12);
		}
	}
}

/*
 * Stellarium
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 */

#include "tests/testStelHips.hpp"

#include "StelHealpix.hpp"
#include "StelHips.hpp"
#include "StelSphereGeometry.hpp"

QTEST_GUILESS_MAIN(TestStelHips)

void TestStelHips::aberratedSkyTileSelection()
{
	const int order = 4;
	Vec3d center;
	healpix_pix2vec(1 << order, 10, center.v);
	Vec3d velocity = center ^ Vec3d(0., 0., 1.);
	velocity.normalize();
	velocity *= 0.5;
	Vec3d apparent = center + velocity;
	apparent.normalize();

	const SphericalCap viewport(apparent, std::cos(2. * M_PI / 180.));
	const SphericalCap tile(center, std::cos(M_PI / 2. / (1 << order)));
	const SphericalCap farTile(-apparent, tile.d);
	QVERIFY(!viewport.intersects(tile));
	QVERIFY(viewport.intersects(HipsSurvey::tileBoundingCap(center, tile.d, velocity)));
	QVERIFY(!viewport.intersects(HipsSurvey::tileBoundingCap(farTile.n, farTile.d, Vec3d(0.))));
	QVERIFY(!viewport.intersects(HipsSurvey::tileBoundingCap(center, tile.d, Vec3d(0.))));
	QCOMPARE(HipsSurvey::tileBoundingCap(center, tile.d, -center).d, -1.);
}

void TestStelHips::shiftedTileBoundsContainVertices()
{
	const QVector<Vec3d> velocities{Vec3d(0.), Vec3d(0.5, 0., 0.),
	                                Vec3d(0., -0.9, 0.), Vec3d(0., 0., 1.),
	                                Vec3d(0., 0., 1.2)};
	for (int order : {0, 1, 3, 5})
	{
		const int nside = 1 << order;
		const int tileCount = 12 * nside * nside;
		for (int pix = 0; pix < tileCount; pix += qMax(1, tileCount / 24))
		{
			Vec3d center;
			healpix_pix2vec(nside, pix, center.v);
			Mat3d mat;
			healpix_get_mat3(nside, pix, reinterpret_cast<double(*)[3]>(mat.r));
			for (const Vec3d& velocity : velocities)
			{
				const SphericalCap cap = HipsSurvey::tileBoundingCap(center, std::cos(M_PI / 2. / nside), velocity);
				for (int i = 0; i <= 4; ++i)
					for (int j = 0; j <= 4; ++j)
					{
						Vec3d point = mat * Vec3d(1. - j / 4., i / 4., 1.);
						healpix_xy2vec(point.v, point.v);
						point += velocity;
						if (point.normSquared() < 1e-20)
							continue;
						point.normalize();
						QVERIFY(point * cap.n >= cap.d - 1e-12);
					}
			}
		}
	}
}

int TestStelHips::countTiles(int order, int pix, int maxOrder, const SphericalCap& viewport,
                            const Vec3d& velocity, bool shiftedBounds)
{
	Vec3d center;
	healpix_pix2vec(1 << order, pix, center.v);
	const double radiusCos = std::cos(M_PI / 2. / (1 << order));
	const SphericalCap tile = shiftedBounds ? HipsSurvey::tileBoundingCap(center, radiusCos, velocity)
	                                       : SphericalCap(center, radiusCos);
	if (!viewport.intersects(tile))
		return 0;
	if (order == maxOrder)
		return 1;
	int count = 0;
	for (int child = 0; child < 4; ++child)
		count += countTiles(order + 1, pix * 4 + child, maxOrder, viewport, velocity, shiftedBounds);
	return count;
}

void TestStelHips::highAberrationLimitsTileSelection()
{
	const Vec3d velocity(0.8, 0., 0.);
	const SphericalCap viewport(Vec3d(0., 0., 1.), std::cos(2. * M_PI / 180.));
	const SphericalCap oldRegion = viewport.enlargedForAberration(velocity);
	int oldCount = 0;
	int newCount = 0;
	for (int pix = 0; pix < 12; ++pix)
	{
		oldCount += countTiles(0, pix, 6, oldRegion, velocity, false);
		newCount += countTiles(0, pix, 6, viewport, velocity, true);
	}
	QVERIFY(newCount > 0);
	QVERIFY2(newCount * 20 < oldCount, qPrintable(QString("old: %1, new: %2").arg(oldCount).arg(newCount)));

	const Vec3d fasterVelocity(1.2, 0., 0.);
	int unreachableCount = 0;
	for (int pix = 0; pix < 12; ++pix)
		unreachableCount += countTiles(0, pix, 6, viewport, fasterVelocity, true);
	QCOMPARE(unreachableCount, 0);
}

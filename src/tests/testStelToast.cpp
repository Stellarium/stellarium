/*
 * Stellarium
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 */

#include "tests/testStelToast.hpp"

#include "StelToast.hpp"

QTEST_GUILESS_MAIN(TestStelToast)

void TestStelToast::shiftedTileVisibilityAndCoverage()
{
	ToastSurvey survey(QString(), 6);
	survey.grid = new ToastGrid(6);
	ToastTile parent(&survey, 3, 2, 2);
	auto* child = new ToastTile(&survey, 4, 4, 4);
	parent.subTiles.append(child);
	Vec3d velocity = child->boundingCap.n ^ Vec3d(0., 0., 1.);
	velocity.normalize();
	velocity *= 0.5;
	Vec3d apparent = child->boundingCap.n + velocity;
	apparent.normalize();
	const SphericalCap viewport(apparent, std::cos(0.1 * M_PI / 180.));

	QVERIFY(!child->isVisible(viewport, 4, Vec3d(0.)));
	QVERIFY(child->isVisible(viewport, 4, velocity));
	QVERIFY(!child->isVisible(viewport, 3, velocity));
	QVERIFY(!parent.isCovered(viewport, velocity));
	child->readyDraw = true;
	QVERIFY(parent.isCovered(viewport, velocity));
	QVERIFY(!parent.isCovered(viewport, Vec3d(0.)));
}

void TestStelToast::shiftedVerticesRemainVisible()
{
	ToastSurvey survey(QString(), 6);
	survey.grid = new ToastGrid(6);
	const QVector<Vec3d> velocities{Vec3d(0.), Vec3d(0.5, 0., 0.),
	                                Vec3d(0., -0.9, 0.), Vec3d(0., 0., 1.2)};
	for (int level = 1; level <= 5; ++level)
	{
		const int side = 1 << level;
		for (int x = 0; x < side; x += qMax(1, side / 4))
			for (int y = 0; y < side; y += qMax(1, side / 4))
			{
				ToastTile tile(&survey, level, x, y);
				const auto vertices = survey.grid->getVertexArray(level, x, y, 6);
				for (const Vec3d& velocity : velocities)
					for (Vec3d vertex : vertices)
					{
						vertex += velocity;
						if (vertex.normSquared() < 1e-20)
							continue;
						vertex.normalize();
						const SphericalCap viewport(vertex, std::cos(0.01 * M_PI / 180.));
						QVERIFY(tile.isVisible(viewport, 6, velocity));
					}
			}
	}
}

int TestStelToast::countTiles(ToastSurvey& survey, int level, int x, int y, int maxLevel,
                             const SphericalCap& viewport, const Vec3d& velocity)
{
	ToastTile tile(&survey, level, x, y);
	if (!tile.isVisible(viewport, maxLevel, velocity))
		return 0;
	if (level == maxLevel)
		return 1;
	int count = 0;
	for (int dx = 0; dx < 2; ++dx)
		for (int dy = 0; dy < 2; ++dy)
			count += countTiles(survey, level + 1, 2 * x + dx, 2 * y + dy, maxLevel, viewport, velocity);
	return count;
}

void TestStelToast::highAberrationLimitsTileSelection()
{
	ToastSurvey survey(QString(), 6);
	survey.grid = new ToastGrid(6);
	const Vec3d velocity(0.8, 0., 0.);
	const SphericalCap viewport(Vec3d(0., 0., 1.), std::cos(2. * M_PI / 180.));
	const SphericalCap enlarged = viewport.enlargedForAberration(velocity);
	const int oldCount = countTiles(survey, 0, 0, 0, 6, enlarged, Vec3d(0.));
	const int newCount = countTiles(survey, 0, 0, 0, 6, viewport, velocity);
	QVERIFY(newCount > 0);
	QVERIFY2(newCount * 10 < oldCount, qPrintable(QString("old: %1, new: %2").arg(oldCount).arg(newCount)));
}

/*
 * Stellarium 
 * Copyright (C) 2019 Alexander Wolf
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

#include <QObject>
#include <QtDebug>
#include <QVariantList>

#include "tests/testGeomMath.hpp"

QTEST_GUILESS_MAIN(TestGeomMath)

void TestGeomMath::initTestCase()
{
	data << 0.f << 1.f << 1.f;
	data << 0.f << 2.f << 8.f;
	data << 0.f << 5.f << 125.f;
	data << 0.f << 10.f << 1000.f;
}

void TestGeomMath::testAABBox()
{
	while(data.count() >= 3)
	{
		float minf = data.takeFirst().toFloat();
		float maxf = data.takeFirst().toFloat();
		float res = data.takeFirst().toFloat();

		Vec3f min = Vec3f(minf,minf,minf);
		Vec3f max = Vec3f(maxf,maxf,maxf);

		// Check 'set' method
		Vec3f minMinMax, minMaxMin, minMaxMax, maxMinMin, maxMinMax, maxMaxMin;
		minMinMax.set(minf,minf,maxf);
		minMaxMin.set(minf,maxf,minf);
		minMaxMax.set(minf,maxf,maxf);
		maxMinMin.set(maxf,minf,minf);
		maxMinMax.set(maxf,minf,maxf);
		maxMaxMin.set(maxf,maxf,minf);

		// Check 'set' method
		Vec4f mFront, mBack, mBottom, mTop, mLeft, mRight;
		mFront.set(0.0f, -1.0f, 0.0f, -min.v[1]);
		mBack.set(0.0f, 1.0f, 0.0f, max.v[1]);
		mBottom.set(0.0f, 0.0f, -1.0f, -min.v[2]);
		mTop.set(0.0f, 0.0f, 1.0f, max.v[2]);
		mLeft.set(-1.0f, 0.0f, 0.0f, -min.v[0]);
		mRight.set(1.0f, 0.0f, 0.0f, max.v[0]);

		AABBox aabox(min, max);

		QVERIFY(aabox.isValid());
		QVERIFY(aabox.getVolume()==res);
		QVERIFY(aabox.getCorner(AABBox::MinMinMin)==min);
		QVERIFY(aabox.getCorner(AABBox::MinMinMax)==minMinMax);
		QVERIFY(aabox.getCorner(AABBox::MinMaxMin)==minMaxMin);
		QVERIFY(aabox.getCorner(AABBox::MinMaxMax)==minMaxMax);
		QVERIFY(aabox.getCorner(AABBox::MaxMinMin)==maxMinMin);
		QVERIFY(aabox.getCorner(AABBox::MaxMinMax)==maxMinMax);
		QVERIFY(aabox.getCorner(AABBox::MaxMaxMin)==maxMaxMin);
		QVERIFY(aabox.getCorner(AABBox::MaxMaxMax)==max);
		QVERIFY(aabox.getPlane(AABBox::Front)==mFront);
		QVERIFY(aabox.getPlane(AABBox::Back)==mBack);
		QVERIFY(aabox.getPlane(AABBox::Bottom)==mBottom);
		QVERIFY(aabox.getPlane(AABBox::Top)==mTop);
		QVERIFY(aabox.getPlane(AABBox::Left)==mLeft);
		QVERIFY(aabox.getPlane(AABBox::Right)==mRight);
		QVERIFY(aabox.positiveVertex(max)==max);
		QVERIFY(aabox.negativeVertex(max)==min);
	}
}

void TestGeomMath::testLineMiter()
{
	const Vec2f up(0.f, 1.f);
	Vec2f miter;
	QVERIFY(computeLineMiter(up, up, miter));
	QVERIFY(miter == up);
	QVERIFY(computeLineMiter(up, Vec2f(-1.f, 0.f), miter));
	QVERIFY(miter == Vec2f(-1.f, 1.f));

	// Reversing along an edge-on orbit must not produce an unbounded join.
	QVERIFY(!computeLineMiter(up, -up, miter));
	QVERIFY(!computeLineMiter(up, normalize(Vec2f(0.001f, -1.f)), miter));

	// Either side of the four-half-width miter limit.
	QVERIFY(computeLineMiter(up, Vec2f(0.6f, -0.8f), miter));
	QVERIFY(miter.norm() <= 4.f);
	QVERIFY(!computeLineMiter(up, Vec2f(0.28f, -0.96f), miter));
}

void TestGeomMath::testSphereOcclusion()
{
	const Vec3d observer(0., 0., 10.);
	std::array<Vec2d, 5> visible;
	const auto checkFull = [&](const Vec3d& start, const Vec3d& end)
	{
		QCOMPARE(unoccludedUnitSphereSegments(observer, start, end, visible), 1);
		QCOMPARE(visible[0][0], 0.);
		QCOMPARE(visible[0][1], 1.);
	};
	checkFull(Vec3d(-0.2, 0., 2.), Vec3d(0.2, 0., 2.));
	checkFull(Vec3d(2., 0., -2.), Vec3d(3., 0., -2.));
	QCOMPARE(unoccludedUnitSphereSegments(observer, Vec3d(-0.2, 0., -2.), Vec3d(0.2, 0., -2.), visible), 0);

	QCOMPARE(unoccludedUnitSphereSegments(observer, Vec3d(-2., 0., -2.), Vec3d(2., 0., -2.), visible), 2);
	const double tangent = 12. / std::sqrt(99.);
	QVERIFY(std::abs(visible[0][1] - (2. - tangent) / 4.) < 1e-12);
	QVERIFY(std::abs(visible[1][0] - (2. + tangent) / 4.) < 1e-12);
	QCOMPARE(visible[0][0], 0.);
	QCOMPARE(visible[1][1], 1.);

	QCOMPARE(unoccludedUnitSphereSegments(observer, Vec3d(0., 0., 3.), Vec3d(0., 0., -3.), visible), 1);
	QCOMPARE(visible[0][0], 0.);
	QVERIFY(std::abs(visible[0][1] - 1./3.) < 1e-12);

	// Only the part in front of the disk is repainted after the sphere.
	const double frontLimb = 8. / std::sqrt(99.);
	QCOMPARE(unoccludedUnitSphereSegments(observer, Vec3d(-2., 0., 2.), Vec3d(2., 0., 2.), visible, true), 1);
	QVERIFY(std::abs(visible[0][0] - (2. - frontLimb) / 4.) < 1e-12);
	QVERIFY(std::abs(visible[0][1] - (2. + frontLimb) / 4.) < 1e-12);
	QCOMPARE(unoccludedUnitSphereSegments(observer, Vec3d(-2., 0., -2.), Vec3d(2., 0., -2.), visible, true), 0);
	QCOMPARE(unoccludedUnitSphereSegments(observer, Vec3d(2., 0., 2.), Vec3d(3., 0., 2.), visible, true), 0);

	// A flat triangle in the z=0 plane, narrower than its bounding sphere.
	const QVector<Vec3f> vertices{Vec3f(-0.5f, -0.5f, 0.f), Vec3f(0.5f, -0.5f, 0.f), Vec3f(0.f, 0.5f, 0.f)};
	const QVector<unsigned int> indices{0, 1, 2};
	QVarLengthArray<Vec2d, 8> parts;
	// Behind the triangle: hidden only where the line of sight crosses it.
	unoccludedMeshSegments(observer, Vec3d(-2., 0., -1.), Vec3d(2., 0., -1.), vertices, indices, 1., parts);
	QCOMPARE(parts.size(), 2);
	QVERIFY(std::abs(parts[0][1] - (2. - 0.275) / 4.) < 1e-4);
	QVERIFY(std::abs(parts[1][0] - (2. + 0.275) / 4.) < 1e-4);
	// In front: fully visible, and only the overlapping part with onlyInFront.
	unoccludedMeshSegments(observer, Vec3d(-2., 0., 1.), Vec3d(2., 0., 1.), vertices, indices, 1., parts);
	QCOMPARE(parts.size(), 1);
	QCOMPARE(parts[0], Vec2d(0., 1.));
	unoccludedMeshSegments(observer, Vec3d(-2., 0., 1.), Vec3d(2., 0., 1.), vertices, indices, 1., parts, true);
	QCOMPARE(parts.size(), 1);
	QVERIFY(std::abs(parts[0][0] - (2. - 0.225) / 4.) < 1e-4);
	QVERIFY(std::abs(parts[0][1] - (2. + 0.225) / 4.) < 1e-4);

	// Adjacent orbit segments meeting at the body's center must stop at its limb.
	const double limb = 10. / std::sqrt(99.);
	QCOMPARE(unoccludedUnitSphereSegments(observer, Vec3d(-2., 0., 0.), Vec3d(0., 0., 0.), visible), 1);
	QCOMPARE(visible[0][0], 0.);
	QVERIFY(std::abs(visible[0][1] - (2. - limb) / 2.) < 1e-12);
	QCOMPARE(unoccludedUnitSphereSegments(observer, Vec3d(0., 0., 0.), Vec3d(2., 0., 0.), visible), 1);
	QVERIFY(std::abs(visible[0][0] - limb / 2.) < 1e-12);
	QCOMPARE(visible[0][1], 1.);

	// A planet's orbit can cross the Sun's entire apparent disk in one segment.
	const Vec3d earthObserver(0., 0., 215.);
	QCOMPARE(unoccludedUnitSphereSegments(earthObserver, Vec3d(-2., 0., -80.), Vec3d(2., 0., -80.), visible), 2);
	const double solarTangent = 295. / std::sqrt(215.*215. - 1.);
	QVERIFY(std::abs(visible[0][1] - (2. - solarTangent) / 4.) < 1e-12);
	QVERIFY(std::abs(visible[1][0] - (2. + solarTangent) / 4.) < 1e-12);
	QCOMPARE(unoccludedUnitSphereSegments(earthObserver, Vec3d(-2., 0., 80.), Vec3d(2., 0., 80.), visible), 1);
	QCOMPARE(visible[0][0], 0.);
	QCOMPARE(visible[0][1], 1.);
}

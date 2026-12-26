/*
 * Stellarium
 * Copyright (C) 2009 Fabien Chereau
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

#include "tests/testStelSphericalIndex.hpp"

#include <QObject>
#include <QDebug>
#include <QRandomGenerator>

#include <stdexcept>

#include "StelSphereGeometry.hpp"
#include "StelUtils.hpp"
#include "StelRegionObject.hpp"
#include "StelGeodesicGrid.hpp"
#include "modules/Nebula.hpp"
#include "modules/NebulaMgr.hpp"


QTEST_GUILESS_MAIN(TestStelSphericalIndex)

class TestRegionObject : public StelRegionObject
{
	public:
		TestRegionObject(SphericalRegionP reg) : region(reg) {;}
		virtual SphericalRegionP getRegion() const { return region; }
		virtual Vec3d getPointInRegion() const { return Vec3d(0,0,0); }
		SphericalRegionP region;
};

void TestStelSphericalIndex::initTestCase()
{
}

struct CountFuncObject
{
	CountFuncObject() : count(0) {;}
	void operator()(const StelRegionObject* /* obj */)
	{
		count++;
	}
	int count;
};

void TestStelSphericalIndex::testBase()
{
	StelSphericalIndex grid(10);
	grid.insert(StelRegionObjectP(new TestRegionObject(SphericalRegionP(new SphericalCap(Vec3d(1,0,0), 0.9)))));
	grid.insert(StelRegionObjectP(new TestRegionObject(SphericalRegionP(new SphericalCap(Vec3d(-1,0,0), 0.99)))));
	CountFuncObject countFunc;
	grid.processIntersectingRegions(&(*SphericalRegionP(new SphericalCap(Vec3d(1,0,0), 0.5))), countFunc);
	grid.processIntersectingRegions(&(*SphericalRegionP(new SphericalCap(Vec3d(1,0,0), 0.95))), countFunc);
	QVERIFY(countFunc.count==2);
	countFunc.count=0;
	grid.processIntersectingRegions(&(*SphericalRegionP(new SphericalCap(Vec3d(0,1,0), 0.99))), countFunc);
	QVERIFY(countFunc.count==0);
	
	// Process all
	countFunc.count=0;
	grid.processAll(countFunc);
	QVERIFY(countFunc.count==2);
	
	// Clear
	grid.clear();
	countFunc.count=0;
	grid.processAll(countFunc);
	QVERIFY(countFunc.count==0);
	
	QVector<Vec3d> c1(4);
	StelUtils::spheToRect(-0.5, -0.5, c1[3]);
	StelUtils::spheToRect( 0.5, -0.5, c1[2]);
	StelUtils::spheToRect( 0.5,  0.5, c1[1]);
	StelUtils::spheToRect(-0.5,  0.5, c1[0]);
	SphericalConvexPolygon bigSquareConvex;
	bigSquareConvex.setContour(c1);

	/*
	 * Unit test for spherical polygon was added in 2019
	SphericalPolygon bigConvex;
	bigConvex.setContour(c1);
	*/
	
	// try with many elements
	for (int i=0;i<10000;++i)
	{
		grid.insert(StelRegionObjectP(new TestRegionObject(SphericalRegionP(new SphericalCap(Vec3d(1,0,0), 0.99)))));
		grid.insert(StelRegionObjectP(new TestRegionObject(SphericalRegionP(new SphericalPoint(Vec3d(1,0,0))))));
		grid.insert(StelRegionObjectP(new TestRegionObject(SphericalRegionP(new SphericalConvexPolygon(c1)))));
		//grid.insert(StelRegionObjectP(new TestRegionObject(SphericalRegionP(new SphericalPolygon(c1)))));
	}
	int j = 30000;
	countFunc.count=0;
	grid.processIntersectingRegions(&(*SphericalRegionP(new SphericalCap(Vec3d(1,0,0), 0.5))), countFunc);
	qDebug() << countFunc.count;
	QVERIFY(countFunc.count==j);
	countFunc.count=0;
	grid.processIntersectingRegions(&(*SphericalRegionP(new SphericalConvexPolygon(c1))), countFunc);
	qDebug() << countFunc.count;
	QVERIFY(countFunc.count==j);
	/*
	 * Disable unit test for spherical polygon
	 * FIXME: why it works for GCC/MSVC/Clang and not for AppleClang?
	countFunc.count=0;
	grid.processIntersectingRegions(&(*SphericalRegionP(new SphericalPolygon(c1))), countFunc);
	qDebug() << countFunc.count;
	QVERIFY(countFunc.count==j);
	*/
}


class TestPointObject : public StelRegionObject
{
	public:
		TestPointObject(const Vec3d& aPos, float aThreshold) : pos(aPos), point(new SphericalPoint(aPos)), threshold(aThreshold) {;}
		SphericalRegionP getRegion() const override { return point; }
		Vec3d getPointInRegion() const override { return pos; }
		Vec3d pos;
		SphericalRegionP point;
		float threshold;
};

struct CollectFuncObject
{
	void operator()(const StelRegionObject* obj)
	{
		objects.append(obj);
	}
	QVector<const StelRegionObject*> objects;
};

struct ThresholdFilterFuncObject
{
	ThresholdFilterFuncObject(float aMaxThreshold) : maxThreshold(aMaxThreshold) {;}
	void operator()(const StelRegionObject* obj)
	{
		if (static_cast<const TestPointObject*>(obj)->threshold <= maxThreshold)
			objects.append(obj);
	}
	float maxThreshold;
	QVector<const StelRegionObject*> objects;
};

void TestStelSphericalIndex::testThresholdLimitedProcessing()
{
	// 20000 points into an index with at most 20 objects per node and a maximum level of 7, so that the tree is split down to several levels.
	// A fixed seed keeps the test reproducible. The points are uniform over the sphere (uniform
	// longitude and sin(latitude)), so every part of the tree is populated, and their insertion
	// order is unrelated to their position. The thresholds are multiples of 0.01 from -2.00
	// to 20.99, like DSO magnitude limits, so that some of the limits tested below fall exactly
	// on a threshold and check that the comparison is inclusive.
	QRandomGenerator rng(4437);
	StelSphericalIndex grid(20);
	QVector<StelRegionObjectP> objects;
	for (int i=0;i<20000;++i)
	{
		Vec3d pos;
		const double longitude = 2.*M_PI*rng.generateDouble();
		const double latitude = std::asin(2.*rng.generateDouble()-1.);
		StelUtils::spheToRect(longitude, latitude, pos);
		const float threshold = static_cast<float>(rng.bounded(-200, 2100))/100.f;
		StelRegionObjectP obj(new TestPointObject(pos, threshold));
		objects.append(obj);
		grid.insert(obj, threshold);
	}

	Vec3d capCenter(1., 0.3, 0.2);
	capCenter.normalize();
	const SphericalRegionP region(new SphericalCap(capCenter, 0.7));
	for (float maxThreshold : {-3.f, -2.f, 0.f, 3.5f, 9.99f, 21.f})
	{
		// Reference: all objects of the region, filtered by threshold afterwards
		ThresholdFilterFuncObject reference(maxThreshold);
		grid.processIntersectingPointInRegions(region.data(), reference);
		CollectFuncObject limited;
		grid.processIntersectingPointInRegions(region.data(), maxThreshold, limited);
		// Same objects in the same order
		QCOMPARE(limited.objects, reference.objects);

		ThresholdFilterFuncObject referenceAll(maxThreshold);
		grid.processAll(referenceAll);
		CollectFuncObject limitedAll;
		grid.processIntersectingPointInRegions(AllSkySphericalRegion::staticInstance.data(), maxThreshold, limitedAll);
		QCOMPARE(limitedAll.objects, referenceAll.objects);
	}

	// Changing the thresholds keeps the processing order and uses the new thresholds
	auto negatedThreshold = [](const StelRegionObject* obj) { return -static_cast<const TestPointObject*>(obj)->threshold; };
	grid.updateThresholds(negatedThreshold);
	for (auto& obj : objects)
		static_cast<TestPointObject*>(obj.data())->threshold = -static_cast<TestPointObject*>(obj.data())->threshold;
	for (float maxThreshold : {-21.f, -10.f, 0.f, 1.5f, 2.f})
	{
		ThresholdFilterFuncObject reference(maxThreshold);
		grid.processIntersectingPointInRegions(region.data(), reference);
		CollectFuncObject limited;
		grid.processIntersectingPointInRegions(region.data(), maxThreshold, limited);
		QCOMPARE(limited.objects, reference.objects);
	}
}

void TestStelSphericalIndex::testAberratedPointSelection()
{
	const SphericalCap viewport(Vec3d(0., 0., 1.), std::cos(30.*M_PI_180));
	const Vec3d velocity(-0.5, 0., 0.);
	const Vec3d original(std::sin(55.*M_PI_180), 0., std::cos(55.*M_PI_180));
	Vec3d apparent = original + velocity;
	apparent.normalize();
	QVERIFY(viewport.contains(apparent));

	StelSphericalIndex grid(1);
	StelRegionObjectP shifted(new TestPointObject(original, 1.f));
	grid.insert(shifted, 1.f);
	grid.insert(StelRegionObjectP(new TestPointObject(Vec3d(0., 0., -1.), 1.f)), 1.f);
	CollectFuncObject before;
	grid.processIntersectingPointInRegions(&viewport, 2.f, before);
	QVERIFY(before.objects.isEmpty());
	const SphericalCap expanded = viewport.enlargedForAberration(velocity);
	CollectFuncObject after;
	grid.processIntersectingPointInRegions(&expanded, 2.f, after);
	QCOMPARE(after.objects.size(), 1);
	QCOMPARE(after.objects.first(), shifted.data());
}

void TestStelSphericalIndex::testAberratedStarZones()
{
	constexpr int level = 5;
	const StelGeodesicGrid grid(level);
	const QVector<Vec3d> velocities{
		Vec3d(0., 0., 0.), Vec3d(0., 0.0001, 0.), Vec3d(0.7, 0.3, 0.),
		Vec3d(1.1, 0.2, 0.1), Vec3d(2., 0., 0.), Vec3d(-1., 0., 0.)
	};
	QRandomGenerator random(123456);
	for (const Vec3d& velocity : velocities)
	{
		for (int i=0; i<80; ++i)
		{
			Vec3f original(static_cast<float>(2.*random.generateDouble()-1.),
			               static_cast<float>(2.*random.generateDouble()-1.),
			               static_cast<float>(2.*random.generateDouble()-1.));
			original.normalize();
			Vec3d apparent = original.toVec3d();
			apparent.normalize();
			apparent += velocity;
			apparent.normalize();
			Vec3d tangent = apparent ^ Vec3d(0., 0., 1.);
			if (tangent.normSquared() < 1.e-12)
				tangent = apparent ^ Vec3d(0., 1., 0.);
			tangent.normalize();
			const double offset = (i%2 ? 0.019 : 0.)*M_PI_180;
			const Vec3d click = apparent*std::cos(offset) + tangent*std::sin(offset);
			const auto zones = grid.searchAround(SphericalCap(click, std::cos(0.02*M_PI_180)), level, velocity);
			for (int l=0; l<=level; ++l)
			{
				const int zone = grid.getZoneNumberForPoint(original, l);
				QVERIFY(zone >= 0);
				QVERIFY2(zones[l].contains(zone), "The apparent star's catalog zone was excluded");
			}
			if (velocity == Vec3d(0.7, 0.3, 0.))
				QVERIFY2(zones[level].size() < 150, "A narrow search selected too many star zones");
		}
	}
}

class TestSelectionNebula : public Nebula
{
public:
	TestSelectionNebula(const Vec3d& catalogPosition, const Vec3d& velocity)
		: position(catalogPosition), shift(velocity) {}
	Vec3d getJ2000EquatorialPos(const StelCore*) const override
	{
		Vec3d apparent = position + shift;
		apparent.normalize();
		return apparent;
	}
	Vec3d position;
	Vec3d shift;
};

void TestStelSphericalIndex::testAberratedNebulaSelection()
{
	NebulaMgr manager;
	manager.setFlagShow(true);
	const Vec3d direction(1., 0., 0.);
	QSharedPointer<TestSelectionNebula> nebula(new TestSelectionNebula(direction, Vec3d(0.)));
	nebula->XYZ = direction;
	manager.dsoArray.append(nebula);
	QCOMPARE(manager.searchAround(direction, 0.1, nullptr).size(), 1);

	for (const Vec3d& velocity : {Vec3d(0., 0.0001, 0.), Vec3d(0., 0.5, 0.), Vec3d(0., 2., 0.)})
	{
		nebula->shift = velocity;
		const Vec3d apparent = nebula->getJ2000EquatorialPos(nullptr);
		QCOMPARE(manager.searchAround(apparent, 0.001, nullptr).size(), 1);
		QVERIFY(manager.searchAround(direction, 0.001, nullptr).isEmpty());
	}
	manager.setFlagShow(false);
	QVERIFY(manager.searchAround(direction, 1., nullptr).isEmpty());
}

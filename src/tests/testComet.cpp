/*
 * Stellarium
 * Copyright (C) 2026 Miodrag Obradovic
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

#include "tests/testComet.hpp"
#include "Comet.hpp"
#include "Orbit.hpp"

#include <cmath>

QTEST_GUILESS_MAIN(TestComet)

void TestComet::testDustTailDirection_data()
{
	QTest::addColumn<double>("q");
	QTest::addColumn<double>("e");
	QTest::addColumn<double>("inclination");
	QTest::addColumn<double>("ascendingNode");
	QTest::addColumn<double>("argOfPericenter");
	QTest::addColumn<double>("days"); // from perihelion

	QTest::newRow("Hale-Bopp, 1997-04-11")         << 0.91413353 << 0.99508172 <<  89.43015 << 282.47085 << 130.58949 << 10.;
	QTest::newRow("McNaught, 2007-01-19")          << 0.17073644 << 1.00001907 <<  77.83699 << 267.41479 << 155.97496 <<  7.;
	QTest::newRow("McNaught, 2007-02-11")          << 0.17073644 << 1.00001907 <<  77.83699 << 267.41479 << 155.97496 << 30.;
	QTest::newRow("NEOWISE, 2020-07-18")           << 0.294934   << 0.999132   << 128.9699  <<  61.0213  <<  37.2926  << 15.;
	QTest::newRow("Tsuchinshan-ATLAS, 2024-10-12") << 0.391423   << 1.000093   << 139.1121  <<  21.5595  << 308.4925  << 15.;
}

void TestComet::testDustTailDirection()
{
	QFETCH(double, q);
	QFETCH(double, e);
	QFETCH(double, inclination);
	QFETCH(double, ascendingNode);
	QFETCH(double, argOfPericenter);
	QFETCH(double, days);

	const double gaussK = 0.01720209895;
	const double meanMotion = gaussK/std::pow(q/std::fabs(1.-e), 1.5);
	KeplerOrbit orbit(0., q, e, inclination*M_PI_180, ascendingNode*M_PI_180, argOfPericenter*M_PI_180, 0., 1000., meanMotion, 0., 0., 0., 1.);
	double pos[3];
	orbit.positionAtTimevInVSOP87Coordinates(days, pos);
	const Vec3d velocity = orbit.getVelocity();

	// Same antisolar rotation as in Comet::update()
	Vec3d antisolar(pos[0], pos[1], pos[2]);
	antisolar.normalize();
	const Vec3d zAxis(0., 0., 1.);
	const Mat4d gasTailRot = Mat4d::rotation(zAxis^antisolar, std::acos(zAxis.dot(antisolar)));

	Vec3d dustAxis = zAxis;
	dustAxis.transfo4d(Comet::computeDustTailRotation(gasTailRot, velocity));

	// The dust tail must be tilted from the antisolar direction to exactly the side opposite of the motion.
	Vec3d bend = dustAxis - antisolar*dustAxis.dot(antisolar);
	Vec3d trailing = antisolar*velocity.dot(antisolar) - velocity;
	bend.normalize();
	trailing.normalize();
	const double error = std::acos(qBound(-1., bend.dot(trailing), 1.))*M_180_PI;
	QVERIFY2(error < 0.01, qPrintable(QString("Dust tail bends %1 degrees away from the trailing side").arg(error)));
}

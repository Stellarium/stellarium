/*
 * Stellarium
 * Copyright (C) 2026 gordovsilva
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
#include <QtEndian>

#include <cmath>
#include <cstring>
#include <type_traits>

#include "tests/testStarMagnitude.hpp"
#include "modules/Star.hpp"
#include "modules/StarWrapper.hpp"
#include "StelUtils.hpp"

QTEST_GUILESS_MAIN(TestStarMagnitude)

namespace
{
// Altair-like astrometry (Hipparcos): approaching us at 26.1 km/s
const double ALTAIR_RA     = 297.6958;  // deg
const double ALTAIR_DEC    = 8.8683;    // deg
const double ALTAIR_PLX    = 194.95;    // mas
const double ALTAIR_PLXERR = 0.57;      // mas
const double ALTAIR_PMRA   = 536.23;    // mas/yr (includes cos(dec))
const double ALTAIR_PMDEC  = 385.29;    // mas/yr
const double ALTAIR_RV     = -26.1;     // km/s
const double ALTAIR_VMAG   = 0.76;      // mag, at catalog epoch

//! Build a Star1 record in memory, encoded like the binary star catalogs.
//! Layout: see Star1::Data in Star.hpp (48 bytes, little-endian).
Star1 makeStar1(double raDeg, double decDeg, double plx, double plxErr,
		double pmra, double pmdec, double rv, double vmag)
{
	static_assert(std::is_trivially_copyable<Star1>::value, "Star1 must be trivially copyable");
	static_assert(sizeof(Star1) == 48, "Star1 layout changed, update this test");

	const double ra = raDeg * M_PI / 180.;
	const double de = decDeg * M_PI / 180.;
	// unit position vector, and proper motion vector in the tangent plane (mas/yr)
	const double r[3] = { std::cos(de) * std::cos(ra), std::cos(de) * std::sin(ra), std::sin(de) };
	const double p[3] = { -std::sin(ra), std::cos(ra), 0. };
	const double q[3] = { -std::sin(de) * std::cos(ra), -std::sin(de) * std::sin(ra), std::cos(de) };

	unsigned char buf[48] = {};
	auto put32 = [&buf](int offset, qint32 value) { qToLittleEndian(value, buf + offset); };
	auto put16 = [&buf](int offset, qint16 value) { qToLittleEndian(value, buf + offset); };
	auto putU16 = [&buf](int offset, quint16 value) { qToLittleEndian(value, buf + offset); };

	// bytes 0-7: Gaia ID (0, i.e. a Hipparcos-only star)
	for (int i = 0; i < 3; i++)
	{
		put32(8 + 4 * i, static_cast<qint32>(std::lround(r[i] * 2.e9)));                             // x0..x2, internal units
		put32(20 + 4 * i, static_cast<qint32>(std::lround((pmra * p[i] + pmdec * q[i]) * 1000.)));   // dx0..dx2, uas/yr
	}
	put16(32, 0);                                                     // B-V, milli-mag
	put16(34, static_cast<qint16>(std::lround(vmag * 1000.)));        // V, milli-mag
	putU16(36, static_cast<quint16>(std::lround(plx / 0.02)));        // parallax, 20 uas
	putU16(38, static_cast<quint16>(std::lround(plxErr / 0.01)));     // parallax error, 10 uas
	put16(40, static_cast<qint16>(std::lround(rv * 10.)));            // radial velocity, 100 m/s
	// bytes 42-47: spectral type, object type, HIP number: unused here

	Star1 star;
	std::memcpy(static_cast<void*>(&star), buf, sizeof(buf));
	return star;
}

Star1 makeAltair(double rv = ALTAIR_RV)
{
	return makeStar1(ALTAIR_RA, ALTAIR_DEC, ALTAIR_PLX, ALTAIR_PLXERR, ALTAIR_PMRA, ALTAIR_PMDEC, rv, ALTAIR_VMAG);
}

//! Expected magnitude change from straight-line motion, computed in parsecs:
//! d(t)/d0 = sqrt((1 + vr*t/d0)^2 + (mu*t)^2), offset = 5*log10(d(t)/d0).
//! Deliberately uses different units than Star::getMagOffset() to check its unit conversions.
double expectedMagOffset(double plx, double pmra, double pmdec, double rv, double years)
{
	const double parsecKm = AU * 648000. / M_PI;
	const double d0       = 1000. / plx;                                   // pc
	const double vr       = rv * JYEAR_SECONDS / parsecKm;                 // pc/yr
	const double mu       = std::hypot(pmra, pmdec) * MAS2RAD;             // rad/yr
	const double ratio    = std::hypot(1. + vr * years / d0, mu * years);  // d(t)/d0
	return 5. * std::log10(ratio);
}

// Alpha Centauri A (HIP 71683): its record in stars/hip_gaia3/stars_0_0v0_21.cat, and its row in
// stars/hip_gaia3/binary_orbitparam.dat
Star1 makeAlphaCenA(double rv = -15.3)
{
	return makeStar1(219.8685, -60.8319, 742.12, 1.40, -3680.37, 475.73, rv, 0.01);
}

binaryorbitstar alphaCenOrbit()
{
	binaryorbitstar bso{};
	bso.hip              = 71683;
	bso.primary          = true;
	bso.binary_period    = 29133.0705;
	bso.eccentricity     = 0.51947f;
	bso.inclination      = 1.3830512591578665f;
	bso.big_omega        = 3.5791990569423318f;
	bso.small_omega      = 4.040768830924752f;
	bso.periastron_epoch = 2435314.751;
	bso.semi_major       = 17.493;
	bso.bary_distance    = 1.3318948868555294;  // pc
	bso.data_epoch       = 2458667.375;
	bso.bary_ra          = 3.8372620814033906;
	bso.bary_dec         = -1.0617122668888785;
	bso.bary_rv          = -22.39;    // km/s
	bso.bary_pmra        = -3639.95;  // mas/yr
	bso.bary_pmdec       = 700.4;     // mas/yr
	bso.primary_mass     = 1.0788f;
	bso.secondary_mass   = 0.9092f;
	return bso;
}
} // namespace

void TestStarMagnitude::testZeroAtCatalogEpoch()
{
	const Star1 altair = makeAltair();
	QVERIFY(altair.getPreciseAstrometricFlag());
	QVERIFY(std::fabs(altair.getMagOffset(0.)) < 1e-6f);
}

void TestStarMagnitude::testApproachingStar()
{
	const Star1 altair = makeAltair();
	for (const double years : { 1000., 10000., 50000., -10000., -50000. })
	{
		const double expected = expectedMagOffset(ALTAIR_PLX, ALTAIR_PMRA, ALTAIR_PMDEC, ALTAIR_RV, years);
		const double actual   = altair.getMagOffset(years);
		QVERIFY2(std::fabs(actual - expected) < 1e-3,
			 qPrintable(QString("dyrs=%1: offset %2, expected %3").arg(years).arg(actual).arg(expected)));
	}
	// Issue case: about 10,000 years from now Altair is ~0.115 mag brighter; in the past it was fainter
	QVERIFY(std::fabs(altair.getMagOffset(10000.) - (-0.115)) < 0.002);
	QVERIFY(altair.getMagOffset(-10000.) > 0.f);
}

void TestStarMagnitude::testRecedingStar()
{
	const double rv = -ALTAIR_RV;
	const Star1 receding = makeAltair(rv);
	for (const double years : { 10000., -10000. })
	{
		const double expected = expectedMagOffset(ALTAIR_PLX, ALTAIR_PMRA, ALTAIR_PMDEC, rv, years);
		QVERIFY2(std::fabs(receding.getMagOffset(years) - expected) < 1e-3,
			 qPrintable(QString("dyrs=%1: offset %2, expected %3").arg(years).arg(receding.getMagOffset(years)).arg(expected)));
	}
	// moving away: fainter in the future, brighter in the past
	QVERIFY(receding.getMagOffset(10000.) > 0.f);
	QVERIFY(receding.getMagOffset(-10000.) < 0.f);
}

void TestStarMagnitude::testMatchesFull6DSolution()
{
	// getMagOffset() must agree with the parallax from getFull6DSolution() (validated against astropy
	// in testAstrometry), which the info panel used to compute this offset on its own.
	const Star1 altair = makeAltair();
	for (const float years : { -50000.f, -5000.f, 5000.f, 10000.f, 50000.f })
	{
		double RA, DE, Plx, pmra, pmdec, RV;
		altair.getFull6DSolution(RA, DE, Plx, pmra, pmdec, RV, years);
		const double expected = 5. * std::log10(altair.getPlx() / Plx);
		QVERIFY2(std::fabs(altair.getMagOffset(years) - expected) < 1e-4,
			 qPrintable(QString("dyrs=%1: offset %2, from 6D solution %3").arg(years).arg(altair.getMagOffset(years)).arg(expected)));
	}
}

void TestStarMagnitude::testNoPreciseAstrometry()
{
	// Same rule as the sky renderer (ZoneArray::draw): no offset without precise astrometry
	const Star1 noRV = makeAltair(0.);
	QVERIFY(!noRV.getPreciseAstrometricFlag());
	QCOMPARE(noRV.getMagOffset(10000.), 0.f);

	// parallax / error <= 5: distance too uncertain to extrapolate
	const Star1 poorPlx = makeStar1(ALTAIR_RA, ALTAIR_DEC, 2.0, 1.0, ALTAIR_PMRA, ALTAIR_PMDEC, ALTAIR_RV, ALTAIR_VMAG);
	QVERIFY(!poorPlx.getPreciseAstrometricFlag());
	QCOMPARE(poorPlx.getMagOffset(10000.), 0.f);
}

void TestStarMagnitude::testVMagnitudeWithoutCore()
{
	// Constellation::getBrightestStarInConstellation() calls getVMagnitude(nullptr) on stars:
	// it must not crash and must return the catalog magnitude.
	const Star1 altair = makeAltair();
	StarWrapper1 wrapper(nullptr, nullptr, &altair);
	const StelObject& object = wrapper;
	QVERIFY(std::fabs(object.getVMagnitude(nullptr) - static_cast<float>(ALTAIR_VMAG)) < 1e-4f);
}

void TestStarMagnitude::testBinaryFollowsBarycentre()
{
	// Members of a binary with orbital elements take their distance from the barycentre's motion,
	// like getBinaryOrbit() does for the position and the distance shown in the info panel.
	const Star1 alphaCenA = makeAlphaCenA();
	const binaryorbitstar bso = alphaCenOrbit();
	const double baryPlx = 1000. / bso.bary_distance;
	const double toCatalogEpoch = (STAR_CATALOG_JDEPOCH - bso.data_epoch) / 365.25;  // years after the orbit data epoch

	QVERIFY(std::fabs(alphaCenA.getMagOffset(0., bso)) < 1e-6f);
	for (const double years : { 1000., 10000., -10000. })
	{
		const double expected = expectedMagOffset(baryPlx, bso.bary_pmra, bso.bary_pmdec, bso.bary_rv, toCatalogEpoch + years)
				      - expectedMagOffset(baryPlx, bso.bary_pmra, bso.bary_pmdec, bso.bary_rv, toCatalogEpoch);
		QVERIFY2(std::fabs(alphaCenA.getMagOffset(years, bso) - expected) < 1e-3,
			 qPrintable(QString("dyrs=%1: offset %2, expected %3").arg(years).arg(alphaCenA.getMagOffset(years, bso)).arg(expected)));
	}
	// Review case (PR #5219): 10,000 years from now Alpha Cen A is ~0.36 mag brighter with the
	// barycentre's motion, but only ~0.2 mag with the star's own (orbit-perturbed) catalog motion.
	const float binaryOffset = alphaCenA.getMagOffset(10000., bso);
	const float singleOffset = alphaCenA.getMagOffset(10000., binaryorbitstar{});
	QVERIFY2(binaryOffset < -0.33f && singleOffset > -0.25f,
		 qPrintable(QString("binary %1, single %2").arg(binaryOffset).arg(singleOffset)));

	// The barycentre's motion is used even without precise astrometry for the star itself
	const Star1 noRV = makeAlphaCenA(0.);
	QVERIFY(!noRV.getPreciseAstrometricFlag());
	QCOMPARE(noRV.getMagOffset(10000., bso), binaryOffset);
}

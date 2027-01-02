/*
 * Stellarium
 * Copyright (C) 2002 Fabien Chereau (some old code from the Planet class)
 * Copyright (C) 2010 Bogdan Marinov
 * Copyright (C) 2013-14 Georg Zotti (accuracy&speedup)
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
 
#include "MinorPlanet.hpp"
#include "Orbit.hpp"
#include "StelCore.hpp"
#include "StelLocaleMgr.hpp"
#include "StelTranslator.hpp"

#include <QRegularExpression>
#include <QDebug>
#include <QElapsedTimer>
#include <QtMath>
#include <algorithm>

MinorPlanet::MinorPlanet(const QString& englishName,
			 double radius,
			 double oblateness,
			 Vec3f halocolor,
			 float albedo,
			 float roughness,
			 const QString& atexMapName,
			 const QString& anormalMapName,
			 const QString& ahorizonMapName,
			 const QString& aobjModelName,
			 posFuncType coordFunc,
			 KeplerOrbit* orbitPtr,
			 OsculatingFunctType *osculatingFunc,
			 bool acloseOrbit,
			 bool hidden,
			 const QString &pTypeStr)
	: Planet (englishName,
		  radius,
		  oblateness,
		  halocolor,
		  albedo,
		  roughness,
		  atexMapName,
		  anormalMapName,
		  ahorizonMapName,
		  aobjModelName,
		  coordFunc,
		  orbitPtr,
		  osculatingFunc,
		  acloseOrbit,
		  hidden,
		  false, //No atmosphere
		  true,  //Halo
		  pTypeStr),
	minorPlanetNumber(0),
	slopeParameter(-10.0f), // -10 == mark as uninitialized: used in getVMagnitude()
	nameIsIAUDesignation(false),
	iauDesignationText(QString()),
	extraDesignations(),
	properName(englishName),
	b_v(99.f),
	specT(QString()),
	specB(QString())
{
	//Try to handle an occasional naming conflict between a moon and asteroid. Conflicting names are also shown with appended *.
	if (englishName.endsWith('*'))
		properName = englishName.left(englishName.length() - 1);

	//Try to detect IAU provisional designation
	QString iauDesignation = renderIAUDesignationinHtml(englishName);
	if (!iauDesignation.isEmpty())
	{
		nameIsIAUDesignation = true;
		iauDesignationHtml = iauDesignation;
	}
}

MinorPlanet::~MinorPlanet()
{
	// Clear orbitPtr so Planet::~Planet() does not dereference a dangling
	// pointer. activeEpochOrbit (unique_ptr) deletes the KeplerOrbit
	// automatically when this MinorPlanet is destroyed.
	if (orbitPtr == activeEpochOrbit.get())
		orbitPtr = nullptr;
}

void MinorPlanet::setSpectralType(const QString &sT, const QString &sB)
{
	specT = sT;
	specB = sB;
}

void MinorPlanet::setColorIndexBV(float bv)
{
	b_v = bv;
}

void MinorPlanet::setMinorPlanetNumber(int number)
{
	if (minorPlanetNumber)
		return;

	minorPlanetNumber = number;
}

void MinorPlanet::setAbsoluteMagnitudeAndSlope(const float magnitude, const float slope)
{
	if ((slope < -1.0f) || (slope > 2.0f))
	{
		// G "should" be between 0 and 1, but may be somewhat outside.
		qWarning() << "MinorPlanet::setAbsoluteMagnitudeAndSlope(): Suspect slope parameter value" <<
			    QString::number(slope, 'f', 2) << "for" << getEnglishName() <<
			    ", expected between -1 and 2, mostly [0..1])";
		return;
	}
	absoluteMagnitude = magnitude;
	slopeParameter = slope;
}

void MinorPlanet::updateEquatorialRadius(void)
{
	if (absoluteMagnitude <= -99.f)
	{
		qWarning() << "MinorPlanet::updateEquatorialRadius():" <<
				"invalid absoluteMagnitude for" << getEnglishName();
		return;
	}
	if (equatorialRadius <= 0.)
	{
		if (albedo <= 0.0f)
		{
			// ESA NEOCC and NASA CNEOS assume albedo between 0.05 and 0.25
			// https://neo.ssa.esa.int/definitions-assumptions
			albedo = 0.15f;
		}
		// Estimate as described at http://www.physics.sfasu.edu/astro/asteroids/sizemagnitude.html
		float diameterKm = 1329.f / std::sqrt(albedo) * std::pow(10.f, -0.2f * absoluteMagnitude);
		equatorialRadius = 0.5 * diameterKm / AU;
	}
}

void MinorPlanet::setIAUDesignation(const QString &designation)
{
	//TODO: This feature has to be implemented better, anyway.
	if (!designation.isEmpty())
	{
		iauDesignationHtml = renderIAUDesignationinHtml(designation);
		iauDesignationText = designation;
		nameIsIAUDesignation = false;
	}
}

QString MinorPlanet::getEnglishName() const
{
	return (minorPlanetNumber ? QString("(%1) %2").arg(QString::number(minorPlanetNumber), englishName) : englishName);
}

QString MinorPlanet::getNameI18n() const
{
	return (minorPlanetNumber ? QString("(%1) %2").arg(QString::number(minorPlanetNumber), nameI18) : nameI18);
}

QString MinorPlanet::getInfoStringName(const StelCore *core, const InfoStringGroup& flags) const
{
	Q_UNUSED(core) Q_UNUSED(flags)
	// rtl tracks the right-to-left status of the text in the current position.
	const bool rtl = StelApp::getInstance().getLocaleMgr().isSkyRTL();
	QString str;
	QTextStream oss(&str);

	oss << (rtl ? "<h2 dir=\"rtl\">" : "<h2 dir=\"ltr\">");
	if (nameIsIAUDesignation)
	{
		if (minorPlanetNumber)
			oss << QString("(%1) ").arg(minorPlanetNumber);
		oss << iauDesignationHtml;
	}
	else
		oss << getNameI18n();  // UI translation can differ from sky translation

	QStringList designations;
	if (!nameIsIAUDesignation && !iauDesignationHtml.isEmpty())
		designations << iauDesignationHtml;
	if (!getExtraDesignations().isEmpty())
		designations << getExtraDesignations();
	if (!designations.isEmpty())
		oss << QString(" (%1)").arg(designations.join(" - "));

	oss.setRealNumberNotation(QTextStream::FixedNotation);
	oss.setRealNumberPrecision(1);
	if (sphereScale != 1.)
		oss << " (\u00D7" << sphereScale << ")";

	oss << "</h2>";

	return str;
}

QString MinorPlanet::getNarrationName(const StelCore *core, const InfoStringGroup& flags) const
{
	Q_UNUSED(core) Q_UNUSED(flags)
	QString str;
	QTextStream oss(&str);

	oss << getNameI18n();  // UI translation can differ from sky translation

	QStringList designations;
	if (!nameIsIAUDesignation && !iauDesignationHtml.isEmpty())
		designations << iauDesignationHtml;
	if (!getExtraDesignations().isEmpty())
		designations << getExtraDesignations();
	if (!designations.isEmpty())
		oss << QString(" (%1)").arg(designations.join(q_(" or ")));

	if (sphereScale != 1.)
		oss << " (" << QString(qc_("magnified %1 times", "object narration")).arg(StelUtils::narrateDecimal(sphereScale, 1)) << ")";

	oss << " . . ";

	return str;
}

QString MinorPlanet::getInfoStringExtra(const StelCore *core, const InfoStringGroup& flags) const
{
	Q_UNUSED(core)
	QString str;
	QTextStream oss(&str);
	if (flags&Extra)
	{
		oss << Planet::getInfoStringExtra(core, flags);
		if (!specT.isEmpty())
			// TRANSLATORS: Tholen spectral taxonomic classification of asteroids
			oss << QString("%1: %2<br/>").arg(q_("Tholen spectral type"), specT);

		if (!specB.isEmpty())
			// TRANSLATORS: SMASSII spectral taxonomic classification of asteroids
			oss << QString("%1: %2<br/>").arg(q_("SMASSII spectral type"), specB);
	}
	return str;
}

QString MinorPlanet::getNarrationExtra(const StelCore *core, const InfoStringGroup& flags) const
{
	Q_UNUSED(core)
	QString str;
	QTextStream oss(&str);
	if (flags&Extra)
	{
		oss << Planet::getNarrationExtra(core, flags);
		if (!specT.isEmpty())
			// TRANSLATORS: Tholen spectral taxonomic classification of asteroids
			oss << QString(qc_("Its Tholen spectral type is %1", "planet narration")).arg(specT) << ". ";

		if (!specB.isEmpty())
			// TRANSLATORS: SMASSII spectral taxonomic classification of asteroids
			oss << QString(qc_("Its SMASSII spectral type is", "planet narration")).arg(specB) << ". ";
	}
	return str;
}

double MinorPlanet::getSiderealPeriod() const
{
	return static_cast<KeplerOrbit*>(orbitPtr)->calculateSiderealPeriod();
}

float MinorPlanet::getVMagnitude(const StelCore* core) const
{
	return getVMagnitude(core, 1.);
}
float MinorPlanet::getVMagnitude(const StelCore* core, const double eclipseFactor) const
{
	//If the H-G system is not used, use the default radius/albedo mechanism
	if (slopeParameter < -9.99f) // G can be somewhat <0! Set to -10 to mark invalid.
	{
		return Planet::getVMagnitude(core, eclipseFactor);
	}

	//Calculate phase angle
	//(Code copied from Planet::getVMagnitude())
	//(this is actually vector subtraction + the cosine theorem :))
	Vec3d observerHelioPos;
	if (core->getCurrentPlanet()->getPlanetType()==Planet::isObserver)

		observerHelioPos = Vec3d(0.f,0.f,0.f);
	else
		observerHelioPos = core->getObserverHeliocentricEclipticPos();
	// Use double: near opposition cos_chi~1, and float would give a phase angle uncertain by 0.02 degrees, or even NaN.
	const double observerRq = observerHelioPos.normSquared();
	const Vec3d& planetHelioPos = getHeliocentricEclipticPos();
	const double planetRq = planetHelioPos.normSquared();
	const double observerPlanetRq = (observerHelioPos - planetHelioPos).normSquared();
	const double cos_chi = (observerPlanetRq + planetRq - observerRq)/(2.0*std::sqrt(observerPlanetRq*planetRq));
	const float phaseAngle = static_cast<float>(std::acos(qBound(-1., cos_chi, 1.))); // rounding errors may lead to |cos_chi|>1

	//Calculate reduced magnitude (magnitude without the influence of distance)
	//Source of the formulae: http://www.britastro.org/asteroids/dymock4.pdf
	// Same model as in Explanatory Supplement 2013, p.423
	const float tanPhaseAngleHalf=std::tan(phaseAngle*0.5f);
	const float phi1 = std::exp(-3.33f * std::pow(tanPhaseAngleHalf, 0.63f));
	const float phi2 = std::exp(-1.87f * std::pow(tanPhaseAngleHalf, 1.22f));
	float reducedMagnitude = absoluteMagnitude - 2.5f * std::log10( (1.0f - slopeParameter) * phi1 + slopeParameter * phi2 );

	//Calculate apparent magnitude
	float apparentMagnitude = reducedMagnitude + 5.0f * static_cast<float>(std::log10(std::sqrt(planetRq * observerPlanetRq)));

	return apparentMagnitude;
}

void MinorPlanet::translateName(const StelTranslator &translator)
{
	nameI18 = translator.qtranslate(properName, "minor planet");
	if (englishName.endsWith('*'))
		nameI18.append('*');
}

QString MinorPlanet::renderIAUDesignationinHtml(const QString &plainTextName)
{
	static const QRegularExpression provisionalDesignationPattern("^(\\d{4}\\s[A-Z]{2})(\\d*)$");
	QRegularExpressionMatch match=provisionalDesignationPattern.match(plainTextName);
	if (plainTextName.indexOf(provisionalDesignationPattern) == 0)
	{
		QString main = match.captured(1);
		QString suffix = match.captured(2);
		if (!suffix.isEmpty())
			return (QString("%1<sub>%2</sub>").arg(main, suffix));
		else
			return main;
	}
	else
		return QString(); //plainTextName;
}

// Multi-epoch elements support

void MinorPlanet::setEpochElements(const QVector<AsteroidEpochElements>& elements,
                                    double parentRotObliquity,
                                    double parentRotAscendingNode,
                                    double parentRotJ2000Longitude)
{
	epochElements                  = elements;
	epochParentRotObliquity        = parentRotObliquity;
	epochParentRotAscendingNode    = parentRotAscendingNode;
	epochParentRotJ2000Longitude   = parentRotJ2000Longitude;
	lastEpochUpdateJDE             = -1e100; // force rebuild on next update

	// Ensure the table is sorted by epoch (it should be, but be defensive)
	std::sort(epochElements.begin(), epochElements.end(),
	          [](const AsteroidEpochElements& a, const AsteroidEpochElements& b) {
	              return a.epochJDE < b.epochJDE;
	          });
}

// orbitFromSnapshot — build a KeplerOrbit from a single epoch snapshot.
//
// KeplerOrbit propagates position as:  M(JDE) = n * (JDE - t0)
// where t0 is the JDE of perihelion passage.  Our snapshots store
// meanAnomalyAtEpoch (MA) instead of t0, so we derive:
//   t0 = epochJDE - MA / n
// This gives the perihelion passage closest to epochJDE, which is exactly
// what we want for forward/backward propagation from that snapshot.
//
// orbitGood is set to the distance from this snapshot's epoch to the
// nearest edge of the epoch table (tableStart or tableEnd).  For any
// snapshot that is not at the table boundary this value is large, so
// objectDateValid() always passes and no warning is shown.  Once jde
// moves outside the table entirely, the nearest snapshot is the first
// or last one, whose orbitGood equals the half-interval to its neighbour.
// At that point |jde - epochJDE| > orbitGood and the normal "outdated
// elements" warning fires, correctly signalling that we are extrapolating
// beyond the covered window.

static KeplerOrbit* orbitFromSnapshot(const AsteroidEpochElements& snap,
                                       double tableStart, double tableEnd,
                                       double halfInterval,
                                       double rotObl, double rotAsc, double rotJ2000)
{
	const double tp = (snap.meanMotion > 0.0)
	                ? (snap.epochJDE - snap.meanAnomalyAtEpoch / snap.meanMotion)
	                : snap.epochJDE;

	// Distance from this snapshot to the nearest table boundary, floored
	// at halfInterval so boundary snapshots never receive orbitGood=0
	// (which we treat as "always valid", suppressing the warning).
	const double orbitGood = std::max(halfInterval,
	                                  std::min(snap.epochJDE - tableStart,
	                                           tableEnd      - snap.epochJDE));

	return new KeplerOrbit(
		snap.epochJDE,
		snap.pericenterDistance,
		snap.eccentricity,
		snap.inclination,
		snap.ascendingNode,
		snap.argOfPericenter,
		tp,
		orbitGood,
		snap.meanMotion,
		rotObl, rotAsc, rotJ2000,
		1.0   // central mass: Sun = 1 solar mass
	);
}

void MinorPlanet::updateEpochOrbit(double jde, bool force)
{
	if (epochElements.isEmpty())
		return;

	// Guard: skip rebuild if the date has not moved far enough since the
	// last rebuild.  Bypassed when force=true (e.g. AstroCalc ephemeris loop)
	// so that every step gets the correct nearest snapshot.
	if (!force && activeEpochOrbit && epochElements.size() > 1)
	{
		// Find minimum epoch spacing (cached on first call would be nicer,
		// but the vector is small so a scan is negligible cost).
		double minSpacing = std::fabs(epochElements[1].epochJDE - epochElements[0].epochJDE);
		for (int i = 2; i < epochElements.size(); ++i)
			minSpacing = std::min(minSpacing,
			    std::fabs(epochElements[i].epochJDE - epochElements[i-1].epochJDE));
		if (std::fabs(jde - lastEpochUpdateJDE) < minSpacing * 0.25)
			return;
	}

	lastEpochUpdateJDE = jde;
	const int n = epochElements.size();

	// Find the snapshot whose epoch is nearest to jde using binary search.
	// std::lower_bound finds the first element >= jde in O(log n), then we
	// check whether the element before it is closer.
	const auto it = std::lower_bound(
		epochElements.begin(), epochElements.end(), jde,
		[](const AsteroidEpochElements& e, double val) { return e.epochJDE < val; });
	int best;
	if (it == epochElements.end())
		best = n - 1; // jde is beyond the last epoch
	else if (it == epochElements.begin())
		best = 0;     // jde is before or at the first epoch
	else
	{
		// it points to the first epoch >= jde; check if the one before is closer
		const auto prev = std::prev(it);
		best = (jde - prev->epochJDE <= it->epochJDE - jde)
		       ? static_cast<int>(prev - epochElements.begin())
		       : static_cast<int>(it  - epochElements.begin());
	}

	const double tableStart   = epochElements.first().epochJDE;
	const double tableEnd     = epochElements.last().epochJDE;
	// Half the spacing between the first two snapshots, used as a floor
	// for orbitGood so the boundary snapshots never get orbitGood=0
	// (which we interpret as "always valid").
	const double halfInterval = (n > 1)
	    ? std::fabs(epochElements[1].epochJDE - epochElements[0].epochJDE) * 0.5
	    : 365.0;
	KeplerOrbit* newOrbit = orbitFromSnapshot(
		epochElements[best],
		tableStart, tableEnd, halfInterval,
		epochParentRotObliquity,
		epochParentRotAscendingNode,
		epochParentRotJ2000Longitude);

	// Swap in the new orbit; clear the old one safely.
	if (orbitPtr == activeEpochOrbit.get())
		orbitPtr = nullptr;
	activeEpochOrbit.reset(newOrbit); // takes ownership, deletes old orbit
	orbitPtr = activeEpochOrbit.get();

	// Recompute closeOrbit and deltaOrbitJDE from the new orbit's elements.
	// This ensures the orbit ellipse is drawn correctly (full ellipse for
	// closed orbits, correct arc length for open ones) whenever we swap
	// in a snapshot with slightly different semi-major axis or eccentricity.
	// Passing 0 causes setSiderealPeriod() to recalculate from the orbit.
	setSiderealPeriod(0.);
}

/*
 * Copyright (C) 2012 Alexander Wolf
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


#include "Exoplanet.hpp"
#include "StelObject.hpp"
#include "StelPainter.hpp"
#include "StelApp.hpp"
#include "StelCore.hpp"
#include "StelTexture.hpp"
#include "StelUtils.hpp"
#include "StelModuleMgr.hpp"
#include "StelSkyDrawer.hpp"
#include "StelLocaleMgr.hpp"
#include "Planet.hpp"

#include <QTextStream>
#include <QDebug>
#include <QVariant>
#include <QVariantMap>
#include <QVariant>
#include <QList>
#include <QRegularExpression>

const QString Exoplanet::EXOPLANET_TYPE=QStringLiteral("Exoplanet");
StelTextureSP Exoplanet::markerTexture;
bool Exoplanet::distributionMode = false;
bool Exoplanet::timelineMode = false;
bool Exoplanet::habitableMode = false;
bool Exoplanet::showDesignations = false;
bool Exoplanet::showNumbers = false;
Vec3f Exoplanet::exoplanetMarkerColor = Vec3f(0.4f,0.9f,0.5f);
Vec3f Exoplanet::habitableExoplanetMarkerColor = Vec3f(1.f,0.5f,0.f);
int Exoplanet::temperatureScaleID = 1;
// It's needed for checking displaying of labels for stars
bool Exoplanet::syncShowLabels = true;

Exoplanet::Exoplanet(const QVariantMap& map)
	: initialized(false)
	, EPCount(0)
	, PHEPCount(0)
	, designation("")
	, RA(0.)
	, DE(0.)
	, distance(0.)
	, stype("")
	, smass(0.)
	, smetal(0.)
	, Vmag(99.)
	, sradius(0.)
	, effectiveTemp(0)
	, hasHabitableExoplanets(false)
{
	// return semi-initialized if the mandatory fields are not present
	if (!map.contains(QStringLiteral("designation")))
		return;

	const StelTranslator& trans = StelApp::getInstance().getLocaleMgr().getSkyTranslator();
		
	designation  = map.value(QStringLiteral("designation")).toString();
	starProperName = map.value(QStringLiteral("starProperName")).toString();
	starAltNames = map.value(QStringLiteral("starAltNames")).toString();
	RA = StelUtils::getDecAngle(map.value(QStringLiteral("RA")).toString());
	DE = StelUtils::getDecAngle(map.value(QStringLiteral("DE")).toString());
	StelUtils::spheToRect(RA, DE, XYZ);
	distance = map.value(QStringLiteral("distance")).toDouble();
	stype = map.value(QStringLiteral("stype")).toString();
	smass = map.value(QStringLiteral("smass")).toDouble();
	smetal = map.value(QStringLiteral("smetal")).toDouble();
	Vmag = map.value(QStringLiteral("Vmag"), 99.).toDouble();
	sradius = map.value(QStringLiteral("sradius")).toDouble();
	effectiveTemp = map.value(QStringLiteral("effectiveTemp")).toInt();
	hasHabitableExoplanets = map.value(QStringLiteral("hasHP"), false).toBool();

	eccentricityList.clear();
	semiAxisList.clear();
	massList.clear();
	radiusList.clear();
	periodList.clear();
	angleDistanceList.clear();
	englishNames.clear();
	translatedNames.clear();
	exoplanetDesignations.clear();
	effectiveTempHostStarList.clear();
	yearDiscoveryList.clear();
	metallicityHostStarList.clear();
	vMagHostStarList.clear();
	raHostStarList.clear();
	decHostStarList.clear();
	distanceHostStarList.clear();
	massHostStarList.clear();
	radiusHostStarList.clear();
	if (map.contains(QStringLiteral("exoplanets")))
	{
		for (const auto& expl : map.value(QStringLiteral("exoplanets")).toList())
		{
			QVariantMap exoplanetMap = expl.toMap();
			exoplanetData p;
			EPCount++;
			if (exoplanetMap.contains(QStringLiteral("planetName")))
			{
				p.planetName = exoplanetMap.value(QStringLiteral("planetName")).toString();
				QString epd = QString("%1 %2").arg(designation, p.planetName);
				exoplanetDesignations.append(epd);
			}
			if (exoplanetMap.contains(QStringLiteral("planetProperName")))
			{
				p.planetProperName = exoplanetMap.value(QStringLiteral("planetProperName")).toString();
				englishNames.append(p.planetProperName);
				translatedNames.append(trans.qtranslate(p.planetProperName));
			}
			p.period = exoplanetMap.value(QStringLiteral("period"), -1.f).toDouble();
			p.mass = exoplanetMap.value(QStringLiteral("mass"), -1.f).toDouble();
			p.radius = exoplanetMap.value(QStringLiteral("radius"), -1.f).toDouble();
			p.semiAxis = exoplanetMap.value(QStringLiteral("semiAxis"), -1.f).toDouble();
			p.eccentricity = exoplanetMap.value(QStringLiteral("eccentricity"), -1.f).toDouble();
			p.inclination = exoplanetMap.value(QStringLiteral("inclination"), -1.f).toDouble();
			p.angleDistance = exoplanetMap.value(QStringLiteral("angleDistance"), -1.f).toDouble();
			p.discovered = exoplanetMap.value(QStringLiteral("discovered"), 0).toInt();
			p.pclass = exoplanetMap.value(QStringLiteral("pclass"), "").toString();			
			if (!p.pclass.isEmpty())
				PHEPCount++;			
			p.SurfTemp = exoplanetMap.value(QStringLiteral("SurfTemp"), -1).toInt();
			p.flux = exoplanetMap.value(QStringLiteral("flux"), -1).toInt();
			p.ESI = exoplanetMap.value(QStringLiteral("ESI"), -1).toInt();
			p.detectionMethod = exoplanetMap.value(QStringLiteral("detectionMethod"), "").toString();
			p.conservative = exoplanetMap.value(QStringLiteral("conservative"), false).toBool();

			exoplanets.append(p);

			eccentricityList.append(qMax(0., p.eccentricity));
			semiAxisList.append(qMax(0., p.semiAxis));
			massList.append(qMax(0., p.mass));
			radiusList.append(qMax(0., p.radius));
			angleDistanceList.append(qMax(0., p.angleDistance));
			periodList.append(qMax(0., p.period));
			yearDiscoveryList.append(p.discovered);
			effectiveTempHostStarList.append(effectiveTemp);
			metallicityHostStarList.append(smetal);
			vMagHostStarList.append(Vmag); // Vmag may be 99 as "invalid" marker. Still, append it!
			raHostStarList.append(StelUtils::fmodpos(RA * M_180_PI, 360.)); // Fix some stars with negative RA
			decHostStarList.append(DE * M_180_PI);
			distanceHostStarList.append(distance);
			massHostStarList.append(smass);
			radiusHostStarList.append(sradius);
		}
	}

	initialized = true;
}

Exoplanet::~Exoplanet()
{
	//
}

QVariantMap Exoplanet::getMap(void) const
{
	QVariantMap map;
	map["designation"] = designation;
	if (!starProperName.isEmpty()) map["starProperName"] = starProperName;
	if (!starAltNames.isEmpty()) map["starAltNames"] = starAltNames;
	map["RA"] = RA;
	map["DE"] = DE;
	map["distance"] = distance;
	map["stype"] = stype;
	map["smass"] = smass;
	map["smetal"] = smetal;
	map["Vmag"] = Vmag;
	map["sradius"] = sradius;
	map["effectiveTemp"] = effectiveTemp;
	map["hasHP"] = hasHabitableExoplanets;
	QVariantList exoplanetList;
	for (const auto& p : exoplanets)
	{
		QVariantMap explMap;
		explMap["planetName"] = p.planetName;
		if (!p.planetProperName.isEmpty()) explMap["planetProperName"] = p.planetProperName;
		if (p.mass > -1.) explMap["mass"] = p.mass;
		if (p.period > -1.) explMap["period"] = p.period;
		if (p.radius > -1.) explMap["radius"] = p.radius;
		if (p.semiAxis > -1.) explMap["semiAxis"] = p.semiAxis;
		if (p.inclination > -1.) explMap["inclination"] = p.inclination;
		if (p.eccentricity > -1.) explMap["eccentricity"] = p.eccentricity;
		if (p.angleDistance > -1.) explMap["angleDistance"] = p.angleDistance;
		if (p.discovered > 0) explMap["discovered"] = p.discovered;
		if (!p.pclass.isEmpty()) explMap["pclass"] = p.pclass;		
		if (p.SurfTemp > 0) explMap["SurfTemp"] = p.SurfTemp;
		if (p.flux > 0) explMap["flux"] = p.flux;
		if (p.ESI > 0) explMap["ESI"] = p.ESI;
		if (!p.detectionMethod.isEmpty()) explMap["detectionMethod"] = p.detectionMethod;
		if (p.conservative) explMap["conservative"] = p.conservative;
		exoplanetList << explMap;
	}
	map["exoplanets"] = exoplanetList;

	return map;
}

float Exoplanet::getSelectPriority(const StelCore *core) const
{
	return StelObject::getSelectPriority(core)-2.f;
}

QString Exoplanet::getNameI18n(void) const
{
	// Use SkyTranslator for translation of star names
	const StelTranslator& trans = StelApp::getInstance().getLocaleMgr().getSkyTranslator();
	QString name = trans.qtranslate(designation);
	if (!starProperName.isEmpty())
		name = trans.qtranslate(starProperName);

	return name;
}

QString Exoplanet::getEnglishName(void) const
{
	QString name = designation;
	if (!starProperName.isEmpty())
		name = starProperName;

	return name;
}

QString Exoplanet::getDesignation(void) const
{
	return designation;
}

QStringList Exoplanet::getDesignations(void) const
{
	const StelTranslator& trans = StelApp::getInstance().getLocaleMgr().getSkyTranslator();
	QStringList designations;
	designations << trans.qtranslate(designation);
	if (!starAltNames.isEmpty())
		designations << starAltNames.split(", ");
	designations.removeDuplicates();
	if (!starProperName.isEmpty())
	{
		designations.removeAll(getNameI18n());
		designations.removeAll(getEnglishName());
	}
	return designations;
}

QStringList Exoplanet::getExoplanetsEnglishNames() const
{
	return englishNames;
}

QStringList Exoplanet::getExoplanetsNamesI18n() const
{
	return translatedNames;
}

QStringList Exoplanet::getExoplanetsDesignations() const
{
	return exoplanetDesignations;
}

QString Exoplanet::getInfoString(const StelCore* core, const InfoStringGroup& flags) const
{
	QString str;
	QTextStream oss(&str);
	const StelTranslator& trans = StelApp::getInstance().getLocaleMgr().getSkyTranslator();

	if (flags&Name)
	{
		QString altNames, systemName = getNameI18n();
		QStringList designations = getDesignations();
		int asize = designations.size();
		if (asize>5) // Special case for many AKA (max - 6 items per line)
		{
			bool firstLine = true;
			for(int i=0; i<asize; i++)
			{
				altNames.append(trans.qtranslate(designations.at(i).trimmed()));
				if (i<asize-1)
					altNames.append(" - ");

				if (i>0)
				{
					if ((i % 4)==0 && firstLine)
					{
						altNames.append("<br />");
						firstLine = false;
					}
					if (((i-4) % 6)==0 && !firstLine && i>5 && i<(asize-1))
						altNames.append("<br />");
				}
			}
		}
		else
			altNames = designations.join(" - ");

		if (!starProperName.isEmpty())
			systemName.append(QString(" (%1)").arg(altNames));
		else
			systemName = altNames;

		oss << "<h2>" << systemName << "</h2>";
	}
	
	if (flags&ObjectType)
		oss << QString("%1: <b>%2</b>").arg(q_("Type"), getObjectTypeI18n()) << "<br />";

	if (flags&Magnitude && isVMagnitudeDefined() && !distributionMode)
		oss << getMagnitudeInfoString(core, flags, 2);

	// Ra/Dec etc.
	oss << getCommonInfoString(core, flags);

	if (flags&Extra && !stype.isEmpty())
		oss <<  QString("%1: <b>%2</b>").arg(q_("Spectral Type"), stype) << "<br />";

	if (flags&Distance && distance>0)
	{
		//TRANSLATORS: Unit of measure for distance - Light Years
		QString ly = qc_("ly", "distance");
		oss << QString("%1: %2 %3").arg(q_("Distance"), QString::number(distance*PARSEC_LY, 'f', 2), ly) << "<br />";
	}

	if (flags&Extra)
	{
		if (!qFuzzyCompare(smetal, 0.))
		{
			oss << QString("%1 [Fe/H]: %2").arg(q_("Metallicity"), QString::number(smetal, 'f', 3)) << "<br />";
		}
		if (smass>0)
		{
			oss << QString("%1: %2 M<sub>%3</sub>").arg(q_("Mass"), QString::number(smass, 'f', 3), QChar(0x2609)) << "<br />";
		}
		if (sradius>0)
		{
			oss << QString("%1: %2 R<sub>%3</sub>").arg(q_("Radius"), QString::number(sradius, 'f', 5), QChar(0x2609)) << "<br />";
		}
		if (effectiveTemp>0)
		{
			oss << QString("%1: %2 %3").arg(q_("Effective temperature")).arg(effectiveTemp).arg(qc_("K", "temperature")) << "<br />";
		}
		if (!exoplanets.isEmpty())
		{
			QString qss = "padding: 0 2px 0 0;";
			QString planetNameLabel = QString("<td style=\"%2\">%1</td>").arg(q_("Exoplanet"), qss);
			QString planetProperNameLabel = QString("<td style=\"%2\">%1</td>").arg(q_("Name"), qss);
			QString periodLabel = QString("<td style=\"%3\">%1 (%2)</td>").arg(q_("Period"), qc_("days", "time period"),qss);
			QString massLabel = QString("<td style=\"%3\">%1 (M<sub>%2</sub>)</td>").arg(q_("Mass"), QChar(0x2643), qss); // QChar 0x2643=Jupiter
			QString radiusLabel = QString("<td style=\"%3\">%1 (R<sub>%2</sub>)</td>").arg(q_("Radius"), QChar(0x2643), qss);
			QString semiAxisLabel = QString("<td style=\"%3\">%1 (%2)</td>").arg(q_("Semi-Major Axis"), qc_("AU", "distance, astronomical unit"), qss);
			QString eccentricityLabel = QString("<td style=\"%2\">%1</td>").arg(q_("Eccentricity"), qss);
			QString inclinationLabel = QString("<td style=\"%3\">%1 (%2)</td>").arg(q_("Inclination"), QChar(0x00B0), qss);
			QString angleDistanceLabel = QString("<td style=\"%2\">%1 (\")</td>").arg(q_("Angle Distance"), qss);
			QString discoveredLabel = QString("<td style=\"%2\">%1</td>").arg(q_("Discovery year"), qss);
			QString detectionMethodLabel = QString("<td style=\"%2\">%1</td>").arg(q_("Detection method"), qss);
			QString pClassLabel = QString("<td style=\"%2\">%1</td>").arg(q_("Planetary class"), qss);
			//TRANSLATORS: Full phrase is "Surface Temperature"
			QString surfaceTempLabel = QString("<td style=\"%3\">%1 (%2)</td>").arg(q_("Surface temp."), getTemperatureScaleUnit(), qss);
			//TRANSLATORS: Average stellar flux of the planet
			QString fluxLabel = QString("<td style=\"%2\">%1 (S<sub>E</sub>)</td>").arg(q_("Flux"), qss);
			//TRANSLATORS: ESI = Earth Similarity Index
			QString ESILabel = QString("<td style=\"%2\">%1</td>").arg(q_("ESI"), qss);

			QString row = "<td style=\"padding:0 2px;\">%1</td>";
			QString emRow = "<td style=\"padding:0 2px;\"><em>%1</em></td>";
			QString emptyRow = "<td style=\"padding:0 2px;\">&mdash;</td>";
			for (const auto& p : exoplanets)
			{
				if (!p.planetName.isEmpty())
					planetNameLabel.append(row.arg(p.planetName));
				else
					planetNameLabel.append(emptyRow);

				if (!p.planetProperName.isEmpty())
					planetProperNameLabel.append(row.arg(trans.qtranslate(p.planetProperName)));
				else
					planetProperNameLabel.append(emptyRow);

				if (p.period > -1.)
					periodLabel.append(row.arg(QString::number(p.period, 'f', 2)));
				else
					periodLabel.append(emptyRow);

				if (p.mass > -1.)
					massLabel.append(row.arg(QString::number(p.mass, 'f', 2)));
				else
					massLabel.append(emptyRow);

				if (p.radius > -1.)
					radiusLabel.append(row.arg(QString::number(p.radius, 'f', 1)));
				else
					radiusLabel.append(emptyRow);

				if (p.eccentricity > -1.)
					eccentricityLabel.append(row.arg(QString::number(p.eccentricity, 'f', 3)));
				else
					eccentricityLabel.append(emptyRow);

				if (p.inclination > -1.)
					inclinationLabel.append(row.arg(QString::number(p.inclination, 'f', 1)));
				else
					inclinationLabel.append(emptyRow);

				if (p.semiAxis > -1.)
					semiAxisLabel.append(row.arg(QString::number(p.semiAxis, 'f', 4)));
				else
					semiAxisLabel.append(emptyRow);

				if (p.angleDistance > -1.)
					angleDistanceLabel.append(row.arg(QString::number(p.angleDistance, 'f', 6)));
				else
					angleDistanceLabel.append(emptyRow);

				if (p.discovered > 0)
					discoveredLabel.append(row.arg(QString::number(p.discovered)));
				else
					discoveredLabel.append(emptyRow);

				if (!p.pclass.isEmpty())
				{
					if (!p.conservative)
						pClassLabel.append(emRow.arg(getPlanetaryClassI18n(p.pclass)));
					else
						pClassLabel.append(row.arg(getPlanetaryClassI18n(p.pclass)));
				}
				else
					pClassLabel.append(emptyRow);

				if (p.SurfTemp > 0)
				{
					if (!p.conservative)
						surfaceTempLabel.append(emRow.arg(QString::number(getTemperature(p.SurfTemp), 'f', 2)));
					else
						surfaceTempLabel.append(row.arg(QString::number(getTemperature(p.SurfTemp), 'f', 2)));
				}
				else
					surfaceTempLabel.append(emptyRow);

				if (p.flux > 0)
				{
					if (!p.conservative)
						fluxLabel.append(emRow.arg(QString::number(p.flux * 0.01, 'f', 2)));
					else
						fluxLabel.append(row.arg(QString::number(p.flux * 0.01, 'f', 2)));
				}
				else
					fluxLabel.append(emptyRow);

				if (p.ESI > 0)
				{
					if (!p.conservative)
						ESILabel.append(emRow.arg(QString::number(p.ESI * 0.01, 'f', 2)));
					else
						ESILabel.append(row.arg(QString::number(p.ESI * 0.01, 'f', 2)));
				}
				else
					ESILabel.append(emptyRow);

				if (p.detectionMethod.isEmpty())
					detectionMethodLabel.append(emptyRow);
				else
				{
					QStringList dmlist = p.detectionMethod.split(",");
					QStringList dmloc;
					for (int i=0;i<dmlist.count();i++)
					{
						dmloc << qc_(dmlist.at(i).trimmed(), "Exoplanet detection method");
					}
					detectionMethodLabel.append(row.arg(dmloc.join(", ")));
				}
			}
			oss << "<table style='margin-left: -2px;'>"; // Cosmetic fix
			oss << "<tr>" << planetNameLabel << "</tr>";
			oss << "<tr>" << planetProperNameLabel << "</tr>";
			oss << "<tr>" << periodLabel << "</tr>";
			oss << "<tr>" << massLabel << "</tr>";
			oss << "<tr>" << radiusLabel << "</tr>";
			oss << "<tr>" << semiAxisLabel << "</tr>";
			oss << "<tr>" << eccentricityLabel << "</tr>";
			oss << "<tr>" << inclinationLabel << "</tr>";
			oss << "<tr>" << angleDistanceLabel << "</tr>";
			oss << "<tr>" << discoveredLabel << "</tr>";
			oss << "<tr>" << detectionMethodLabel << "</tr>";
			if (hasHabitableExoplanets)
			{
				oss << "<tr>" << pClassLabel << "</tr>";
				oss << "<tr>" << surfaceTempLabel << "</tr>";
				oss << "<tr>" << fluxLabel << "</tr>";
				oss << "<tr>" << ESILabel << "</tr>";
			}
			oss << "</table>";
			if (hasHabitableExoplanets)
				oss << QString("%1: %2%3").arg(q_("Surface temperature on Earth"), QString::number(getTemperature(288), 'f', 2), getTemperatureScaleUnit()) << "<br />";
		}
	}

	oss << getSolarLunarInfoString(core, flags);
	postProcessInfoString(str, flags);
	return str;
}

QString Exoplanet::getTemperatureScaleUnit() const
{
	QString um = "";
	switch (temperatureScaleID) {
		case 0:
			um = "K";
			break;
		case 2:
			um = QString("°F");
			break;
		case 1:
		default:
			um = QString("°C");
			break;
	}

	return um;
}

float Exoplanet::getTemperature(float temperature) const
{
	float rt = 0.f;
	switch (temperatureScaleID) {
		case 0: // Kelvins
			rt = temperature;
			break;
		case 2: // Fahrenheit
			rt = (temperature - 273.15f)*1.8f + 32.f;
			break;
		case 1: // Celsius
		default:
			rt = temperature - 273.15f;
			break;
	}

	return rt;
}

QVariantMap Exoplanet::getInfoMap(const StelCore *core) const
{
	QVariantMap map = StelObject::getInfoMap(core);

	// Tentatively add a few more strings. Details are left to the plugin author.
	if (!starProperName.isEmpty()) map["starProperName"] = starProperName;
	if (!starAltNames.isEmpty()) map["starAltNames"] = starAltNames;
	map["distance"] = distance;
	map["stype"] = stype;
	map["smass"] = smass;
	map["smetal"] = smetal;
	// map["Vmag"] = Vmag; // maybe same as getVmagnitude?
	map["sradius"] = sradius;
	map["effectiveTemp"] = effectiveTemp;
	map["hasHabitablePlanets"] = hasHabitableExoplanets;
	map["type"] = "ExoplanetSystem"; // Replace default but confusing "Exoplanet" from class name.
	// TODO: Maybe add number of habitables? Add details?
	return map;
}

QString Exoplanet::getPlanetaryClassI18n(const QString &ptype) const
{
	QString result = "";
	static const QRegularExpression dataRx("^(\\w)[-\\s]+(\\w+)\\s(\\w+)$");
	QRegularExpressionMatch dataMatch=dataRx.match(ptype);
	if (dataMatch.hasMatch())
	{
		QString spectral = dataMatch.captured(1).trimmed();		
		QString zone = dataMatch.captured(2).trimmed();
		QString size = dataMatch.captured(3).trimmed();

		result = QString("%1-%2 %3").arg(spectral, qc_(zone, "Habitable zone"), qc_(size, "Exoplanet size"));
	}
	return result;
}

float Exoplanet::getVMagnitude(const StelCore* core) const
{
	Q_UNUSED(core)
	return (isVMagnitudeDefined() ? static_cast<float>(Vmag) : 6.f);
}

bool Exoplanet::isVMagnitudeDefined() const
{
	return Vmag<98.;
}

bool Exoplanet::isDiscovered(const StelCore *core)
{
	int year, month, day;
	QList<int> discovery;
	// For getting value of new year from midnight at 1 Jan we need increase a value of JD on 0.5.
	// This hack need for correct display of discovery mode of exoplanets.
	StelUtils::getDateFromJulianDay(core->getJD()+0.5, &year, &month, &day);
	discovery.clear();
	for (const auto& p : std::as_const(exoplanets))
	{
		if (p.discovered>0)
		{
			discovery.append(p.discovered);
		}
	}
	if (!discovery.isEmpty()) 
	{
		const double minYear=*std::min_element(discovery.begin(), discovery.end());
		if (minYear<=year && minYear>0)
		{
			return true;
		}
	}
	return false;
}

void Exoplanet::draw(StelCore* core, StelPainter *painter)
{
	if ((habitableMode) &&  (!hasHabitableExoplanets)) {return;}

	bool visible = (timelineMode? isDiscovered(core) : true);
	Vec3d win;
	QString text;
	// Check visibility of exoplanet system
	if(!visible || !(painter->getProjector()->projectCheck(getJ2000EquatorialPos(core), win))) {return;}

	StelSkyDrawer* sd = core->getSkyDrawer();
	const float mlimit = sd->getLimitMagnitude();
	const float mag = (distributionMode ? 4.f : getVMagnitudeWithExtinction(core));
	const float shift = 8.f;

	if (mag <= mlimit)
	{		
		Exoplanet::markerTexture->bind();
		Vec3f color = (hasHabitableExoplanets ? habitableExoplanetMarkerColor : exoplanetMarkerColor);

		painter->setBlending(true, GL_ONE, GL_ONE);
		painter->setColor(color, 1);
		painter->drawSprite2dMode(getJ2000EquatorialPos(core), distributionMode ? 4.f : 5.f);

		float coeff = 4.5f + std::log10(static_cast<float>(sradius) + 0.1f);
		if (!distributionMode && (mag+coeff)<mlimit && syncShowLabels)
		{
			if (showDesignations)
				text = getNameI18n();
			if (showNumbers)
				text += text.isEmpty() ? QString("%1").arg(exoplanets.count()) : QString(" (%1)").arg(exoplanets.count());
			if (!text.isEmpty())
				painter->drawText(getJ2000EquatorialPos(core), text, 0, shift, shift, false);
		}
	}
}

Vec3d Exoplanet::getJ2000EquatorialPos(const StelCore* core) const
{
	if ((core) && (core->getUseAberration()) && (core->getCurrentPlanet()))
	{
		const Vec3d vel = core->getAberrationVec(core->getJDE());
		Vec3d pos=XYZ+vel;
		pos.normalize();
		return pos;
	}
	else
	{
		return XYZ;
	}
}

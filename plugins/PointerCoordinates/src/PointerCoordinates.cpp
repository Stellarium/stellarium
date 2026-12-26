/*
 * Pointer Coordinates plug-in for Stellarium
 *
 * Copyright (C) 2014 Alexander Wolf
 * Copyright (C) 2016 Georg Zotti (Constellation code)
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
 * along with this program. If not, see <http://www.gnu.org/licenses/>.
 */

#include "StelProjector.hpp"
#include "StelPainter.hpp"
#include "StelApp.hpp"
#include "StelCore.hpp"
#include "StelMainView.hpp"
#include "StelModuleMgr.hpp"
#ifndef NO_GUI
#include "SkyGui.hpp"
#include "StelGui.hpp"
#include "StelGuiItems.hpp"
#endif
#include "StelUtils.hpp"
#include "StelVersion.hpp"
#include "SolarSystem.hpp"
#include "LandscapeMgr.hpp"
#include "PointerCoordinates.hpp"
#include "PointerCoordinatesWindow.hpp"
#include "planetsephems/precession.h"

#include <QLocale>
#include <QFont>
#include <QFontMetrics>
#include <QSettings>
#include <QPixmap>
#include <QPair>
#include <QMetaEnum>

StelModule* PointerCoordinatesStelPluginInterface::getStelModule() const
{
	return new PointerCoordinates();
}

StelPluginInfo PointerCoordinatesStelPluginInterface::getPluginInfo() const
{
	// Allow to load the resources when used as a static plugin
	Q_INIT_RESOURCE(PointerCoordinates);

	StelPluginInfo info;
	info.id = "PointerCoordinates";
	info.displayedName = N_("Pointer Coordinates");
	info.authors = "Alexander Wolf";
	info.contact = STELLARIUM_URL;
	info.description = N_("This plugin shows the coordinates of the mouse pointer.");
	info.version = PACKAGE_VERSION;
	info.license = POINTERCOORDINATES_PLUGIN_LICENSE;
	return info;
}

PointerCoordinates::PointerCoordinates():
#ifndef NO_GUI
	  toolbarButton(Q_NULLPTR),
#endif
	  currentPlace(TopRight)
	, currentCoordinateSystem(RaDecJ2000)
	, flagShowCoordinates(false)
	, flagEnableAtStartup(false)
	, flagShowCoordinatesButton(false)
	, flagShowConstellation(false)
	, flagShowCrossedLines(false)
	, flagShowElongation(false)
	, textColor(Vec3f(1,0.5,0))
	, coordinatesPoint(Vec3d(0,0,0))
	, fontSize(14)
{
	setObjectName("PointerCoordinates");
	StelApp &app = StelApp::getInstance();
	conf = app.getSettings();
#ifndef NO_GUI
	mainWindow = new PointerCoordinatesWindow();
	gui = dynamic_cast<StelGui*>(app.getGui());
#endif
}

PointerCoordinates::~PointerCoordinates()
{
#ifndef NO_GUI
	delete mainWindow;
#endif
}

void PointerCoordinates::init()
{
	if (!conf->childGroups().contains("PointerCoordinates"))
	{
		qDebug() << "[PointerCoordinates] no coordinates section exists in main config file - creating with defaults";
		restoreDefaultConfiguration();
	}

	// populate settings from main config file.
	loadConfiguration();

	addAction("actionShow_MousePointer_Coordinates",        N_("Pointer Coordinates"), N_("Show coordinates of the mouse pointer"), "enabled", "");
#ifndef NO_GUI
	addAction("actionShow_MousePointer_Coordinates_dialog", N_("Pointer Coordinates"), N_("Show settings dialog"), mainWindow, "visible");
#endif
	connect(StelApp::getInstance().getCore(), &StelCore::configurationDataSaved, this, &PointerCoordinates::saveSettings);

	connect(GETSTELMODULE(LandscapeMgr), &LandscapeMgr::atmosphereModelChanged, this, [this]()
	{
		skyLuminanceAvailable = false;
		luminanceSampleTimer.invalidate();
	});

	enableCoordinates(getFlagEnableAtStartup());
	setFlagShowCoordinatesButton(flagShowCoordinatesButton);
	setFlagShowConstellation(flagShowConstellation);
	setFlagShowCrossedLines(flagShowCrossedLines);
	setFlagShowElongation(flagShowElongation);
}

void PointerCoordinates::draw(StelCore *core)
{
	if (!core->getFlagClearSky())
		return;

	if (!isEnabled())
		return;

	const StelProjectorP prj = core->getProjection(StelCore::FrameJ2000, StelCore::RefractionAuto);
	StelPainter sPainter(prj);
	sPainter.setColor(textColor, 1.f);
	QFont font=QGuiApplication::font();
	font.setPixelSize(getFontSize());
	sPainter.setFont(font);

	Vec3d mousePosition = core->getMouseJ2000Pos();

	bool withDecimalDegree = StelApp::getInstance().getFlagUseDecDegreesCoords();
	bool useSouthAzimuth = StelApp::getInstance().getFlagSouthAzimuthUsage();
	bool usePolarDistance = StelApp::getInstance().getFlagPolarDistanceUsage();
	StelProjector::StelProjectorParams params = core->getCurrentStelProjectorParams();

	QString coordsSystem, cxt, cyt;
	double cx, cy;
	float ppx = static_cast<float>(params.devicePixelsPerPixel);
	switch (getCurrentCoordinateSystem())
	{
		case RaDecJ2000:
		{
			StelUtils::rectToSphe(&cx,&cy,mousePosition); // Calculate RA/DE (J2000.0) and show it...
			if (usePolarDistance)
			{
				coordsSystem = qc_("RA/PD (J2000.0)", "abbreviated in the plugin");
				cy = M_PI_2 - cy;
			}
			else
				coordsSystem = qc_("RA/Dec (J2000.0)", "abbreviated in the plugin");
			if (withDecimalDegree)
			{
				cxt = StelUtils::radToDecDegStr(cx, 5, false, true);
				cyt = StelUtils::radToDecDegStr(cy);
			}
			else
			{
				cxt = StelUtils::radToHmsStr(cx, true);
				cyt = StelUtils::radToDmsStr(cy, true);
			}
			break;
		}
		case RaDec:
		{
			StelUtils::rectToSphe(&cx,&cy,core->j2000ToEquinoxEqu(mousePosition, StelCore::RefractionOff)); // Calculate RA/DE and show it...
			if (usePolarDistance)
			{
				coordsSystem = qc_("RA/PD", "abbreviated in the plugin");
				cy = M_PI_2 - cy;
			}
			else
				coordsSystem = qc_("RA/Dec", "abbreviated in the plugin");
			if (withDecimalDegree)
			{
				cxt = StelUtils::radToDecDegStr(cx, 5, false, true);
				cyt = StelUtils::radToDecDegStr(cy);
			}
			else
			{
				cxt = StelUtils::radToHmsStr(cx, true);
				cyt = StelUtils::radToDmsStr(cy, true);
			}
			break;
		}
		case AltAzi:
		{
			StelUtils::rectToSphe(&cy,&cx,core->j2000ToAltAz(mousePosition, StelCore::RefractionAuto));
			const double direction = (useSouthAzimuth ? 2. : 3.); // N is zero, E is 90 degrees
			cy = direction*M_PI - cy;
			if (cy > M_PI*2)
				cy -= M_PI*2;

			coordsSystem = qc_("Az/Alt", "abbreviated in the plugin");
			if (withDecimalDegree)
			{
				cxt = StelUtils::radToDecDegStr(cy);
				cyt = StelUtils::radToDecDegStr(cx);
			}
			else
			{
				cxt = StelUtils::radToDmsStr(cy);
				cyt = StelUtils::radToDmsStr(cx);
			}
			break;
		}
		case Galactic:
		{
			StelUtils::rectToSphe(&cx,&cy,core->j2000ToGalactic(mousePosition)); // Calculate galactic position and show it...
			coordsSystem = qc_("Gal. Long/Lat", "abbreviated in the plugin");
			if (withDecimalDegree)
			{
				cxt = StelUtils::radToDecDegStr(cx);
				cyt = StelUtils::radToDecDegStr(cy);
			}
			else
			{
				cxt = StelUtils::radToDmsStr(cx, true);
				cyt = StelUtils::radToDmsStr(cy, true);
			}
			break;
		}
		case Supergalactic:
		{
			StelUtils::rectToSphe(&cx,&cy,core->j2000ToSupergalactic(mousePosition)); // Calculate supergalactic position and show it...
			coordsSystem = qc_("Supergal. Long/Lat", "abbreviated in the plugin");
			if (withDecimalDegree)
			{
				cxt = StelUtils::radToDecDegStr(cx);
				cyt = StelUtils::radToDecDegStr(cy);
			}
			else
			{
				cxt = StelUtils::radToDmsStr(cx, true);
				cyt = StelUtils::radToDmsStr(cy, true);
			}
			break;
		}
		case Ecliptic:
		{
			double lambda, beta;
			StelUtils::rectToSphe(&cx,&cy,core->j2000ToEquinoxEqu(mousePosition, StelCore::RefractionOff));
			StelUtils::equToEcl(cx, cy, GETSTELMODULE(SolarSystem)->getEarth()->getRotObliquity(core->getJDE()), &lambda, &beta); // Calculate ecliptic position and show it...
			if (lambda<0) lambda+=2.0*M_PI;
			coordsSystem = qc_("Ecl. Long/Lat", "abbreviated in the plugin");
			if (withDecimalDegree)
			{
				cxt = StelUtils::radToDecDegStr(lambda);
				cyt = StelUtils::radToDecDegStr(beta);
			}
			else
			{
				cxt = StelUtils::radToDmsStr(lambda, true);
				cyt = StelUtils::radToDmsStr(beta, true);
			}
			break;
		}
		case EclipticJ2000:
		{
			double lambda, beta;
			StelUtils::rectToSphe(&cx,&cy, mousePosition);
			StelUtils::equToEcl(cx, cy, GETSTELMODULE(SolarSystem)->getEarth()->getRotObliquity(2451545.0), &lambda, &beta); // Calculate ecliptic position and show it...
			if (lambda<0) lambda+=2.0*M_PI;
			coordsSystem = qc_("Ecl. Long/Lat (J2000.0)", "abbreviated in the plugin");
			if (withDecimalDegree)
			{
				cxt = StelUtils::radToDecDegStr(lambda);
				cyt = StelUtils::radToDecDegStr(beta);
			}
			else
			{
				cxt = StelUtils::radToDmsStr(lambda, true);
				cyt = StelUtils::radToDmsStr(beta, true);
			}
			break;
		}
		case HourAngle:
		{
			const bool negHA=StelApp::getInstance().getFlagUseNegativeHourAngles();
			Vec3d v = core->j2000ToAltAz(mousePosition, StelCore::RefractionAuto);
			StelUtils::rectToSphe(&cx,&cy,Mat4d::zrotation(-core->getLocalSiderealTime())*core->altAzToEquinoxEqu(v, StelCore::RefractionOff));
			cx = StelUtils::fmodpos(2.*M_PI-cx, 2.*M_PI);
			coordsSystem = qc_("HA/Dec", "abbreviated in the plugin");
			if (withDecimalDegree)
			{
				double ha_sidereal = StelUtils::fmodpos(cx*180./M_PI, 360.);
				if (negHA && (ha_sidereal>180.))
					ha_sidereal -= 360.;
				cxt = QString("%1°").arg(ha_sidereal, 0, 'f', 5);
				cyt = StelUtils::radToDecDegStr(cy);
			}
			else
			{
				if (negHA && (cx>M_PI))
					cx -= 2.*M_PI;
				cxt = StelUtils::radToHmsStr(fabs(cx));
				if (cx<0.)
					cxt=cxt.trimmed().prepend('-');
				cyt = StelUtils::radToDmsStr(cy);
			}
			break;		
		}
	}

	QString constel;
	if (flagShowConstellation)
	{
		constel=QString(" (%1)").arg(core->getIAUConstellation(core->j2000ToEquinoxEqu(mousePosition)));
	}
	QString coordsText = QString("%1: %2/%3%4").arg(coordsSystem, cxt, cyt, constel);
	QStringList lines{coordsText};

	if (flagShowElongation)
	{
		// Elongation in ecliptic longitude
		static SolarSystem* ssystem = GETSTELMODULE(SolarSystem);
		double raSun, deSun, ra, de, lSun, ecLong, bSun, ecLat;
		double obl=ssystem->getEarth()->getRotObliquity(core->getJDE());
		if (core->getUseNutation())
		{
			double dEps, dPsi;
			getNutationAngles(core->getJDE(), &dPsi, &dEps);
			obl+=dEps;
		}
		StelUtils::rectToSphe(&raSun, &deSun, ssystem->getSun()->getEquinoxEquatorialPos(core));
		StelUtils::rectToSphe(&ra, &de, core->j2000ToEquinoxEqu(mousePosition));
		StelUtils::equToEcl(raSun, deSun, obl, &lSun, &bSun);
		StelUtils::equToEcl(ra, de, obl, &ecLong, &ecLat);
		double elongAlongEcliptic = StelUtils::fmodpos(ecLong-lSun, M_PI*2.);
		if (elongAlongEcliptic > M_PI) elongAlongEcliptic-=2.*M_PI;
		double elongationDecDeg=elongAlongEcliptic*M_180_PI;

		QString dLam;
		if (withDecimalDegree)
			dLam = StelUtils::decDegToLongitudeStr(elongationDecDeg, true, true, false);
		else
			dLam = StelUtils::decDegToLongitudeStr(elongationDecDeg);

		lines << QString("%1: %2").arg(q_("Elong. in Ecl.Long."), dLam);
	}

	if (flagShowSkyLuminance)
	{
		const auto landscape = GETSTELMODULE(LandscapeMgr);
		if (!landscape->isAtmosphereLocalLuminanceAvailable())
		{
			skyLuminanceAvailable = false;
			luminanceSampleTimer.invalidate();
		}
		else if (!luminanceSampleTimer.isValid() || luminanceSampleTimer.elapsed() >= 200)
		{
			// An information display: hold each sample for at most 200 ms, even when
			// the pointer moves. No sampling while this option or the plugin is off.
			// Use the physical mouse pixel directly, avoiding refraction/reprojection.
			const auto& view = StelMainView::getInstance();
			const QPoint mouse = view.getMousePos();
			// Sample the physical pixel centre, as the atmosphere fragment shaders do.
			const Vec2f screenPos(std::floor(mouse.x()*ppx)+0.5f,
			                      std::round(view.viewport()->height()*ppx)-std::floor(mouse.y()*ppx)-0.5f);
			skyLuminanceAvailable = landscape->getAtmosphereLocalLuminance(screenPos, skyLuminance);
			luminanceSampleTimer.start();
		}
		const QString value = skyLuminanceAvailable
		        ? QString("%1 cd/m²").arg(QLocale().toString(skyLuminance, 'g', 5)) : q_("n/a");
		lines << QString("%1: %2").arg(q_("Sky luminance"), value);
	}

	for (int i=0; i<lines.size(); ++i)
	{
		const auto place = getCoordinatesPlace(lines[i], i+1);
		const float scale = getCurrentCoordinatesPlace() == Custom ? 1.f : ppx;
		sPainter.drawText(place.first*scale, place.second*scale, lines[i]);
	}

	if (flagShowCrossedLines)
	{
		QPoint m = StelMainView::getInstance().getMousePos();
		sPainter.drawLine2d(m.x()*ppx, 0, m.x()*ppx, params.viewportXywh[3]*ppx);
		sPainter.drawLine2d(0, (params.viewportXywh[3]-m.y())*ppx, params.viewportXywh[2]*ppx, (params.viewportXywh[3]-m.y())*ppx);
	}
}

void PointerCoordinates::setFlagShowSkyLuminance(bool b)
{
	if (flagShowSkyLuminance != b)
	{
		flagShowSkyLuminance = b;
		skyLuminanceAvailable = false;
		luminanceSampleTimer.invalidate();
		emit flagShowSkyLuminanceChanged(b);
	}
}

void PointerCoordinates::enableCoordinates(bool b)
{
	if (b!=flagShowCoordinates)
	{
		flagShowCoordinates = b;
		skyLuminanceAvailable = false;
		luminanceSampleTimer.invalidate();
		emit flagCoordinatesVisibilityChanged(b);
	}
}

double PointerCoordinates::getCallOrder(StelModuleActionName actionName) const
{
	if (actionName==StelModule::ActionDraw)
		return StelApp::getInstance().getModuleMgr().getModule("LabelMgr")->getCallOrder(actionName)+110.;
	return 0;
}

bool PointerCoordinates::configureGui(bool show)
{
#ifdef NO_GUI
	return false;
#else
	if (show)
	{
		mainWindow->setVisible(true);
	}

	return true;
#endif
}

void PointerCoordinates::restoreDefaultConfiguration(void)
{
	// Remove the whole section from the configuration file
	conf->remove("PointerCoordinates");
	// Load the default values...
	loadConfiguration();
	// ... then save them.
	saveConfiguration();
	// But this doesn't save the color, so...
	conf->beginGroup("PointerCoordinates");
	conf->setValue("text_color", "1,0.5,0");
	conf->endGroup();
}

void PointerCoordinates::loadConfiguration(void)
{
	conf->beginGroup("PointerCoordinates");

	setFlagEnableAtStartup(conf->value("enable_at_startup", false).toBool());
	textColor = Vec3f(conf->value("text_color", "1,0.5,0").toString());
	setFontSize(conf->value("font_size", 14).toInt());
	flagShowCoordinatesButton = conf->value("flag_show_button", true).toBool();	
	setCurrentCoordinatesPlaceKey(conf->value("current_displaying_place", "TopRight").toString());
	setCurrentCoordinateSystemKey(conf->value("current_coordinate_system", "RaDecJ2000").toString());
	QStringList cc = conf->value("custom_coordinates", "1,1").toString().split(",");
	setCustomCoordinatesPlace(cc[0].toInt(), cc[1].toInt());
	flagShowConstellation = conf->value("flag_show_constellation", false).toBool();
	flagShowCrossedLines = conf->value("flag_show_crossed_lines", false).toBool();
	flagShowElongation = conf->value("flag_show_elongation", false).toBool();
	setFlagShowSkyLuminance(conf->value("flag_show_sky_luminance", false).toBool());

	conf->endGroup();
}

void PointerCoordinates::saveConfiguration(void)
{
	conf->beginGroup("PointerCoordinates");

	conf->setValue("enable_at_startup", getFlagEnableAtStartup());
	conf->setValue("flag_show_button", getFlagShowCoordinatesButton());
	conf->setValue("current_displaying_place", getCurrentCoordinatesPlaceKey());
	conf->setValue("current_coordinate_system", getCurrentCoordinateSystemKey());
	QPair<int, int> cc = getCustomCoordinatesPlace();
	conf->setValue("custom_coordinates", QString("%1,%2").arg(cc.first).arg(cc.second));
	conf->setValue("text_color", getFontColor().toStr());
	conf->setValue("font_size", getFontSize());
	conf->setValue("flag_show_constellation", getFlagShowConstellation());
	conf->setValue("flag_show_crossed_lines", getFlagShowCrossedLines());
	conf->setValue("flag_show_elongation", getFlagShowElongation());
	conf->setValue("flag_show_sky_luminance", getFlagShowSkyLuminance());

	conf->endGroup();
}

Vec3f PointerCoordinates::getFontColor() const
{
	return textColor;
}

void PointerCoordinates::setFontColor(const Vec3f &c)
{
	textColor = c;
	emit fontColorChanged(c);
}

void PointerCoordinates::setFlagShowCoordinatesButton(bool b)
{
#ifndef NO_GUI
	if (gui!=Q_NULLPTR)
	{
		if (b==true) {
			if (toolbarButton==Q_NULLPTR) {
				// Create the button
				toolbarButton = new StelButton(Q_NULLPTR,
							       QPixmap(":/PointerCoordinates/bt_PointerCoordinates_On.png"),
							       QPixmap(":/PointerCoordinates/bt_PointerCoordinates_Off.png"),
							       QPixmap(":/graphicGui/miscGlow32x32.png"),
							       "actionShow_MousePointer_Coordinates",
							       false,
							       "actionShow_MousePointer_Coordinates_dialog");
			}
			gui->getButtonBar()->addButton(toolbarButton, "065-pluginsGroup");
		} else {
			gui->getButtonBar()->hideButton("actionShow_MousePointer_Coordinates");
		}
	}
#endif
	flagShowCoordinatesButton = b;
}

// Set the current place of the string with coordinates from its key
void PointerCoordinates::setCurrentCoordinatesPlaceKey(const QString &key)
{
	const QMetaEnum& en = metaObject()->enumerator(metaObject()->indexOfEnumerator("CoordinatesPlace"));
	CoordinatesPlace coordPlace = static_cast<CoordinatesPlace>(qMax(0, en.keyToValue(key.toLatin1().data())));
	setCurrentCoordinatesPlace(coordPlace);
}

//Get the current place of the string with coordinates
QString PointerCoordinates::getCurrentCoordinatesPlaceKey() const
{
	return metaObject()->enumerator(metaObject()->indexOfEnumerator("CoordinatesPlace")).key(currentPlace);
}

void PointerCoordinates::setCurrentCoordinateSystemKey(const QString &key)
{
	const QMetaEnum& en = metaObject()->enumerator(metaObject()->indexOfEnumerator("CoordinateSystem"));
	CoordinateSystem coordSystem = static_cast<CoordinateSystem>(qMax(0, en.keyToValue(key.toLatin1().data())));
	setCurrentCoordinateSystem(coordSystem);
}

QString PointerCoordinates::getCurrentCoordinateSystemKey() const
{
	return metaObject()->enumerator(metaObject()->indexOfEnumerator("CoordinateSystem")).key(currentCoordinateSystem);
}

QPair<int, int> PointerCoordinates::getCoordinatesPlace(const QString &text, int line)
{
	int x = 0, y = 0;
	static const float coeff = 1.5;
	QFont font=QGuiApplication::font();
	font.setPixelSize(fontSize);
	QFontMetrics fm(font);
	const QSize fs = fm.size(Qt::TextSingleLine, text);
	const int spacing = fm.lineSpacing();
	const int offset = (line-1)*spacing;
	const int height = static_cast<int>(fm.height()*coeff)+offset;
	StelProjector::StelProjectorParams params = StelApp::getInstance().getCore()->getCurrentStelProjectorParams();

	switch(getCurrentCoordinatesPlace())
	{
		case TopCenter:
		{
			x = params.viewportXywh[2]/2 - fs.width()/2;
			y = params.viewportXywh[3] - height;
			break;
		}
		case TopRight:
		{
			x = 3*params.viewportXywh[2]/4 - fs.width()/2;
			y = params.viewportXywh[3] - height;
			break;
		}
		case RightBottomCorner:
		{
			x = params.viewportXywh[2] - static_cast<int>(fs.width() + 10*coeff);
			y = fm.height()+offset;
			break;
		}
		case NearMouseCursor:
		{
			QPoint m = StelMainView::getInstance().getMousePos();
			x = m.x() + 3;
			y = params.viewportXywh[3] - m.y() + 5 - offset;
			break;
		}
		case Custom:
		{
			QPair<int, int> xy = getCustomCoordinatesPlace();
			x = xy.first;
			y = params.viewportXywh[3] - xy.second - fm.height() - offset;
			break;
		}
	}
	return qMakePair(x, y);
}

void PointerCoordinates::setCustomCoordinatesPlace(int x, int y)
{
	customPosition = qMakePair(x, y);
}



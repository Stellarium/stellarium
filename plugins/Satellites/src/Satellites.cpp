/*
 * Copyright (C) 2009, 2012 Matthew Gates
 * Copyright (C) 2015 Nick Fedoseev (Iridium flares)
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

#include "StelProjector.hpp"
#include "StelPainter.hpp"
#include "StelApp.hpp"
#include "StelCore.hpp"
#include "StelGui.hpp"
#include "StelGuiItems.hpp"
#include "StelLocation.hpp"
#include "StelObjectMgr.hpp"
#include "StelModuleMgr.hpp"
#include "StelFileMgr.hpp"
#include "StelTextureMgr.hpp"
#include "Satellites.hpp"
#include "Satellite.hpp"
#include "SatellitesListModel.hpp"
#include "Planet.hpp"
#include "SolarSystem.hpp"
#include "StelJsonParser.hpp"
#include "SatellitesDialog.hpp"
#include "LabelMgr.hpp"
#include "StelTranslator.hpp"
#include "StelProgressController.hpp"
#include "StelUtils.hpp"
#include "StelActionMgr.hpp"
#include "StelMainView.hpp"

#if USE_BUNDLED_QTCOMPRESS
#include "external/qtcompress/qzipreader.h"
#else
#include <private/qzipreader_p.h>
#endif

#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QMessageBox>
#include <QKeyEvent>
#include <QDebug>
#include <QFileInfo>
#include <QFile>
#include <QFont>
#include <QTimer>
#include <QVariantMap>
#include <QVariant>
#include <QDir>
#include <QTemporaryFile>
#include <QRegularExpression>
#include <QBuffer>
#if (QT_VERSION>=QT_VERSION_CHECK(6,0,0))
#include <QtConcurrent>
#endif

namespace
{

QByteArray unzipData(const QByteArray& fd)
{
	QTemporaryFile zip;
	if (!zip.open())
	{
		qWarning() << "[Satellites] Unable to open a temporary file";
		return fd;
	}

	// qWarning() << "[Satellites] Processing a ZIP archive...";
	zip.write(fd);
	zip.close();
	QString archive = zip.fileName();
	QByteArray data;

#if USE_BUNDLED_QTCOMPRESS
	Stel::QZipReader reader(archive);
	if (reader.status() != Stel::QZipReader::NoError)
#else
	QZipReader reader(archive);
	if (reader.status() != QZipReader::NoError)
#endif
	{
		qWarning() << "[Satellites] Unable to open as a ZIP archive";
		return fd;
	}
	for (const auto& info : reader.fileInfoList())
	{
		// qWarning() << "[Satellites] Processing:" << info.filePath;
		if (info.isFile)
			data.append(reader.fileData(info.filePath));
	}
	return data;
}

struct SatCsvEntry
{
	QString object_id;
	QString epoch;
	double mean_motion;
	double eccentricity;
	double inclination;
	double ra_of_asc_node;
	double arg_of_pericenter;
	double mean_anomaly;
	int ephemeris_type;
	QString classification_type;
	int element_set_no;
	int rev_at_epoch;
	double bstar;
	double mean_motion_dot;
	double mean_motion_ddot;
};

void addTleChecksum(QString& line)
{
	int sum = 0;
	for (const auto c : line)
	{
		const auto u = c.unicode();
		if ('0' <= u && u <= '9')
			sum += u - '0';
		else if (u == '-')
			sum += 1;
	}
	line += QString::number(sum % 10);
}

QString formatTleEpoch(const QString& epochFromCSV)
{
	// The expected format is QDateTime's "yyyy-MM-ddTHH:mm:ss.z", followed by 3 digits of microseconds.
	// But parsing this using QDateTime::fromString() is awfully slow (more than 70× slower than this code).
	if (epochFromCSV.size() != 26 ||
	    epochFromCSV[4] != '-' ||
	    epochFromCSV[7] != '-' ||
	    epochFromCSV[10] != 'T' ||
	    epochFromCSV[13] != ':' ||
	    epochFromCSV[16] != ':' ||
	    epochFromCSV[19] != '.')
	{
		return {};
	}
	bool yOK = false, mthOK = false, dOK = false, hOK = false, minOK = false, sOK = false, usOK = false;
	const auto year = epochFromCSV.mid(0, 4).toUInt(&yOK);
	const auto month = epochFromCSV.mid(5, 2).toUInt(&mthOK);
	const auto day = epochFromCSV.mid(8, 2).toUInt(&dOK);
	const auto hour = epochFromCSV.mid(11, 2).toUInt(&hOK);
	const auto minute = epochFromCSV.mid(14, 2).toUInt(&minOK);
	const auto second = epochFromCSV.mid(17, 2).toUInt(&sOK);
	const auto microsecond = epochFromCSV.mid(20, 6).toUInt(&usOK);
	if (!yOK|| !mthOK|| !dOK|| !hOK|| !minOK|| !sOK|| !usOK) return {};

	const QDate date(year, month, day);
	const QTime time(hour, minute, second, microsecond / 1000);
	if (!date.isValid() || !time.isValid()) return {};

	const auto usecSinceMidnight = qint64(time.msecsSinceStartOfDay()) * 1000 + microsecond % 1000;
	const auto diffInDays = date.dayOfYear() + usecSinceMidnight / 86400e6;
	const auto res = QString("%1%2").arg(year % 100, 2, 10, QLatin1Char('0'))
	                                .arg(diffInDays, 12, 'f', 8, QLatin1Char('0'));
	return res;
}

// These are given at https://celestrak.org/NORAD/documentation/tle-fmt.php
const QString TLE_LINE1_TEMPLATE = "1 NNNNNU NNNNNAAA NNNNN.NNNNNNNN +.NNNNNNNN +NNNNN-N +NNNNN-N N NNNNN";
const QString TLE_LINE2_TEMPLATE = "2 NNNNN NNN.NNNN NNN.NNNN NNNNNNN NNN.NNNN NNN.NNNN NN.NNNNNNNNNNNNNN";

bool tleLineValid(const QString& line, const QString& lineTemplate)
{
	if (line.size() != lineTemplate.size()) return false;

	for (int n = 0; n < lineTemplate.size(); ++n)
	{
		const auto c = line[n].unicode();
		const auto t = lineTemplate[n].unicode();
		if (t == 'A' || t == 'U')
			continue;
		if (t == 'N')
		{
			if(c != ' ' && !('0' <= c && c <= '9'))
				return false;
		}
		else if (t == '+' || t == '-')
		{
			if (c != '+' && c != '-' && c != ' ')
				return false;
		}
		else if (t != c)
		{
			return false;
		}
	}
	return true;
}

#define TLE_POS_MUST_BE_AT(line,tleLineNum,N) { if (line.size() != N) { warn( \
	QString("Invalid TLE line %1 is being generated for CSV data").arg(tleLineNum), \
	QString("Current length must be %1, but is %2.\nCurrent incomplete line: \"%3\"").arg(N).arg(line.size()).arg(line)); \
	return {}; } }
#define TLE_POS_MUST_BE_LE(line,tleLineNum,N) { if (line.size() > N) { warn( \
	QString("Invalid TLE line %1 is being generated for CSV data").arg(tleLineNum), \
	QString("Current length must be <=%1, but is %2.\nCurrent incomplete line: \"%3\"").arg(N).arg(line.size()).arg(line)); \
	return {}; } }

QString generateTleLine1(const SatCsvEntry& data,
                         const std::function<void(const QString&,const QString&)>& warn)
{
	QString line = L1S("1 00000");
	if (data.classification_type.size() == 1)
	{
		line += data.classification_type;
	}
	else
	{
		warn("Bad classification type", "not one character. Assuming Unknown.");
		line += 'U';
	}
	line += ' ';

	auto object_id = data.object_id;
	if (object_id.isEmpty())
		object_id = "    -    ";
	if (object_id.size() < 6)
	{
		warn("Bad object id",
		     QString("too short: %1 chars. Skipping the object.").arg(object_id.size()));
		return {};
	}
	// Skip the '-' in the object_id, and omit first two digits of the year
	line += object_id[2];
	line += object_id[3];
	line += object_id.mid(5, 6);
	TLE_POS_MUST_BE_LE(line,1, 17);
	line.resize(18, QLatin1Char(' ')); // pad to the next field
	const auto epochStr = formatTleEpoch(data.epoch);
	if (epochStr.isEmpty())
	{
		warn("Bad epoch", "failed to parse it according to the standard format");
	}
	line += epochStr;
	TLE_POS_MUST_BE_AT(line,1, 32);
	line += ' ';

	auto meanMotionDotStr = QString("%1 ").arg(data.mean_motion_dot, 11, 'f', 8, QLatin1Char(' '));
	meanMotionDotStr.replace("0.", ".");
	line += meanMotionDotStr;
	TLE_POS_MUST_BE_AT(line,1, 44);

	auto meanMotionDDotStr = QString("%1 ").arg(data.mean_motion_ddot * 10, 11, 'e', 4);
	meanMotionDDotStr.replace(".", "")
	                 .replace("e+00", "+0")
	                 .replace("e-0", "-")
	                 .replace("e+0", "+");
	line += meanMotionDDotStr;
	TLE_POS_MUST_BE_AT(line,1, 53);

	auto bstarStr = QString("%1 ").arg(data.bstar * 10, 11, 'e', 4);
	bstarStr.replace(".", "")
	        .replace("e+00", "+0")
	        .replace("e-0", "-")
	        .replace("e+0", "+");
	line += bstarStr;
	TLE_POS_MUST_BE_AT(line,1, 62);

	if (data.ephemeris_type > 9)
	{
		warn("Bad ephemeris type", "must be single-digit, but isn't. Skipping this object");
		return {};
	}
	line += QString::number(data.ephemeris_type);
	TLE_POS_MUST_BE_AT(line,1, 63);
	line += ' ';

	if (data.element_set_no > 9999)
	{
		warn("Bad element set number type",
		     QString("%1 > 999. Skipping this object").arg(data.ephemeris_type));
		return {};
	}
	line += QString("%1").arg(data.element_set_no, 4);
	TLE_POS_MUST_BE_AT(line,1, 68);

	addTleChecksum(line);
	TLE_POS_MUST_BE_AT(line,1, 69);

	if (!tleLineValid(line, TLE_LINE1_TEMPLATE))
	{
		warn("Invalid TLE generated", QString("the following line doesn't match the template: \"%1\"").arg(line));
		return {};
	}

	return line;
}

QString generateTleLine2(const SatCsvEntry& data,
                         const std::function<void(const QString&,const QString&)>& warn)
{
	QString line = L1S("2 00000 ");
	line += QString("%1 ").arg(data.inclination, 8, 'f', 4);
	TLE_POS_MUST_BE_AT(line,2, 17);

	line += QString("%1 ").arg(data.ra_of_asc_node, 8, 'f', 4);
	TLE_POS_MUST_BE_AT(line,2, 26);

	line += QString("%1 ").arg(data.eccentricity, 8, 'f', 7).replace("0.", "");
	TLE_POS_MUST_BE_AT(line,2, 34);

	line += QString("%1 ").arg(data.arg_of_pericenter, 8, 'f', 4);
	TLE_POS_MUST_BE_AT(line,2, 43);

	line += QString("%1 ").arg(data.mean_anomaly, 8, 'f', 4);
	TLE_POS_MUST_BE_AT(line,2, 52);

	line += QString("%1").arg(data.mean_motion, 11, 'f', 8);
	TLE_POS_MUST_BE_AT(line,2, 63);

	line += QString("%1").arg(data.rev_at_epoch, 5);
	TLE_POS_MUST_BE_AT(line,2, 68);

	addTleChecksum(line);
	TLE_POS_MUST_BE_AT(line,2, 69);

	if (!tleLineValid(line, TLE_LINE2_TEMPLATE))
	{
		warn("Invalid TLE generated", QString("the following line doesn't match the template: \"%1\"").arg(line));
		return {};
	}

	return line;
}

#undef TLE_POS_MUST_BE_AT
#undef TLE_POS_MUST_BE_LE

}

StelModule* SatellitesStelPluginInterface::getStelModule() const
{
	return new Satellites();
}

StelPluginInfo SatellitesStelPluginInterface::getPluginInfo() const
{
	// Allow to load the resources when used as a static plugin
	Q_INIT_RESOURCE(Satellites);

	StelPluginInfo info;
	info.id = "Satellites";
	info.displayedName = N_("Satellites");
	info.authors = "Matthew Gates, Jose Luis Canales";
	info.contact = STELLARIUM_DEV_URL;
	info.description = N_("Prediction of artificial satellite positions in Earth orbit based on NORAD TLE data");
	info.version = SATELLITES_PLUGIN_VERSION;
	info.license = SATELLITES_PLUGIN_LICENSE;
	return info;
}

// WARNING! Update also the version number in resources/satellites.json,
// otherwise the local copy of that file will be overwritten every time
// Stellarium starts. (Less of a problem if it manages to get one update.)
QString Satellites::SatellitesCatalogVersion = "0.12.0";

Satellites::Satellites()
	: satelliteListModel(nullptr)
	, toolbarButton(nullptr)
	, earth(nullptr)
	, defaultHintColor(0.7f, 0.7f, 0.7f)
	, updateState(CompleteNoUpdates)
	, downloadMgr(nullptr)
	, progressBar(nullptr)
	, numberDownloadsComplete(0)
	, updateTimer(nullptr)
	, updatesEnabled(false)
	, autoAddEnabled(false)
	, autoRemoveEnabled(false)
	, autoDisplayEnabled(true)
	, updateFrequencyHours(2)
	, showDownloadErrorWarningBox(true)
	, weHadAnErrorDuringLastUpdate(false)
	, flagUmbraVisible(false)
	, flagUmbraAtFixedAltitude(false)
	, umbraColor(1.0f, 0.0f, 0.0f)
	, fixedUmbraAltitude(1000.0)
	, flagPenumbraVisible(false)
	, penumbraColor(1.0f, 0.0f, 0.0f)
	, lastSelectedSatellite(QString())
	#if(SATELLITES_PLUGIN_IRIDIUM == 1)
	, iridiumFlaresPredictionDepth(7)
	#endif
{
	setObjectName("Satellites");
#ifndef NO_GUI
	configDialog = new SatellitesDialog();
#endif
}

void Satellites::deinit()
{
	Satellite::hintTexture.clear();
	texPointer.clear();
	texCross.clear();
}

Satellites::~Satellites()
{
#ifndef NO_GUI
	delete configDialog;
#endif
}


void Satellites::init()
{
	QSettings* conf = StelApp::getInstance().getSettings();

	try
	{
		// TODO: Compatibility with installation-dir modules? --BM
		// It seems that the original code couldn't handle them either.
		QString dirPath = StelFileMgr::getUserDir() + "/modules/Satellites";
		// TODO: Ideally, this should return a QDir object
		StelFileMgr::makeSureDirExistsAndIsWritable(dirPath);
		dataDir.setPath(dirPath);

		// load standard magnitudes and RCS data for satellites
		loadExtraData();

		// If no settings in the main config file, create with defaults
		if (!conf->childGroups().contains("Satellites"))
		{
			//qDebug() << "Satellites: created section in config file.";
			restoreDefaultSettings();
			restoreDefaultTleSources();
		}

		// populate settings from main config file.
		loadSettings();

		// absolute file name for inner catalogue of the satellites
		catalogPath = dataDir.absoluteFilePath("satellites.json");

		// Load and find resources used in the plugin
		texPointer = StelApp::getInstance().getTextureManager().createTexture(StelFileMgr::getInstallationDir()+"/textures/pointeur5.png");
		texCross = StelApp::getInstance().getTextureManager().createTexture(StelFileMgr::getInstallationDir()+"/textures/cross.png");
		Satellite::hintTexture = StelApp::getInstance().getTextureManager().createTexture(":/satellites/hint.png");

		// key bindings and other actions		
		QString satGroup = N_("Satellites");
		addAction("actionShow_Satellite_Hints", satGroup, N_("Artificial satellites"), "flagHintsVisible", "Ctrl+Z");
		addAction("actionShow_Satellite_Labels", satGroup, N_("Satellite labels"), "flagLabelsVisible", "Alt+Shift+Z");
#ifndef NO_GUI
		addAction("actionShow_Satellite_ConfigDialog_Global", satGroup, N_("Show settings dialog"), configDialog, "visible", "Alt+Z");

		// Gui toolbar button
		StelGui* gui = dynamic_cast<StelGui*>(StelApp::getInstance().getGui());
		if (gui)
		{
			toolbarButton = new StelButton(nullptr,
						       QPixmap(":/satellites/bt_satellites_on.png"),
						       QPixmap(":/satellites/bt_satellites_off.png"),
						       QPixmap(":/graphicGui/miscGlow32x32.png"),
						       "actionShow_Satellite_Hints",
						       false,
						       "actionShow_Satellite_ConfigDialog_Global");
			gui->getButtonBar()->addButton(toolbarButton, "065-pluginsGroup");
		}
#endif
	}
	catch (std::runtime_error &e)
	{
		qWarning() << "[Satellites] init error: " << e.what();
		return;
	}
	// If the json file does not already exist, create it from the resource in the Qt resource
	if(QFileInfo::exists(catalogPath))
	{
		if (!checkJsonFileFormat() || readCatalogVersion() != SatellitesCatalogVersion)
		{
			displayMessage(q_("The old satellites.json file is no longer compatible - using default file"), "#bb0000");
			restoreDefaultCatalog();
		}
	}
	else
	{
		qInfo().noquote() << "[Satellites] satellites.json does not exist - copying default file to " << QDir::toNativeSeparators(catalogPath);
		restoreDefaultCatalog();
	}

	qInfo().noquote() << "[Satellites] loading catalogue file:" << QDir::toNativeSeparators(catalogPath);

	// create satellites according to content of satellites.json file
	loadCatalog();
	// create list of "supergroups" for satellites
	createSuperGroupsList();

	// Set up download manager and the update schedule
	downloadMgr = new QNetworkAccessManager(this);
	connect(downloadMgr, &QNetworkAccessManager::finished, this, &Satellites::saveDownloadedUpdate);
	updateState = CompleteNoUpdates;
	updateTimer = new QTimer(this);
	updateTimer->setSingleShot(false);   // recurring check for update
	updateTimer->setInterval(13000);     // check once every 13 seconds to see if it is time for an update
	connect(updateTimer, &QTimer::timeout, this, &Satellites::checkForUpdate);
	updateTimer->start();

	SolarSystem* ssystem = GETSTELMODULE(SolarSystem);
	earth = ssystem->getEarth();
	sun = ssystem->getSun();
	GETSTELMODULE(StelObjectMgr)->registerStelObjectMgr(this);

	// Handle changes to the observer location or wide range of dates:
	StelCore* core = StelApp::getInstance().getCore();
	connect(core, &StelCore::locationChanged, this, &Satellites::updateObserverLocation);
	connect(core, &StelCore::configurationDataSaved, this, &Satellites::saveSettings);
	connect(&StelApp::getInstance(), &StelApp::languageChanged, this, &Satellites::translateData);

	connect(this, &Satellites::satSelectionChanged, this, &Satellites::changeSelectedSatellite);

	bindingGroups();
}

void Satellites::setLastUpdate(QDateTime last)
{
	lastUpdate.first = last.toUTC();
	lastUpdate.second = StelUtils::qDateTimeToJd(lastUpdate.first);
}
void Satellites::setLastUpdate(double last)
{
	lastUpdate.second = last;
	lastUpdate.first = StelUtils::jdToQDateTime(lastUpdate.second, Qt::UTC);
}

void Satellites::translateData()
{
	bindingGroups();
	for (const auto& sat : std::as_const(satellites))
	{
		if (sat->initialized)
			sat->recomputeSatData();
	}
}

void Satellites::updateSatellitesVisibility()
{
	if (getFlagHintsVisible())
		setFlagHintsVisible(false);
}

void Satellites::bindingGroups()
{
	StelActionMgr* actionMgr = StelApp::getInstance().getStelActionManager();
	QStringList groups = getGroupIdList();
	QString satGroup = N_("Satellites");
	QString showSatGroup = q_("Show satellites from the group");
	QString hideSatGroup = q_("Hide satellites from the group");
	for (auto constIterator = groups.constBegin(); constIterator != groups.constEnd(); ++constIterator)
	{
		QString groupId = (*constIterator).toLocal8Bit().constData();
		QString actionShowName = QString("actionShow_Satellite_Group_%1").arg(groupId);
		QString actionShowDescription = QString("%1 \"%2\"").arg(showSatGroup, q_(groupId));
		StelAction* actionShow = actionMgr->findAction(actionShowName);
		if (actionShow)
			actionMgr->findAction(actionShowName)->setText(actionShowDescription);
		else
			addAction(actionShowName, satGroup, actionShowDescription, this, [=](){setSatGroupVisible(groupId, true);});

		QString actionHideName = QString("actionHide_Satellite_Group_%1").arg(groupId);
		QString actionHideDescription = QString("%1 \"%2\"").arg(hideSatGroup, q_(groupId));
		StelAction* actionHide = actionMgr->findAction(actionHideName);
		if (actionHide)
			actionMgr->findAction(actionHideName)->setText(actionHideDescription);
		else
			addAction(actionHideName, satGroup, actionHideDescription, this, [=](){setSatGroupVisible(groupId, false);});
	}
}

void Satellites::setSatGroupVisible(const QString& groupId, bool visible)
{
	for (const auto& sat : std::as_const(satellites))
	{
		if (sat->initialized && sat->groups.contains(groupId))
		{
			SatFlags flags = sat->getFlags();
			visible ? flags |= SatDisplayed : flags &= ~SatDisplayed;
			sat->setFlags(flags);
		}
	}
	emit satGroupVisibleChanged();
}

bool Satellites::backupCatalog(bool deleteOriginal)
{
	QFile old(catalogPath);
	if (!old.exists())
	{
		qWarning() << "[Satellites] no file to backup";
		return false;
	}

	QString backupPath = catalogPath + ".old";
	if (QFileInfo::exists(backupPath))
		QFile(backupPath).remove();

	if (old.copy(backupPath))
	{
		if (deleteOriginal)
		{
			if (!old.remove())
			{
				qWarning() << "[Satellites] Unable to remove old catalogue file!";
				return false;
			}
		}
	}
	else
	{
		qWarning() << "[Satellites] Failed to back up catalogue file as"
			   << QDir::toNativeSeparators(backupPath);
		return false;
	}
	return true;
}

double Satellites::getCallOrder(StelModuleActionName actionName) const
{
	if (actionName==StelModule::ActionDraw)
		return StelApp::getInstance().getModuleMgr().getModule("SolarSystem")->getCallOrder(actionName)+1.;
	return 0;
}

QList<StelObjectP> Satellites::searchAround(const Vec3d& av, double limitFov, const StelCore* core) const
{
	QList<StelObjectP> result;
	if (!hintFader)
		return result;

	if (qAbs(core->getTimeRate())>=Satellite::timeRateLimit) // Do not show satellites when time rate is over limit
		return result;

	if (core->getCurrentPlanet()!=earth || !isValidRangeDates(core))
		return result;

	Vec3d v(av);
	v.normalize();
	double cosLimFov = cos(limitFov * M_PI/180.);
	Vec3d equPos;

	for (const auto& sat : satellites)
	{
		if (sat->initialized && sat->displayed)
		{
			equPos = sat->XYZ;
			equPos.normalize();
			if (equPos[0]*v[0] + equPos[1]*v[1] + equPos[2]*v[2]>=cosLimFov)
			{
				result.append(qSharedPointerCast<StelObject>(sat));
			}
		}
	}
	return result;
}

StelObjectP Satellites::searchByNameI18n(const QString& nameI18n) const
{
	if (!hintFader)
		return nullptr;

	StelCore* core = StelApp::getInstance().getCore();

	if (qAbs(core->getTimeRate())>=Satellite::timeRateLimit) // Do not show satellites when time rate is over limit
		return nullptr;

	if (core->getCurrentPlanet()!=earth || !isValidRangeDates(core))
		return nullptr;
	
	QString objw = nameI18n.toUpper();
	
	StelObjectP result = searchByNoradNumber(objw);
	if (result)
		return result;

	result = searchByInternationalDesignator(objw);
	if (result)
		return result;

	for (const auto& sat : satellites)
	{
		if (sat->initialized && sat->displayed)
		{
			if (sat->getNameI18n().toUpper() == objw)
				return qSharedPointerCast<StelObject>(sat);
		}
	}

	return nullptr;
}

StelObjectP Satellites::searchByName(const QString& englishName) const
{
	if (!hintFader)
		return nullptr;

	StelCore* core = StelApp::getInstance().getCore();

	if (qAbs(core->getTimeRate())>=Satellite::timeRateLimit) // Do not show satellites when time rate is over limit
		return nullptr;

	if (core->getCurrentPlanet()!=earth || !isValidRangeDates(core))
		return nullptr;

	QString objw = englishName.toUpper();
	
	StelObjectP result = searchByNoradNumber(objw);
	if (result)
		return result;
	
	result = searchByInternationalDesignator(objw);
	if (result)
		return result;

	for (const auto& sat : satellites)
	{
		if (sat->initialized && sat->displayed)
		{
			if (sat->getEnglishName().toUpper() == objw)
				return qSharedPointerCast<StelObject>(sat);
		}
	}

	return nullptr;
}

StelObjectP Satellites::searchByID(const QString &id) const
{
	for (const auto& sat : satellites)
	{
		if (sat->initialized && sat->getID() == id)
		{
			return qSharedPointerCast<StelObject>(sat);
		}
	}

	return nullptr;
}

StelObjectP Satellites::searchByNoradNumber(const QString &noradNumber) const
{
	if (!hintFader)
		return nullptr;

	StelCore* core = StelApp::getInstance().getCore();

	if (qAbs(core->getTimeRate())>=Satellite::timeRateLimit) // Do not show satellites when time rate is over limit
		return nullptr;

	if (core->getCurrentPlanet()!=earth || !isValidRangeDates(core))
		return nullptr;
	
	// If the search string is a catalogue number...
	static const QRegularExpression regExp("^(NORAD)\\s*(\\d+)\\s*$");
	QRegularExpressionMatch match=regExp.match(noradNumber);
	if (match.hasMatch())
	{
		QString numberString = match.captured(2);
		
		for (const auto& sat : satellites)
		{
			if (sat->initialized && sat->displayed)
			{
				if (sat->getCatalogNumberString() == numberString)
					return qSharedPointerCast<StelObject>(sat);
			}
		}
	}
	
	return StelObjectP();
}

StelObjectP Satellites::searchByInternationalDesignator(const QString &intlDesignator) const
{
	if (!hintFader)
		return nullptr;

	StelCore* core = StelApp::getInstance().getCore();

	if (qAbs(core->getTimeRate())>=Satellite::timeRateLimit) // Do not show satellites when time rate is over limit
		return nullptr;

	if (core->getCurrentPlanet()!=earth || !isValidRangeDates(core))
		return nullptr;

	// If the search string is an international designator...
	static const QRegularExpression regExp("^(\\d+)-(\\w*)\\s*$");
	QRegularExpressionMatch match=regExp.match(intlDesignator);
	if (match.hasMatch())
	{
		QString designator = QString("%1-%2").arg(match.captured(1), match.captured(2));

		for (const auto& sat : satellites)
		{
			if (sat->initialized && sat->displayed)
			{
				if (sat->getInternationalDesignator() == designator)
					return qSharedPointerCast<StelObject>(sat);
			}
		}
	}

	return StelObjectP();
}


QVector<QPair<QString,StelObjectP>> Satellites::listMatchingObjects(const QString& objPrefix, int maxNbItem, bool useStartOfWords) const
{
	QVector<QPair<QString,StelObjectP>> result;
	if (!hintFader || maxNbItem <= 0)
		return result;

	StelCore* core = StelApp::getInstance().getCore();

	if (qAbs(core->getTimeRate())>=Satellite::timeRateLimit) // Do not show satellites when time rate is over limit
		return result;

	if (core->getCurrentPlanet()!=earth || !isValidRangeDates(core))
		return result;

	QString objw = objPrefix.toUpper();

	QString numberPrefix;
	static const QRegularExpression regExp("^(NORAD)\\s*(\\d+)\\s*$");
	QRegularExpressionMatch match=regExp.match(objw);
	if (match.hasMatch())
	{
		QString numberString = match.captured(2);
		bool ok;
		/* int number = */ numberString.toInt(&ok);
		if (ok)
			numberPrefix = numberString;
	}

	QString designatorPrefix;
	static const QRegularExpression regExp2("^(\\d+)-(\\w*)\\s*$");
	QRegularExpressionMatch match2=regExp2.match(objw);
	if (match2.hasMatch())
		designatorPrefix = QString("%1-%2").arg(match2.captured(1), match2.captured(2));

	QVector<QPair<QString,StelObjectP>> names;
	for (const auto& sobj : satellites)
	{
		if (!sobj->initialized || !sobj->displayed)
			continue;

		names.append({sobj->getNameI18n(), StelObjectP(sobj)});
		names.append({sobj->getEnglishName(), StelObjectP(sobj)});
		if (!numberPrefix.isEmpty() && sobj->getCatalogNumberString().startsWith(numberPrefix))
			names.append({QString("NORAD %1").arg(sobj->getCatalogNumberString()), StelObjectP(sobj)});
		if (!designatorPrefix.isEmpty() && sobj->getInternationalDesignator().startsWith(designatorPrefix))
			names.append({sobj->getInternationalDesignator(), StelObjectP(sobj)});
	}

	QString fullMatchName;
	StelObjectP fullMatchP;
	for (const auto& [name,obj] : std::as_const(names))
	{
		if (!matchObjectName(name, objPrefix, useStartOfWords))
			continue;

		if (name==objPrefix)
		{
			fullMatchName = name;
			fullMatchP = obj;
		}
		else
			result.append({name, obj});

		if (result.size() >= maxNbItem)
			break;
	}

	std::sort(result.begin(), result.end(), [](auto& a, auto& b){ return a.first < b.first; });
	if (!fullMatchName.isEmpty())
		result.prepend({fullMatchName, fullMatchP});

	return result;
}

QVector<QPair<QString,StelObjectP>> Satellites::listAllObjects(bool inEnglish) const
{
	QVector<QPair<QString,StelObjectP>> result;

	if (!hintFader)
		return result;

	StelCore* core = StelApp::getInstance().getCore();

	if (qAbs(core->getTimeRate())>=Satellite::timeRateLimit) // Do not show satellites when time rate is over limit
		return result;

	if (core->getCurrentPlanet()!=earth || !isValidRangeDates(core))
		return result;

	for (const auto& sat : satellites)
	{
		if (inEnglish)
			result.append({sat->getEnglishName(), StelObjectP(sat)});
		else
			result.append({sat->getNameI18n(), StelObjectP(sat)});
	}
	return result;
}

bool Satellites::configureGui(bool show)
{
#ifdef NO_GUI
	return false;
#else
	if (show)
		configDialog->setVisible(true);
	return true;
#endif
}

void Satellites::restoreDefaults(void)
{
	restoreDefaultSettings();
	restoreDefaultTleSources();
	restoreDefaultCatalog();	
	loadCatalog();
	loadSettings();
}

void Satellites::restoreDefaultTleSources()
{
	/*
	 * This list should contain all groups from https://celestrak.org/NORAD/elements/.
	 * According to Celestrak's own docs, the 'active' group contains everything from starlink, so we should avoid fetching them twice.
	 * Currently we cannot really deactivate satellites per file, the true/flag only controls whether new satellites in each file should be added.
	 * Users could decide to delete 'active' and only keep e.g. the 100 brightest, a.k.a. 'visual'
	 * which also include rocket boosters or bright defunct satellites not listed elsewhere.
	 * An entirely different solution would be interfacing https://celestrak.org/satcat/
	 */
	// Format: group name, auto-add flag
	const QMap<QString, bool> celestrak = {
		// Special-Interest Satellites
		{ "last-30-days", true }, // new
		{ "stations", true },  // ISS, Tiangong, ...
		{ "visual", true }, // 100 brightest
		{ "active", true }, // all operational, but no dead rocket boosters or defunct satellites
		{ "analyst", false }, // problematic
		// Weather & Earth Resources Satellites
		{ "weather", false }, { "resource", false }, { "sarsat", false }, { "dmc", false }, { "tdrss", false },
		{ "argos", false }, { "planet", false }, { "spire", false },
		// Communications Satellites
		{ "geo", false }, { "intelsat", false }, { "eutelsat", false },
		// { "starlink", true  },  // Taken out because already included in 'active'.
		{ "qianfan", false },
		{ "kuiper", false }, { "orbcomm", false }, { "amateur", true  }, { "x-comm", false }, { "ses", false },
		{ "telesat", false }, { "oneweb", true  }, { "hulianwang", false }, { "iridium-NEXT", false }, { "globalstar", false },
		{ "satnogs", false }, { "other-comm", false },
		// Navigation Satellites
		{ "gnss", true  }, { "gps-ops", true  }, { "galileo", true  }, { "glo-ops", true  }, { "beidou", true  }, { "sbas", false },
		// Scientific Satellites
		{ "science", true  }, { "geodetic", false },{ "engineering", false }, { "education", false },
		// Miscellaneous Satellites
		{ "military", false }, { "radar", false }, { "cubesat", false }
	};
	QStringList urls;
	// Details: https://celestrak.org/NORAD/documentation/gp-data-formats.php
	QString celestrackBaseURL = "https://celestrak.org/NORAD/elements/gp.php?GROUP=%1&FORMAT=CSV";
	// TLE sources from Celestrak
	for (auto group = celestrak.begin(); group != celestrak.end(); ++group)
	{
		QString url = celestrackBaseURL.arg(group.key());
		if (group.value()) // Auto-add ON!
			urls << QString("1,%1").arg(url);
		else
			urls << url;
	}
	// Other sources and supplemental data from Celestrack
	urls << "https://www.amsat.org/amsat/ftp/keps/current/nasabare.txt"
	     << "https://mmccants.org/tles/classfd.zip";

	saveTleSources(urls);
}

void Satellites::restoreDefaultSettings()
{
	QSettings* conf = StelApp::getInstance().getSettings();
	conf->beginGroup("Satellites");

	// delete all existing Satellite settings...
	conf->remove("");

	conf->setValue("show_satellite_hints", true);
	conf->setValue("show_satellite_labels", false);
	conf->setValue("updates_enabled", true);
	conf->setValue("auto_add_enabled", true);
	conf->setValue("auto_remove_enabled", true);
	conf->setValue("hint_color", "0.7,0.7,0.7");
	conf->setValue("invisible_satellite_color", "0.2,0.2,0.2");
	conf->setValue("transit_satellite_color", "0.0,0.0,0.0");
	conf->setValue("hint_font_size", 10);
	conf->setValue("update_frequency_hours", 72);
	conf->setValue("orbit_line_flag", false);
	conf->setValue("orbit_line_segments", 90);
	conf->setValue("orbit_fade_segments", 5);
	conf->setValue("orbit_segment_duration", 20);
	conf->setValue("valid_epoch_age", 30);
	conf->setValue("iconic_mode_enabled", false);
	conf->setValue("hide_invisible_satellites", false);
	conf->setValue("colored_invisible_satellites", true);
	conf->setValue("umbra_flag", false);
	conf->setValue("umbra_fixed_altitude_flag", false);
	conf->setValue("umbra_color", "1.0,0.0,0.0");
	conf->setValue("umbra_fixed_altitude", 1000.0);
	conf->setValue("penumbra_flag", false);
	conf->setValue("penumbra_color", "1.0,0.0,0.0");
	conf->setValue("cf_magnitude_flag", false);
	conf->setValue("cf_apogee_flag", false);
	conf->setValue("cf_apogee_min", 20000.);
	conf->setValue("cf_apogee_max", 55000.);
	conf->setValue("cf_perigee_flag", false);
	conf->setValue("cf_perigee_min", 200.);
	conf->setValue("cf_perigee_max", 1500.);
	conf->setValue("cf_eccentricity_flag", false);
	conf->setValue("cf_eccentricity_min", 0.3);
	conf->setValue("cf_eccentricity_max", 0.9);
	conf->setValue("cf_period_flag", false);
	conf->setValue("cf_period_min", 0.);
	conf->setValue("cf_period_max", 150.);
	conf->setValue("cf_inclination_flag", false);
	conf->setValue("cf_inclination_min", 120.);
	conf->setValue("cf_inclination_max", 180.);
	conf->setValue("cf_rcs_flag", false);
	conf->setValue("cf_rcs_min", 0.1);
	conf->setValue("cf_rcs_max", 100.);
	conf->setValue("vf_altitude_flag", false);
	conf->setValue("vf_altitude_min", 200.);
	conf->setValue("vf_altitude_max", 1500.);
	
	conf->endGroup(); // saveTleSources() opens it for itself
}

void Satellites::restoreDefaultCatalog()
{
	if (QFileInfo::exists(catalogPath))
		backupCatalog(true);

	QFile src(":/satellites/satellites.json");
	if (!src.copy(catalogPath))
	{
		qWarning() << "[Satellites] cannot copy json resource to " + QDir::toNativeSeparators(catalogPath);
	}
	else
	{
		qDebug() << "[Satellites] copied default satellites.json to " << QDir::toNativeSeparators(catalogPath);
		// The resource is read only, and the new file inherits this...  make sure the new file
		// is writeable by the Stellarium process so that updates can be done.
		QFile dest(catalogPath);
		dest.setPermissions(dest.permissions() | QFile::WriteOwner);

		// Make sure that in the case where an online update has previously been done, but
		// the json file has been manually removed, that an update is scheduled in a timely
		// manner
		StelApp::getInstance().getSettings()->remove("Satellites/last_update");
		setLastUpdate(QDateTime::fromString("2015-05-01T12:00:00", Qt::ISODate));
	}
}

void Satellites::loadSettings()
{
	QSettings* conf = StelApp::getInstance().getSettings();
	conf->beginGroup("Satellites");

	// Load update sources list...
	updateUrls.clear();
	
	// Backward compatibility: try to detect and read an old-style array.
	// TODO: Assume that the user hasn't modified their conf in a stupid way?
//	if (conf->contains("tle_url0")) // This can skip some operations...
	static const QRegularExpression keyRE("^tle_url\\d+$");
	QStringList urls;
	bool urlWasUpdated = false;
	for (const auto& key : conf->childKeys())
	{
		if (keyRE.match(key).hasMatch())
		{
			QString url = conf->value(key).toString();
			conf->remove(key); // Delete old-style keys
			if (url.isEmpty())
				continue;

			// celestrak.com moved to celestrak.org
			if (url.contains("celestrak.com", Qt::CaseInsensitive))
			{
				url.replace("celestrak.com", "celestrak.org", Qt::CaseInsensitive);
				urlWasUpdated = true;
			}

			// simple text files are removed
			if (url.contains("celestrak.org", Qt::CaseInsensitive) && url.endsWith(".txt", Qt::CaseInsensitive))
			{
				url.replace("NORAD/elements/", "NORAD/elements/gp.php?GROUP=", Qt::CaseInsensitive);
				url.replace(".txt", "&FORMAT=CSV", Qt::CaseInsensitive);
				urlWasUpdated = true;
			}

			// replace obsolete TLE entry from older installations
			if (url.contains("celestrak.org", Qt::CaseInsensitive) && url.contains("&FORMAT=TLE", Qt::CaseInsensitive))
			{
				url.replace("&FORMAT=TLE", "&FORMAT=CSV", Qt::CaseInsensitive);
				urlWasUpdated = true;
			}

			urls << url;
		}
	}
	// If any have been read, save them in the new format.
	if (!urls.isEmpty())
	{
		conf->endGroup();
		setTleSources(urls);		
		if (urlWasUpdated)
		{
			saveTleSources(urls);
			qWarning() << "[Satellites] updated an old-style array of TLE sources";
		}
		conf->beginGroup("Satellites");
	}
	else
	{
		int size = conf->beginReadArray("tle_sources");
		bool urlWasUpdated = false;
		for (int i = 0; i < size; i++)
		{
			conf->setArrayIndex(i);
			QString url = conf->value("url").toString();
			if (!url.isEmpty())
			{
				// celestrak.com moved to celestrak.org
				if (url.contains("celestrak.com", Qt::CaseInsensitive))
				{
					url.replace("celestrak.com", "celestrak.org", Qt::CaseInsensitive);
					urlWasUpdated = true;
				}

				// simple text files are removed
				if (url.contains("celestrak.org", Qt::CaseInsensitive) && url.endsWith(".txt", Qt::CaseInsensitive))
				{
					url.replace("NORAD/elements/", "NORAD/elements/gp.php?GROUP=", Qt::CaseInsensitive);
					url.replace(".txt", "&FORMAT=CSV", Qt::CaseInsensitive);
					urlWasUpdated = true;
				}

				// replace obsolete TLE entry from older installations
				if (url.contains("celestrak.org", Qt::CaseInsensitive) && url.contains("&FORMAT=TLE", Qt::CaseInsensitive))
				{
					url.replace("&FORMAT=TLE", "&FORMAT=CSV", Qt::CaseInsensitive);
					urlWasUpdated = true;
				}

				if (conf->value("add_new").toBool())
					url.prepend("1,");
				updateUrls.append(url);
			}
		}
		conf->endArray();
		if (urlWasUpdated)
		{
			conf->endGroup();
			saveTleSources(updateUrls);
			qWarning() << "[Satellites] updated list of TLE sources";
			conf->beginGroup("Satellites");
		}
	}
	
	// NOTE: Providing default values AND using restoreDefaultSettings() to create the section seems redundant. --BM 
	
	// updater related settings...
	updateFrequencyHours = qMax(2, conf->value("update_frequency_hours", 72).toInt());
	// last update default is the first Towel Day.  <3 DA
	setLastUpdate(QDateTime::fromString(conf->value("last_update", "2001-05-25T12:00:00").toString(), Qt::ISODate));
	setFlagHintsVisible(conf->value("show_satellite_hints", true).toBool());
	Satellite::showLabels = conf->value("show_satellite_labels", false).toBool();
	updatesEnabled = conf->value("updates_enabled", true).toBool();
	autoAddEnabled = conf->value("auto_add_enabled", true).toBool();
	autoRemoveEnabled = conf->value("auto_remove_enabled", true).toBool();
	autoDisplayEnabled = conf->value("auto_display_enabled", true).toBool();
#if(SATELLITES_PLUGIN_IRIDIUM == 1)
	iridiumFlaresPredictionDepth = conf->value("flares_prediction_depth", 7).toInt();
#endif

	// Get a font for labels
	labelFontSize = conf->value("hint_font_size", 10).toInt();

	// orbit drawing params
	Satellite::orbitLinesFlag = conf->value("orbit_line_flag", false).toBool();
	Satellite::orbitLineSegments = conf->value("orbit_line_segments", 180).toInt();
	Satellite::orbitLineFadeSegments = conf->value("orbit_fade_segments", 5).toInt();
	Satellite::orbitLineSegmentDuration = conf->value("orbit_segment_duration", 5).toInt();
	Satellite::orbitLineThickness = conf->value("orbit_line_thickness", 1).toInt();
	setInvisibleSatelliteColor(Vec3f(conf->value("invisible_satellite_color", "0.2,0.2,0.2").toString()));
	setTransitSatelliteColor(Vec3f(conf->value("transit_satellite_color", "0.0,0.0,0.0").toString()));
	Satellite::timeRateLimit = conf->value("time_rate_limit", 0.1).toDouble();
	Satellite::tleEpochAge = conf->value("valid_epoch_age", 30).toInt();

	// umbra/penumbra
	setFlagUmbraVisible(conf->value("umbra_flag", false).toBool());
	setFlagUmbraAtFixedAltitude(conf->value("umbra_fixed_altitude_flag", false).toBool());
	setUmbraColor(Vec3f(conf->value("umbra_color", "1.0,0.0,0.0").toString()));
	setUmbraAltitude(conf->value("umbra_fixed_altitude", 1000.0).toDouble());
	setFlagPenumbraVisible(conf->value("penumbra_flag", false).toBool());
	setPenumbraColor(Vec3f(conf->value("penumbra_color", "1.0,0.0,0.0").toString()));

	// iconic mode
	setFlagIconicMode(conf->value("iconic_mode_enabled", false).toBool());
	setFlagHideInvisible(conf->value("hide_invisible_satellites", false).toBool());
	setFlagColoredInvisible(conf->value("colored_invisible_satellites", true).toBool());

	// custom filter
	setFlagCFKnownStdMagnitude(conf->value("cf_magnitude_flag", false).toBool());
	setFlagCFApogee(conf->value("cf_apogee_flag", false).toBool());
	setMinCFApogee(conf->value("cf_apogee_min", 20000.).toDouble());
	setMaxCFApogee(conf->value("cf_apogee_max", 55000.).toDouble());
	setFlagCFPerigee(conf->value("cf_perigee_flag", false).toBool());
	setMinCFPerigee(conf->value("cf_perigee_min", 200.).toDouble());
	setMaxCFPerigee(conf->value("cf_perigee_max", 1500.).toDouble());
	setFlagCFEccentricity(conf->value("cf_eccentricity_flag", false).toBool());
	setMinCFEccentricity(conf->value("cf_eccentricity_min", 0.3).toDouble());
	setMaxCFEccentricity(conf->value("cf_eccentricity_max", 0.9).toDouble());
	setFlagCFPeriod(conf->value("cf_period_flag", false).toBool());
	setMinCFPeriod(conf->value("cf_period_min", 0.).toDouble());
	setMaxCFPeriod(conf->value("cf_period_max", 150.).toDouble());
	setFlagCFInclination(conf->value("cf_inclination_flag", false).toBool());
	setMinCFInclination(conf->value("cf_inclination_min", 120.).toDouble());
	setMaxCFInclination(conf->value("cf_inclination_max", 180.).toDouble());
	setFlagCFRCS(conf->value("cf_rcs_flag", false).toBool());
	setMinCFRCS(conf->value("cf_rcs_min", 0.1).toDouble());
	setMaxCFRCS(conf->value("cf_rcs_max", 100.).toDouble());

	// visual filter
	setFlagVFAltitude(conf->value("vf_altitude_flag", false).toBool());
	setMinVFAltitude(conf->value("vf_altitude_min", 200.).toDouble());
	setMaxVFAltitude(conf->value("vf_altitude_max", 500.).toDouble());
	setFlagVFMagnitude(conf->value("vf_magnitude_flag", false).toBool());
	setMinVFMagnitude(conf->value("vf_magnitude_min", 8.).toDouble());
	setMaxVFMagnitude(conf->value("vf_magnitude_max", -8.).toDouble());

	// custom filter
	setFlagCFKnownStdMagnitude(conf->value("cf_magnitude_flag", false).toBool());
	setFlagCFApogee(conf->value("cf_apogee_flag", false).toBool());
	setMinCFApogee(conf->value("cf_apogee_min", 20000.).toDouble());
	setMaxCFApogee(conf->value("cf_apogee_max", 55000.).toDouble());
	setFlagCFPerigee(conf->value("cf_perigee_flag", false).toBool());
	setMinCFPerigee(conf->value("cf_perigee_min", 200.).toDouble());
	setMaxCFPerigee(conf->value("cf_perigee_max", 1500.).toDouble());
	setFlagCFEccentricity(conf->value("cf_eccentricity_flag", false).toBool());
	setMinCFEccentricity(conf->value("cf_eccentricity_min", 0.3).toDouble());
	setMaxCFEccentricity(conf->value("cf_eccentricity_max", 0.9).toDouble());
	setFlagCFPeriod(conf->value("cf_period_flag", false).toBool());
	setMinCFPeriod(conf->value("cf_period_min", 0.).toDouble());
	setMaxCFPeriod(conf->value("cf_period_max", 150.).toDouble());
	setFlagCFInclination(conf->value("cf_inclination_flag", false).toBool());
	setMinCFInclination(conf->value("cf_inclination_min", 120.).toDouble());
	setMaxCFInclination(conf->value("cf_inclination_max", 180.).toDouble());
	setFlagCFRCS(conf->value("cf_rcs_flag", false).toBool());
	setMinCFRCS(conf->value("cf_rcs_min", 0.1).toDouble());
	setMaxCFRCS(conf->value("cf_rcs_max", 100.).toDouble());

	conf->endGroup();
}

void Satellites::saveSettingsToConfig()
{
	QSettings* conf = StelApp::getInstance().getSettings();
	conf->beginGroup("Satellites");

	// updater related settings...
	conf->setValue("update_frequency_hours", updateFrequencyHours);
	conf->setValue("show_satellite_hints", getFlagHintsVisible());
	conf->setValue("show_satellite_labels", Satellite::showLabels);
	conf->setValue("updates_enabled", updatesEnabled );
	conf->setValue("auto_add_enabled", autoAddEnabled);
	conf->setValue("auto_remove_enabled", autoRemoveEnabled);
	conf->setValue("auto_display_enabled", autoDisplayEnabled);
#if(SATELLITES_PLUGIN_IRIDIUM == 1)
	conf->setValue("flares_prediction_depth", iridiumFlaresPredictionDepth);
#endif

	// Get a font for labels
	conf->setValue("hint_font_size", labelFontSize);

	// orbit drawing params
	conf->setValue("orbit_line_flag", Satellite::orbitLinesFlag);
	conf->setValue("orbit_line_segments", Satellite::orbitLineSegments);
	conf->setValue("orbit_fade_segments", Satellite::orbitLineFadeSegments);
	conf->setValue("orbit_segment_duration", Satellite::orbitLineSegmentDuration);
	conf->setValue("orbit_line_thickness", Satellite::orbitLineThickness);

	conf->setValue("valid_epoch_age", Satellite::tleEpochAge);

	// umbra/penumbra
	conf->setValue("umbra_flag", getFlagUmbraVisible());
	conf->setValue("umbra_fixed_altitude_flag", getFlagUmbraAtFixedAltitude());
	conf->setValue("umbra_color", getUmbraColor().toStr());
	conf->setValue("umbra_fixed_altitude", getUmbraAltitude());
	conf->setValue("penumbra_flag", getFlagPenumbraVisible());
	conf->setValue("penumbra_color", getPenumbraColor().toStr());

	// iconic mode
	conf->setValue("iconic_mode_enabled", getFlagIconicMode());
	conf->setValue("hide_invisible_satellites", getFlagHideInvisible());
	conf->setValue("colored_invisible_satellites", getFlagColoredInvisible());

	// custom filter
	conf->setValue("cf_magnitude_flag", getFlagCFKnownStdMagnitude());
	conf->setValue("cf_apogee_flag", getFlagCFApogee());
	conf->setValue("cf_apogee_min", getMinCFApogee());
	conf->setValue("cf_apogee_max", getMaxCFApogee());
	conf->setValue("cf_perigee_flag", getFlagCFPerigee());
	conf->setValue("cf_perigee_min", getMinCFPerigee());
	conf->setValue("cf_perigee_max", getMaxCFPerigee());
	conf->setValue("cf_eccentricity_flag", getFlagCFEccentricity());
	conf->setValue("cf_eccentricity_min", getMinCFEccentricity());
	conf->setValue("cf_eccentricity_max", getMaxCFEccentricity());
	conf->setValue("cf_period_flag", getFlagCFPeriod());
	conf->setValue("cf_period_min", getMinCFPeriod());
	conf->setValue("cf_period_max", getMaxCFPeriod());
	conf->setValue("cf_inclination_flag", getFlagCFInclination());
	conf->setValue("cf_inclination_min", getMinCFInclination());
	conf->setValue("cf_inclination_max", getMaxCFInclination());
	conf->setValue("cf_rcs_flag", getFlagCFRCS());
	conf->setValue("cf_rcs_min", getMinCFRCS());
	conf->setValue("cf_rcs_max", getMaxCFRCS());

	// visual filter
	conf->setValue("vf_altitude_flag", getFlagVFAltitude());
	conf->setValue("vf_altitude_min", getMinVFAltitude());
	conf->setValue("vf_altitude_max", getMaxVFAltitude());
	conf->setValue("vf_magnitude_flag", getFlagVFMagnitude());
	conf->setValue("vf_magnitude_min", getMinVFMagnitude());
	conf->setValue("vf_magnitude_max", getMaxVFMagnitude());

	// custom filter
	conf->setValue("cf_magnitude_flag", getFlagCFKnownStdMagnitude());
	conf->setValue("cf_apogee_flag", getFlagCFApogee());
	conf->setValue("cf_apogee_min", getMinCFApogee());
	conf->setValue("cf_apogee_max", getMaxCFApogee());
	conf->setValue("cf_perigee_flag", getFlagCFPerigee());
	conf->setValue("cf_perigee_min", getMinCFPerigee());
	conf->setValue("cf_perigee_max", getMaxCFPerigee());
	conf->setValue("cf_eccentricity_flag", getFlagCFEccentricity());
	conf->setValue("cf_eccentricity_min", getMinCFEccentricity());
	conf->setValue("cf_eccentricity_max", getMaxCFEccentricity());
	conf->setValue("cf_period_flag", getFlagCFPeriod());
	conf->setValue("cf_period_min", getMinCFPeriod());
	conf->setValue("cf_period_max", getMaxCFPeriod());
	conf->setValue("cf_inclination_flag", getFlagCFInclination());
	conf->setValue("cf_inclination_min", getMinCFInclination());
	conf->setValue("cf_inclination_max", getMaxCFInclination());
	conf->setValue("cf_rcs_flag", getFlagCFRCS());
	conf->setValue("cf_rcs_min", getMinCFRCS());
	conf->setValue("cf_rcs_max", getMaxCFRCS());

	conf->endGroup();
	
	// Update sources...
	saveTleSources(updateUrls);
}

Vec3f Satellites::getInvisibleSatelliteColor()
{
	return Satellite::invisibleSatelliteColor;
}

void Satellites::setInvisibleSatelliteColor(const Vec3f &c)
{
	Satellite::invisibleSatelliteColor = c;
	emit invisibleSatelliteColorChanged(c);
}

Vec3f Satellites::getTransitSatelliteColor()
{
	return Satellite::transitSatelliteColor;
}

void Satellites::setTransitSatelliteColor(const Vec3f &c)
{
	Satellite::transitSatelliteColor = c;
	emit transitSatelliteColorChanged(c);
}

void Satellites::loadCatalog()
{
	setDataMap(loadDataMap());
}

const QString Satellites::readCatalogVersion()
{
	QString jsonVersion("unknown");
	QFile satelliteJsonFile(catalogPath);
	if (!satelliteJsonFile.open(QIODevice::ReadOnly))
	{
		qWarning() << "[Satellites] cannot open " << QDir::toNativeSeparators(catalogPath);
		return jsonVersion;
	}

	QVariantMap map;
	try
	{
		map = StelJsonParser::parse(&satelliteJsonFile).toMap();
		satelliteJsonFile.close();
	}
	catch (std::runtime_error &e)
	{
		qDebug() << "[Satellites] File format is wrong! Error: " << e.what();
		return jsonVersion;
	}

	if (map.contains("version"))
	{
		QString version = map.value("version").toString();
		static const QRegularExpression vRx("(\\d+\\.\\d+\\.\\d+)");
		QRegularExpressionMatch match=vRx.match(version);
		if (match.hasMatch())
			jsonVersion = match.captured(1);
	}
	else if (map.contains("creator"))
	{
		QString creator = map.value("creator").toString();
		static const QRegularExpression vRx(".*(\\d+\\.\\d+\\.\\d+).*");
		QRegularExpressionMatch match=vRx.match(creator);
		if (match.hasMatch())
			jsonVersion = match.captured(1);
	}

	//qDebug() << "[Satellites] catalogue version from file:" << jsonVersion;
	return jsonVersion;
}

bool Satellites::saveDataMap(const QVariantMap& map, QString path)
{
	if (path.isEmpty())
		path = catalogPath;

	QFile jsonFile(path);

	if (jsonFile.exists())
		jsonFile.remove();

	if (!jsonFile.open(QIODevice::WriteOnly))
	{
		qWarning() << "[Satellites] cannot open for writing:" << QDir::toNativeSeparators(path);
		return false;
	}
	else
	{
		//qDebug() << "[Satellites] writing to:" << QDir::toNativeSeparators(path);
		StelJsonParser::write(map, &jsonFile);
		jsonFile.close();
		return true;
	}
}

QVariantMap Satellites::loadDataMap(QString path)
{
	if (path.isEmpty())
		path = catalogPath;

	QVariantMap map;
	QFile jsonFile(path);
	if (!jsonFile.open(QIODevice::ReadOnly))
		qWarning() << "[Satellites] cannot open " << QDir::toNativeSeparators(path);
	else
	{
		try
		{
			map = StelJsonParser::parse(&jsonFile).toMap();
			jsonFile.close();
		}
		catch (std::runtime_error &e)
		{
			qDebug() << "[Satellites] File format is wrong! Error: " << e.what();
			return QVariantMap();
		}
	}
	return map;
}

void Satellites::setDataMap(const QVariantMap& map)
{
	QVariantList defaultHintColorMap;
	defaultHintColorMap << defaultHintColor[0] << defaultHintColor[1] << defaultHintColor[2];

	if (map.contains("hintColor"))
	{
		defaultHintColorMap = map.value("hintColor").toList();
		defaultHintColor.set(defaultHintColorMap.at(0).toFloat(), defaultHintColorMap.at(1).toFloat(), defaultHintColorMap.at(2).toFloat());
	}

	if (satelliteListModel)
		satelliteListModel->beginSatellitesChange();
	
	satellites.clear();
	groups.clear();
	QVariantMap satMap = map.value("satellites").toMap();
	QMap<QString, QVariant>::const_iterator smit=satMap.constBegin();
	while (smit != satMap.constEnd())
	{
		QVariantMap satData = smit.value().toMap();

		if (!satData.contains("hintColor"))
			satData["hintColor"] = defaultHintColorMap;

		if (!satData.contains("orbitColor"))
			satData["orbitColor"] = satData["hintColor"];

		if (!satData.contains("infoColor"))
			satData["infoColor"] = satData["hintColor"];

		QString satID = smit.key();
		int sid = satID.toInt();
		if (sid==0) // the ID contains Alpha-5 propagator
		{
			// Decoding Alpha-5 propagator
			sid = decodeSatIDFromAlpha5(satID).toInt();
			satID = QString("%1").arg(sid);
			// Let's use hook for TLE data with Alpha-5 propagator as for CSV data
			satData["tle1"] = satData["tle1"].toString().replace(2, 5, "00000");
			satData["tle2"] = satData["tle2"].toString().replace(2, 5, "00000");
		}

		if (!satData.contains("stdMag") && qsMagList.contains(sid))
			satData["stdMag"] = qsMagList[sid];

		if (!satData.contains("rcs") && rcsList.contains(sid))
			satData["rcs"] = rcsList[sid];

		SatelliteP sat(new Satellite(satID, satData));
		if (sat->initialized)
		{
			satellites.append(sat);
			groups.unite(sat->groups);			
		}
		smit++;
	}
	std::sort(satellites.begin(), satellites.end());
	
	if (satelliteListModel)
		satelliteListModel->endSatellitesChange();
}

QVariantMap Satellites::createDataMap(void)
{
	QVariantMap map;
	QVariantList defHintCol;
	defHintCol << Satellite::roundToDp(defaultHintColor[0],3)
		   << Satellite::roundToDp(defaultHintColor[1],3)
		   << Satellite::roundToDp(defaultHintColor[2],3);

	map["creator"] = QString("Satellites plugin version %1").arg(SATELLITES_PLUGIN_VERSION);
	map["version"] = QString("%1").arg(SatellitesCatalogVersion);
	map["hintColor"] = defHintCol;
	map["shortName"] = "satellite orbital data";
	QVariantMap sats;
	for (const auto& sat : std::as_const(satellites))
	{
		QVariantMap satMap = sat->getMap();

		if (satMap["orbitColor"] == satMap["hintColor"])
			satMap.remove("orbitColor");

		if (satMap["hintColor"].toList() == defHintCol)
			satMap.remove("hintColor");

		if (satMap["infoColor"].toList() == defHintCol)
			satMap.remove("infoColor");

		if (satMap["stdMag"].toFloat() > 98.f)
			satMap.remove("stdMag");

		if (satMap["rcs"].toFloat() < 0.f)
			satMap.remove("rcs");

		if (satMap["status"].toInt() == Satellite::StatusUnknown)
			satMap.remove("status");

		sats[sat->id] = satMap;		
	}
	map["satellites"] = sats;
	return map;
}

void Satellites::markLastUpdate()
{
	setLastUpdate(QDateTime::currentDateTime());
	QSettings* conf = StelApp::getInstance().getSettings();
	conf->setValue("Satellites/last_update", lastUpdate.first.toString(Qt::ISODate));
}

QSet<QString> Satellites::getGroups() const
{
	return groups;
}

QStringList Satellites::getGroupIdList() const
{
	QStringList groupList(groups.values());
	groupList.sort();
	return groupList;
}

void Satellites::addGroup(const QString& groupId)
{
	if (groupId.isEmpty())
		return;
	groups.insert(groupId);
}

QHash<QString,QString> Satellites::getSatellites(const QString& group, Status vis) const
{
	QHash<QString,QString> result;

	for (const auto& sat : satellites)
	{
		if (sat->initialized)
		{
			if ((group.isEmpty() || sat->groups.contains(group)) && ! result.contains(sat->id))
			{
				if (vis==Both ||
				   (vis==Visible && sat->displayed) ||
				   (vis==NotVisible && !sat->displayed) ||
				   (vis==OrbitError && !sat->orbitValid) ||
				   (vis==NewlyAdded && sat->isNew()))
					result.insert(sat->id, sat->name);
			}
		}
	}
	return result;
}

SatellitesListModel* Satellites::getSatellitesListModel()
{
	if (!satelliteListModel)
		satelliteListModel = new SatellitesListModel(&satellites, this);
	return satelliteListModel;
}

SatelliteP Satellites::getById(const QString& id) const
{
	for (const auto& sat : satellites)
	{
		if (sat->initialized && sat->id == id)
			return sat;
	}
	return SatelliteP();
}

QStringList Satellites::listAllIds() const
{
	QStringList result;
	for (const auto& sat : satellites)
	{
		if (sat->initialized)
			result.append(sat->id);
	}
	return result;
}

bool Satellites::add(const TleData& tleData)
{
	// More validation?
	if (tleData.id.isEmpty() || tleData.name.isEmpty() || tleData.first.isEmpty() || tleData.second.isEmpty())
		return false;

	// Duplicates check
	if (searchByID(tleData.id)!=nullptr)
		return false;

	QVariantList hintColor;
	hintColor << defaultHintColor[0] << defaultHintColor[1] << defaultHintColor[2];
	
	QVariantMap satProperties;
	satProperties.insert("name", tleData.name);
	satProperties.insert("tle1", tleData.first);
	satProperties.insert("tle2", tleData.second);
	satProperties.insert("hintColor", hintColor);	
	satProperties.insert("visible", autoDisplayEnabled);
	satProperties.insert("orbitVisible", false);

	QPair<double, double> stdMagRCS = getStdMagRCS(tleData);
	if (stdMagRCS.first < 99.)
		satProperties.insert("stdMag", stdMagRCS.first);
	if (stdMagRCS.second > 0.)
		satProperties.insert("rcs", stdMagRCS.second);

	if (tleData.status != Satellite::StatusUnknown)
		satProperties.insert("status", tleData.status);

	// Add the description for newly added satellites	
	QString description = getSatelliteDescription(tleData.id.toInt());
	if (!satProperties.contains("description") && !description.isEmpty())
		satProperties.insert("description", description);

	QVariantList groupList =  satProperties.value("groups", QVariantList()).toList();
	if (groupList.isEmpty())
	{
		// Guessing the groups for newly added satellites only
		QStringList satGroups = guessGroups(tleData);
		if (!satGroups.isEmpty())
		{
			satProperties.insert("groups", satGroups);
			for (const auto& str : std::as_const(satGroups))
			{
				if (!getGroupIdList().contains(str))
					addGroup(str);
			}
		}
	}

	const QList<CommLink> comms = getCommunicationData(tleData);
	if (!comms.isEmpty())
	{
		QVariantList communications;
		for (const auto& comm : comms)
		{
			QVariantMap commData;
			commData.insert("frequency", comm.frequency);
			commData.insert("description", comm.description);
			if (!comm.modulation.isEmpty()) // can be empty
				commData.insert("modulation", comm.modulation);

			communications.append(commData);
		}
		satProperties.insert("comms", communications);
	}
	
	SatelliteP sat(new Satellite(tleData.id, satProperties));
	if (sat->initialized)
	{
		qDebug() << "[Satellites] satellite added:" << tleData.id << tleData.name;
		satellites.append(sat);
		sat->setNew();		
		return true;
	}
	return false;
}

QString Satellites::getSatelliteDescription(int satID)
{
	// Format: NORAD (SATCAT) ID, description
	const QMap<int, QString> descriptions = {
		// TRANSLATORS: Satellite description. "Hubble" is a person's name.
		{ 20580, N_("The Hubble Space Telescope") },
		// TRANSLATORS: Satellite description.
		{ 25544, N_("The International Space Station") },
		// TRANSLATORS: Satellite description.
		{ 25867, N_("The Chandra X-ray Observatory") },
		// TRANSLATORS: Satellite description.
		{ 25989, N_("X-ray Multi-Mirror Mission") },
		// TRANSLATORS: Satellite description.
		{ 27370, N_("Reuven Ramaty High Energy Solar Spectroscopic Imager") },
		// TRANSLATORS: Satellite description.
		{ 27540, N_("International Gamma-Ray Astrophysics Laboratory") },
		// TRANSLATORS: Satellite description.
		{ 27843, N_("The Microvariability and Oscillations of Stars telescope") },
		// TRANSLATORS: Satellite description.
		{ 28485, N_("Neil Gehrels Swift Observatory (Swift Gamma-Ray Burst Explorer)") },
		// TRANSLATORS: Satellite description.
		{ 31135, N_("Astro‐Rivelatore Gamma a Immagini Leggero") },
		// TRANSLATORS: Satellite description.
		{ 33053, N_("Fermi Gamma-ray Space Telescope") },
		// TRANSLATORS: Satellite description.
		{ 36119, N_("Wide-field Infrared Survey Explorer") },
		// TRANSLATORS: Satellite description.
		{ 36577, N_("Interplanetary Kite-craft Accelerated by Radiation Of the Sun") },
		// TRANSLATORS: Satellite description.
		{ 37755, N_("The russian space radio telescope RadioAstron") },
		// TRANSLATORS: Satellite description.
		{ 38358, N_("Nuclear Spectroscopic Telescope Array") },
		// TRANSLATORS: Satellite description.
		{ 39089, N_("Near Earth Object Surveillance Satellite") },
		// TRANSLATORS: Satellite description.
		{ 39197, N_("The Interface Region Imaging Spectrograph") },
		// TRANSLATORS: Satellite description.
		{ 39253, N_("The Spectroscopic Planet Observatory for Recognition of Interaction of Atmosphere") },
		// TRANSLATORS: Satellite description.
		{ 41173, N_("The Dark Matter Particle Explorer") },
		// TRANSLATORS: Satellite description.
		{ 42758, N_("Hard X-ray Modulation Telescope") },
		// TRANSLATORS: Satellite description.
		{ 43020, N_("Arcsecond Space Telescope Enabling Research in Astrophysics") },
		// TRANSLATORS: Satellite description.
		{ 43435, N_("Transiting Exoplanet Survey Satellite") },
		// TRANSLATORS: Satellite description.
		{ 44432, N_("Spectrum-X-Gamma") },
		// TRANSLATORS: Satellite description.
		{ 44874, N_("Characterising Exoplanets Satellite") },
		// TRANSLATORS: Satellite description.
		{ 48274, N_("Tiangong space station (Chinese large modular space station)") },
		// TRANSLATORS: Satellite description.
		{ 49954, N_("Imaging X-ray Polarimetry Explorer") },
		// TRANSLATORS: Satellite description. "James Webb" is a person's name.
		{ 50463, N_("James Webb Space Telescope") }
	};
	return descriptions.value(satID, QString());
}

QPair<double, double> Satellites::getStdMagRCS(const TleData& tleData)
{
	QPair<double, double> result;
	double stdMag = 99., RCS = -1.;
	int sid = tleData.id.toInt();
	if (qsMagList.contains(sid))
		stdMag = qsMagList[sid];
	if (rcsList.contains(sid))
		RCS = rcsList[sid];

	// special case: chinese space station / CSS (TIANHE1)
	if (sid==48274 && stdMag > 90.)
		stdMag = 0.87; // see details: http://www.satobs.org/seesat/Aug-2022/0030.html

	// special case: starlink satellites; details: http://satobs.org/seesat/Apr-2020/0174.html
	if (!qsMagList.contains(sid) && !rcsList.contains(sid) && tleData.name.startsWith("STARLINK"))
	{
		RCS = 22.68; // Starlink's solar array is 8.1 x 2.8 metres.
		// Source: Anthony Mallama. Starlink Satellite Brightness -- Characterized From 100,000 Visible Light Magnitudes; https://arxiv.org/abs/2111.09735
		if (tleData.name.contains("VISORSAT", Qt::CaseInsensitive))
			stdMag = 7.21; // stdMag=6.84 previously: https://arxiv.org/abs/2109.07345
		else
			stdMag = 5.89;
	}

	// special case: oneweb satellites
	// Source: Anthony Mallama. OneWeb Satellite Brightness -- Characterized From 80,000 Visible Light Magnitudes; https://arxiv.org/pdf/2203.05513.pdf
	if (!qsMagList.contains(sid) && tleData.name.startsWith("ONEWEB"))
		stdMag = 7.05;

	result.first	= stdMag;
	result.second	= RCS;
	return result;
}

QList<CommLink> Satellites::getCommunicationData(const QString &id)
{
	for (const auto& sat : std::as_const(satellites))
	{
		if (sat->initialized && sat->getID() == id)
			return sat->comms;
	}
	return QList<CommLink>();
}

QList<CommLink> Satellites::getCommunicationData(const TleData& tleData)
{
	QList<CommLink> comms;

	// Communication data for individual satellites
	QVariantMap communications = satComms.value(tleData.id.toInt(), QVariantMap());
	if (!communications.isEmpty())
	{
		for (const auto& comm : communications.value("comms").toList())
		{
			CommLink c;
			QVariantMap commMap = comm.toMap();
			c.frequency = commMap.value("frequency").toDouble();
			c.description = commMap.value("description").toString();
			if (commMap.contains("modulation")) // can be empty
				c.modulation = commMap.value("modulation").toString();
			comms.append(c);
		}
	}

	// Communication data for groups of satellites
	const QMap<QString, QString> startsWith = {
		{ "GPS",		"gps" },
		{ "BEIDOU",	"beidou" },
		{ "IRNSS",	"irnss" },
		{ "ORBCOMM",	"orbcomm" },
		{ "TEVEL",	"tevel" },
		{ "QZS",		"qzss" },
		{ "FORMOSAT",	"formosat" },
		{ "FOSSASAT",	"fossasat"},
		{ "NETSAT",	"netsat" },
		{ "GONETS-M",	"gonets" },
		{ "SOYUZ-MS",	"soyuz-ms" },
		{ "PROGRESS-MS","progress-ms" },
		{ "IRIDIUM",	"iridium" },
		{ "STARLINK",	"starlink" },
		{ "NOAA",	"noaa" },
		{ "METEOR 1",	"meteor-1" },
		{ "METEOR 3",	"meteor-2" },
		{ "METEOR 2",	"meteor-3" },
		{ "METEOR M",	"meteor-m" },
		{ "METEOR-M",	"meteor-m" },
		{ "METOP",	"metop" },
		{ "BEESAT",	"beesat" },
		{ "UMBRA",	"umbra" },
		{ "BLACKJACK",	"blackjack" },
		{ "S-NET",	"s-net" },
		{ "ION SCV",	"ion-scv" },
		{ "ASTROCAST-",	"astrocast" },
		{ "VR3X",	"vr3x" },
		{ "RASSVET",	"rassvet" },
		{ "PICO-1A",	"pico-1a" },
		{ "GLOBALSTAR",	"globalstar" },
		{ "STRATOSAT",	"stratosat" },
		{ "COSMO-SKYMED", "cosmo-skymed" },
		{ "QIANFAN",	"qianfan" },
		{ "HULIANWANG",	"hulianwang" },
		{ "KUIPER",	"kuiper" },
		{ "YAMAL",	"yamal" }
	};

	QStringList groups;
	for (auto& satgr: startsWith.keys())
	{
		if (tleData.name.startsWith(satgr))
			groups << startsWith.value(satgr);
	}

	if (tleData.name.startsWith("COSMOS") && tleData.name.contains("("))
		groups << "glonass";

	if (tleData.name.startsWith("GSAT") && (tleData.name.contains("PRN") || tleData.name.contains("GALILEO")))
		groups << "galileo";

	for (const auto& name : std::as_const(groups))
	{
		communications.clear();
		communications = groupComms.value(name, QVariantMap());
		if (!communications.isEmpty())
		{
			for (const auto& comm : communications.value("comms").toList())
			{
				CommLink c;
				QVariantMap commMap = comm.toMap();
				c.frequency = commMap.value("frequency").toDouble();
				c.description = commMap.value("description").toString();
				if (commMap.contains("modulation")) // can be empty
					c.modulation = commMap.value("modulation").toString();
				comms.append(c);
			}
		}
	}

	return comms;
}

QStringList Satellites::guessGroups(const TleData& tleData)
{
	QStringList satGroups;
	// Special case: ISS
	if (tleData.id == "25544" || tleData.id == "49044")
	{
		satGroups.append("stations");
		satGroups.append("scientific");
		satGroups.append("amateur");
		satGroups.append("visual");
		satGroups.append("tdrss");
	}

	// Guessing the groups from the names of satellites
	if (tleData.name.startsWith("STARLINK"))
	{
		satGroups.append("starlink");
		satGroups.append("communications");
	}
	if (tleData.name.startsWith("IRIDIUM"))
	{
		QStringList d = tleData.name.split(" ");
		if (d.at(1).toInt()>=100)
			satGroups.append("iridium-NEXT");
		else
			satGroups.append("iridium");
		satGroups.append("communications");
	}
	if (tleData.name.startsWith("FLOCK") || tleData.name.startsWith("SKYSAT"))
		satGroups.append("earth resources");
	if (tleData.name.startsWith("ONEWEB"))
	{
		satGroups.append("oneweb");
		satGroups.append("communications");
	}
	if (tleData.name.startsWith("LEMUR"))
	{
		satGroups.append("spire");
		satGroups.append("earth resources");
	}
	if (tleData.name.startsWith("GPS"))
	{
		satGroups.append("gps");
		satGroups.append("gnss");
		satGroups.append("navigation");
	}
	if (tleData.name.startsWith("IRNSS"))
	{
		satGroups.append("irnss");
		satGroups.append("navigation");
	}
	if (tleData.name.startsWith("QZS"))
	{
		satGroups.append("qzss");
	}
	if (tleData.name.startsWith("TDRS"))
	{
		satGroups.append("tdrss");
		satGroups.append("communications");
		satGroups.append("geostationary");
	}
	if (tleData.name.startsWith("BEIDOU"))
	{
		satGroups.append("beidou");
		satGroups.append("gnss");
		satGroups.append("navigation");
	}
	if (tleData.name.startsWith("COSMOS"))
	{
		satGroups.append("cosmos");
		if (tleData.name.contains("("))
		{
			satGroups.append("glonass");
			satGroups.append("gnss");
			satGroups.append("navigation");
		}
	}
	if (tleData.name.startsWith("GSAT") && (tleData.name.contains("PRN") || tleData.name.contains("GALILEO")))
	{
		satGroups.append("galileo");
		satGroups.append("gnss");
		satGroups.append("navigation");
	}
	if (tleData.name.startsWith("GONETS-M") || tleData.name.startsWith("INTELSAT") || tleData.name.startsWith("GLOBALSTAR") || tleData.name.startsWith("ORBCOMM") || tleData.name.startsWith("GORIZONT") || tleData.name.startsWith("RADUGA") || tleData.name.startsWith("MOLNIYA") || tleData.name.startsWith("DIRECTV") || tleData.name.startsWith("CHINASAT") || tleData.name.startsWith("YAMAL"))
	{
		QString satName = tleData.name.split(" ").at(0).toLower();
		if (satName.contains("-"))
			satName = satName.split("-").at(0);
		satGroups.append(satName);
		satGroups.append("communications");
		if (satName.startsWith("INTELSAT") || satName.startsWith("RADUGA") || satName.startsWith("GORIZONT") || satName.startsWith("DIRECTV") || satName.startsWith("CHINASAT") || satName.startsWith("YAMAL"))
			satGroups.append("geostationary");
		if (satName.startsWith("INTELSAT") || satName.startsWith("DIRECTV") || satName.startsWith("YAMAL"))
			satGroups.append("tv");
	}
	if (tleData.name.contains(" DEB"))
		satGroups.append("debris");
	if (tleData.name.startsWith("SOYUZ-MS"))
		satGroups.append("crewed");
	if (tleData.name.startsWith("PROGRESS-MS") || tleData.name.startsWith("CYGNUS NG"))
		satGroups.append("resupply");
	if (tleData.name.startsWith("QIANFAN"))
	{
		satGroups.append("qianfan");
		satGroups.append("communications");
		satGroups.append("scientific");
	}
	if (tleData.name.startsWith("HULIANWANG"))
	{
		satGroups.append("hulianwang");
		satGroups.append("communications");
	}
	if (tleData.name.startsWith("KUIPER"))
	{
		satGroups.append("kuiper");
		satGroups.append("communications");
	}

	// Guessing the groups from CelesTrak's groups (a "supergroups")
	if (tleData.sourceURL.contains("celestrak.org", Qt::CaseInsensitive))
	{
		// add groups, based on CelesTrak's groups
		QString groupName;
		if (tleData.sourceURL.contains(".txt", Qt::CaseInsensitive))
			groupName = QUrl(tleData.sourceURL).fileName().toLower().replace(".txt", "");
		else
		{
			// New format of source: https://celestrak.org/NORAD/documentation/gp-data-formats.php
			groupName = QUrl(tleData.sourceURL).query().toLower().split("&").filter("group=").join("").replace("group=", "");
		}
		groupName.remove("gp.php");
		if (!satGroups.contains(groupName) && !groupName.isEmpty())
			satGroups.append(groupName);

		// add "supergroups", based on CelesTrak's groups
		QStringList superGroup = satSuperGroupsMap.values(groupName);
		if (!superGroup.isEmpty())
		{
			for (int i=0; i<superGroup.size(); i++)
			{
				QString groupId = superGroup.at(i).toLocal8Bit().constData();
				if (!satGroups.contains(groupId))
					satGroups.append(groupId);
			}
		}
	}

	return satGroups;
}

void Satellites::add(const TleDataList& newSatellites)
{
	if (satelliteListModel)
		satelliteListModel->beginSatellitesChange();
	
	int numAdded = 0;
	for (const auto& tleSet : newSatellites)
	{
		if (add(tleSet))
		{
			numAdded++;
		}
	}
	if (numAdded > 0)
		std::sort(satellites.begin(), satellites.end());
	
	if (satelliteListModel)
		satelliteListModel->endSatellitesChange();
	
	qDebug() << "[Satellites] "
		 << newSatellites.count() << "satellites proposed for addition, "
		 << numAdded << " added, "
		 << satellites.count() << " total after the operation.";
}

void Satellites::remove(const QStringList& idList)
{
	if (satelliteListModel)
		satelliteListModel->beginSatellitesChange();
	
	removeWithoutModelReset(idList);

	if (satelliteListModel)
		satelliteListModel->endSatellitesChange();
}

int Satellites::removeWithoutModelReset(const QStringList& idList)
{
	StelObjectMgr* objMgr = GETSTELMODULE(StelObjectMgr);
	int numRemoved = 0;
	for (int i = 0; i < satellites.size(); i++)
	{
		const SatelliteP& sat = satellites.at(i);
		if (idList.contains(sat->id))
		{
			QList<StelObjectP> selected = objMgr->getSelectedObject("Satellite");
			if (selected.contains(sat.staticCast<StelObject>()))
				objMgr->unSelect();
			
			qDebug() << "Satellite removed:" << sat->id << sat->name;
			satellites.removeAt(i);
			i--; //Compensate for the change in the array's indexing
			numRemoved++;
		}
	}
	// As the satellite list is kept sorted, no need for re-sorting.

	qDebug() << "[Satellites] "
		 << idList.count() << "satellites proposed for removal, "
		 << numRemoved << " removed, "
		 << satellites.count() << " remain.";
	return numRemoved;
}

int Satellites::getSecondsToUpdate(void)
{
	QDateTime nextUpdate = lastUpdate.first.addSecs(updateFrequencyHours * 3600);
	return QDateTime::currentDateTime().secsTo(nextUpdate);
}

void Satellites::setTleSources(const QStringList &tleSources)
{
	updateUrls = tleSources;
	saveTleSources(updateUrls);
}

void Satellites::saveTleSources(const QStringList& urls)
{
	QSettings* conf = StelApp::getInstance().getSettings();
	conf->beginGroup("Satellites");

	// clear old source list
	conf->remove("tle_sources");

	int index = 0;
	conf->beginWriteArray("tle_sources");
	for (auto url : urls)
	{
		conf->setArrayIndex(index++);
		if (url.startsWith("1,"))
		{
			conf->setValue("add_new", true);
			url.remove(0, 2);
		}
		else if (url.startsWith("0,"))
			url.remove(0, 2);
		conf->setValue("url", url);
	}
	conf->endArray();

	conf->endGroup();
}

bool Satellites::getFlagLabelsVisible()
{
	return Satellite::showLabels;
}

void Satellites::setUpdatesEnabled(bool enabled)
{
	if (enabled != updatesEnabled)
	{
		updatesEnabled = enabled;
		emit settingsChanged();
		emit updatesEnabledChanged(enabled);
	}
}

void Satellites::setAutoAddEnabled(bool enabled)
{
	if (autoAddEnabled != enabled)
	{
		autoAddEnabled = enabled;
		emit autoAddEnabledChanged(enabled);
		emit settingsChanged();
	}
}

void Satellites::setAutoRemoveEnabled(bool enabled)
{
	if (autoRemoveEnabled != enabled)
	{
		autoRemoveEnabled = enabled;
		emit autoRemoveEnabledChanged(enabled);
		emit settingsChanged();
	}
}

void Satellites::setAutoDisplayEnabled(bool enabled)
{
	if (autoDisplayEnabled != enabled)
	{
		autoDisplayEnabled = enabled;
		emit autoDisplayEnabledChanged(enabled);
		emit settingsChanged();
	}
}

bool Satellites::getFlagIconicMode()
{
	return Satellite::iconicModeFlag;
}

void Satellites::setFlagIconicMode(bool b)
{
	if (Satellite::iconicModeFlag != b)
	{
		Satellite::iconicModeFlag = b;
		emit settingsChanged();
		emit flagIconicModeChanged(b);
	}
}

bool Satellites::getFlagHideInvisible()
{
	return Satellite::hideInvisibleSatellitesFlag;
}

void Satellites::setFlagHideInvisible(bool b)
{
	if (Satellite::hideInvisibleSatellitesFlag != b)
	{
		Satellite::hideInvisibleSatellitesFlag = b;
		emit settingsChanged();
		emit flagHideInvisibleChanged(b);
	}
}

bool Satellites::getFlagColoredInvisible()
{
	return Satellite::coloredInvisibleSatellitesFlag;
}

void Satellites::setFlagColoredInvisible(bool b)
{
	if (Satellite::coloredInvisibleSatellitesFlag != b)
	{
		Satellite::coloredInvisibleSatellitesFlag = b;
		emit settingsChanged();
		emit flagColoredInvisibleChanged(b);
	}
}

void Satellites::setFlagHintsVisible(bool b)
{
	if (hintFader != b)
	{
		hintFader = b;
		emit settingsChanged(); // GZ IS THIS REQUIRED/USEFUL??
		emit flagHintsVisibleChanged(b);
		emit StelApp::getInstance().getCore()->updateSearchLists();
	}
}

void Satellites::setFlagLabelsVisible(bool b)
{
	if (Satellite::showLabels != b)
	{
		Satellite::showLabels = b;
		emit settingsChanged(); // GZ IS THIS REQUIRED/USEFUL??
		emit flagLabelsVisibleChanged(b);
	}
}

void Satellites::setFlagUmbraVisible(bool b)
{
	if (flagUmbraVisible != b)
	{
		flagUmbraVisible = b;
		emit settingsChanged(); // GZ IS THIS REQUIRED/USEFUL??
		emit flagUmbraVisibleChanged(b);
	}
}

void Satellites::setFlagUmbraAtFixedAltitude(bool b)
{
	if (flagUmbraAtFixedAltitude != b)
	{
		flagUmbraAtFixedAltitude = b;
		emit settingsChanged(); // GZ IS THIS REQUIRED/USEFUL??
		emit flagUmbraAtFixedAltitudeChanged(b);
	}
}

void Satellites::setUmbraColor(const Vec3f &c)
{
	umbraColor = c;
	emit umbraColorChanged(c);
}

void Satellites::setUmbraAltitude(double d)
{
	fixedUmbraAltitude = d;
	emit umbraAltitudeChanged(d);
}

void Satellites::setFlagPenumbraVisible(bool b)
{
	if (flagPenumbraVisible != b)
	{
		flagPenumbraVisible = b;
		emit settingsChanged(); // GZ IS THIS REQUIRED/USEFUL??
		emit flagPenumbraVisibleChanged(b);
	}
}

void Satellites::setPenumbraColor(const Vec3f &c)
{
	penumbraColor = c;
	emit penumbraColorChanged(c);
}

void Satellites::setFlagCFKnownStdMagnitude(bool b)
{
	if (Satellite::flagCFKnownStdMagnitude != b)
	{
		Satellite::flagCFKnownStdMagnitude = b;
		emit customFilterChanged();
		emit flagCFKnownStdMagnitudeChanged(b);
	}
}

void Satellites::setFlagCFApogee(bool b)
{
	if (Satellite::flagCFApogee != b)
	{
		Satellite::flagCFApogee = b;
		emit customFilterChanged();
		emit flagCFApogeeChanged(b);
	}
}

void Satellites::setMinCFApogee(double v)
{
	Satellite::minCFApogee = v;
	emit customFilterChanged();
	emit minCFApogeeChanged(v);
}

void Satellites::setMaxCFApogee(double v)
{
	Satellite::maxCFApogee = v;
	emit customFilterChanged();
	emit maxCFApogeeChanged(v);
}

void Satellites::setFlagCFPerigee(bool b)
{
	if (Satellite::flagCFPerigee != b)
	{
		Satellite::flagCFPerigee = b;
		emit customFilterChanged();
		emit flagCFPerigeeChanged(b);
	}
}

void Satellites::setMinCFPerigee(double v)
{
	Satellite::minCFPerigee = v;
	emit customFilterChanged();
	emit minCFPerigeeChanged(v);
}

void Satellites::setMaxCFPerigee(double v)
{
	Satellite::maxCFPerigee = v;
	emit customFilterChanged();
	emit maxCFPerigeeChanged(v);
}

void Satellites::setFlagVFAltitude(bool b)
{
	if (Satellite::flagVFAltitude != b)
	{
		Satellite::flagVFAltitude = b;
		emit flagVFAltitudeChanged(b);
	}
}

void Satellites::setMinVFAltitude(double v)
{
	Satellite::minVFAltitude = v;
	emit minVFAltitudeChanged(v);
}

void Satellites::setMaxVFAltitude(double v)
{
	Satellite::maxVFAltitude = v;
	emit maxVFAltitudeChanged(v);
}

void Satellites::setFlagVFMagnitude(bool b)
{
	if (Satellite::flagVFMagnitude != b)
	{
		Satellite::flagVFMagnitude = b;
		emit flagVFMagnitudeChanged(b);
	}
}

void Satellites::setMinVFMagnitude(double v)
{
	Satellite::minVFMagnitude = v;
	emit minVFMagnitudeChanged(v);
}

void Satellites::setMaxVFMagnitude(double v)
{
	Satellite::maxVFMagnitude = v;
	emit maxVFMagnitudeChanged(v);
}

void Satellites::setFlagCFEccentricity(bool b)
{
	if (Satellite::flagCFEccentricity != b)
	{
		Satellite::flagCFEccentricity = b;
		emit customFilterChanged();
		emit flagCFEccentricityChanged(b);
	}
}

void Satellites::setMinCFEccentricity(double v)
{
	Satellite::minCFEccentricity = v;
	emit customFilterChanged();
	emit minCFEccentricityChanged(v);
}

void Satellites::setMaxCFEccentricity(double v)
{
	Satellite::maxCFEccentricity = v;
	emit customFilterChanged();
	emit maxCFEccentricityChanged(v);
}

void Satellites::setFlagCFPeriod(bool b)
{
	if (Satellite::flagCFPeriod != b)
	{
		Satellite::flagCFPeriod = b;
		emit customFilterChanged();
		emit flagCFPeriodChanged(b);
	}
}

void Satellites::setMinCFPeriod(double v)
{
	Satellite::minCFPeriod = v;
	emit customFilterChanged();
	emit minCFPeriodChanged(v);
}

void Satellites::setMaxCFPeriod(double v)
{
	Satellite::maxCFPeriod = v;
	emit customFilterChanged();
	emit maxCFPeriodChanged(v);
}

void Satellites::setFlagCFInclination(bool b)
{
	if (Satellite::flagCFInclination != b)
	{
		Satellite::flagCFInclination = b;
		emit customFilterChanged();
		emit flagCFInclinationChanged(b);
	}
}

void Satellites::setMinCFInclination(double v)
{
	Satellite::minCFInclination = v;
	emit customFilterChanged();
	emit minCFInclinationChanged(v);
}

void Satellites::setMaxCFInclination(double v)
{
	Satellite::maxCFInclination = v;
	emit customFilterChanged();
	emit maxCFInclinationChanged(v);
}

void Satellites::setFlagCFRCS(bool b)
{
	if (Satellite::flagCFRCS != b)
	{
		Satellite::flagCFRCS = b;
		emit customFilterChanged();
		emit flagCFRCSChanged(b);
	}
}

void Satellites::setMinCFRCS(double v)
{
	Satellite::minCFRCS = v;
	emit customFilterChanged();
	emit minCFRCSChanged(v);
}

void Satellites::setMaxCFRCS(double v)
{
	Satellite::maxCFRCS = v;
	emit customFilterChanged();
	emit maxCFRCSChanged(v);
}

void Satellites::setLabelFontSize(int size)
{
	if (labelFontSize != size)
	{
		labelFontSize = size;
		emit labelFontSizeChanged(size);
		emit settingsChanged();
	}
}

void Satellites::setOrbitLineSegments(int s)
{
	if (s != Satellite::orbitLineSegments)
	{
		Satellite::orbitLineSegments=s;
		emit orbitLineSegmentsChanged(s);
		recalculateOrbitLines();
	}
}

void Satellites::setOrbitLineFadeSegments(int s)
{
	if (s != Satellite::orbitLineFadeSegments)
	{
		Satellite::orbitLineFadeSegments=s;
		emit orbitLineFadeSegmentsChanged(s);
		recalculateOrbitLines();
	}
}

void Satellites::setOrbitLineThickness(int s)
{
	if (s != Satellite::orbitLineThickness)
	{
		Satellite::orbitLineThickness=s;
		emit orbitLineThicknessChanged(s);
		recalculateOrbitLines();
	}
}

void Satellites::setOrbitLineSegmentDuration(int s)
{
	if (s != Satellite::orbitLineSegmentDuration)
	{
		Satellite::orbitLineSegmentDuration=s;
		emit orbitLineSegmentDurationChanged(s);
		recalculateOrbitLines();
	}
}

void Satellites::setTleEpochAgeDays(int age)
{
	if (age != Satellite::tleEpochAge)
	{
		Satellite::tleEpochAge=age;
		emit tleEpochAgeDaysChanged(age);
	}
}

void Satellites::setUpdateFrequencyHours(int hours)
{
	hours = qMax(2, hours); // Since 2026, Celestrak requires 2-hour minimum!

	if (updateFrequencyHours != hours)
	{
		updateFrequencyHours = hours;
		emit updateFrequencyHoursChanged(hours);
		emit settingsChanged();
	}
}

void Satellites::checkForUpdate(void)
{
	if (updatesEnabled && (updateState != Updating)
	    && (lastUpdate.first.addSecs(updateFrequencyHours * 3600) <= QDateTime::currentDateTime()))
	{
		updateFromOnlineSources();
	}
}

void Satellites::disableHttp2ForCelestrak(QNetworkRequest& request)
{
	const QString host = request.url().host();
	if (host != QLatin1String("celestrak.org") && host != QLatin1String("www.celestrak.org") &&
	    host != QLatin1String("celestrak.com") && host != QLatin1String("www.celestrak.com"))
		return;

	qDebug() << "[Satellites] Disabling the use of HTTP/2 for Celestrak";
	// Use Qt's HTTP/1.1 queue to limit concurrent CelesTrak downloads
	// and prevent "the stream is no longer needed" errors.
#if QT_VERSION < QT_VERSION_CHECK(5, 15, 0)
	request.setAttribute(QNetworkRequest::HTTP2AllowedAttribute, false);
#else
	request.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);
#endif
}

void Satellites::updateFromOnlineSources()
{
	// never update TLE's for any date before Oct 4, 1957, 19:28:34GMT ;-)
	if (StelApp::getInstance().getCore()->getJD()<2436116.3115)
		return;

	if (updateState==Satellites::Updating)
	{
		qWarning() << "[Satellites] Internet update already in progress!";
		return;
	}
	else
	{
		qDebug() << "[Satellites] starting Internet update...";
	}

	// Setting lastUpdate should be done only when the update is finished. -BM

	// TODO: Perhaps tie the emptiness of updateUrls to updatesEnabled... --BM
	if (updateUrls.isEmpty())
	{
		qWarning() << "[Satellites] update failed."
		           << "No update sources are defined!";
		
		// Prevent from re-entering this method on the next check:
		markLastUpdate();
		// TODO: Do something saner, such as disabling internet updates,
		// or stopping the timer. --BM
		emit updateStateChanged(OtherError);
		emit tleUpdateComplete(0, satellites.count(), 0, 0, 0);
		return;
	}

	updateState = Satellites::Updating;
	emit updateStateChanged(updateState);
	updateSources.clear();
	numberDownloadsComplete = 0;

	if (progressBar==nullptr)
		progressBar = StelApp::getInstance().addProgressBar();

	progressBar->setValue(0);
	progressBar->setRange(0, updateUrls.size());
	// TRANSLATORS: The full phrase is 'Loading TLE %VALUE%/%MAX%' in progress bar
	progressBar->setFormat(QString("%1 %v/%m").arg(q_("Loading TLE")));

	QNetworkRequest baseRequest;
	baseRequest.setRawHeader("User-Agent", StelUtils::getUserAgentString().toUtf8());
	#if (QT_VERSION<QT_VERSION_CHECK(6,0,0))
	baseRequest.setAttribute(QNetworkRequest::RedirectPolicyAttribute, true);
	#endif

	for (auto url : std::as_const(updateUrls))
	{
		TleSource source;
		source.file = nullptr;
		source.addNew = false;
		if (url.startsWith("1,"))
		{
			// Also prevents inconsistent behaviour if the user toggles the flag
			// while an update is in progress.
			source.addNew = autoAddEnabled;
			url.remove(0, 2);
		}
		else if (url.startsWith("0,"))
			url.remove(0, 2);
		
		source.url.setUrl(url);
		if (source.url.isValid())
		{
			updateSources.append(source);
			QNetworkRequest request(baseRequest);
			request.setUrl(source.url);
			disableHttp2ForCelestrak(request);
			downloadMgr->get(request);
		}
	}
}

void Satellites::saveDownloadedUpdate(QNetworkReply* reply)
{
	// check the download worked, and save the data to file if this is the case.
	if (reply->error() == QNetworkReply::NoError && reply->bytesAvailable()>0)
	{
		// download completed successfully.
		QString name = QString("tle%1.txt").arg(numberDownloadsComplete);
		QString path = dataDir.absoluteFilePath(name);
		// QFile as a child object to the plugin to ease memory management
		QFile* tmpFile = new QFile(path, this);
		if (tmpFile->exists())
			tmpFile->remove();

		if (tmpFile->open(QIODevice::WriteOnly | QIODevice::Text))
		{
			QByteArray fd = reply->readAll();
			//qInfo() << "[Satellites] Processing an URL:" << reply->url().toString();
			if (reply->url().toString().contains(".zip", Qt::CaseInsensitive))
				fd = unzipData(fd);
			tmpFile->write(fd);
			tmpFile->close();
			
			// The reply URL can be different from the requested one...
			QUrl url = reply->request().url();
			for (int i = 0; i < updateSources.count(); i++)
			{
				if (updateSources[i].url == url)
				{
					updateSources[i].file = tmpFile;
					tmpFile = nullptr;
					break;
				}
			}
			if (tmpFile) // Something strange just happened...
			{
				// Sorry Bogdan. If something strange/unexpected happened, you cannot just silently delete. Fix whatever was strange. For now, show at least a warning.
				qWarning() << "[Satellites] Cannot insert newly fetched file to updateSources. Ignoring this file:" << tmpFile->fileName();
				Q_ASSERT(0); // Can we even ever get here? Stop here to allow inspection of that file.
				delete tmpFile; // ...so we have to clean.
			}
		}
		else
		{
			qWarning() << "[Satellites] cannot save update file:"
			           << tmpFile->error()
			           << tmpFile->errorString();
		}
	}
	else
	{
		const auto httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute);
		const auto httpStatusStr = httpStatus.isValid() ? QString("; HTTP status: %1").arg(httpStatus.toInt()) : "";
		qWarning().nospace() << "[Satellites] FAILED to download " << reply->url().toString(QUrl::RemoveUserInfo)
		                     << ". Error " << reply->error() << ": " << reply->errorString()
		                     << qUtf8Printable(httpStatusStr);
		weHadAnErrorDuringLastUpdate=true;
		handleErrorReply(reply);
		emit updateStateChanged(DownloadError);
	}

	numberDownloadsComplete++;
	if (progressBar)
		progressBar->setValue(numberDownloadsComplete);

	// Check if all files have been downloaded.
	// TODO: It's better to keep track of the network requests themselves. --BM
	if (numberDownloadsComplete < updateSources.size())
		return;

	if (progressBar)
	{
		StelApp::getInstance().removeProgressBar(progressBar);
		progressBar = nullptr;
	}

	// All files have been downloaded, finish the update
	TleDataHash newData;
	for (const auto& source : std::as_const(updateSources))
	{
		QFile* file = source.file;
		if (!file)
		{
			weHadAnErrorDuringLastUpdate = true;
			continue;
		}
		if (!file->open(QFile::ReadOnly | QFile::Text) ||
		    !parseDataFile(*file, newData, source.addNew, source.url.toString(QUrl::None)))
		{
			weHadAnErrorDuringLastUpdate = true;
			qWarning() << "[Satellites] No usable orbital elements from" << source.url.toString(QUrl::RemoveUserInfo);
		}
		delete file;
	}
	updateSources.clear();
	if (!newData.isEmpty())
		updateSatellites(newData);
	else
		emit updateStateChanged(OtherError);
	// and re-arm the Celestrak warning panel
	showDownloadErrorWarningBox=true;
}

// This is called from saveDownloadedUpdate() when a reply contains an error.
// 2026: Celestrak is very picky and bans users who update too often. We must show their errors.
// See https://celestrak.org/NORAD/documentation/gp-data-formats.php#update
// When this is called, a qWarning including network error has already been written to logfile.
void Satellites::handleErrorReply(QNetworkReply* reply)
{
	// Some sites, esp. Celestrak, have documented HTTP return codes to signal problems.
	// 301/Moved Permanently
	// 401/Access Denied
	// 403/Service Unavailable
	// 404/Not Found
	// 500/Internal server error
	const int httpCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
	if (httpCode < 300)
	{
		// Must be a network error, rather than a server status code. Don't throw a message box into user's face.
		return;
	}
	const QString urlStr = reply->url().toDisplayString();
	const bool isCelestrak = urlStr.startsWith("https://celestrak.org/NORAD/elements/gp.php", Qt::CaseInsensitive);
	QString message = QString(q_("Failed to download satellite orbital elements from this source:") +
			"\n" + reply->url().toString(QUrl::RemoveUserInfo) + "\n\n" +
			q_("Error:") + " " + reply->errorString() + "\n\n" +
			q_("You may have to fix a bad URL (e.g. 'reset to defaults')."));
	if (QList<int>({301, 401, 403, 404, 500}).contains(httpCode) && isCelestrak)
	{
		message.append(" " + q_("This warning is from Celestrak: you MUST wait 2 hours before retrying, else you may be banned from Celestrak!") +
			                 " " + q_("See logfile for more details."));

		qWarning() << "[Satellites] download problem. Please see https://celestrak.org/NORAD/documentation/gp-data-formats.php";
	}
	if (showDownloadErrorWarningBox)
	{
		// deactivate this panel for this update cycle.
		showDownloadErrorWarningBox=false;
		QMessageBox::warning(&StelMainView::getInstance(), q_("Please read carefully!"), message, QMessageBox::Ok);
	}
}

void Satellites::updateObserverLocation(const StelLocation &loc)
{
	Q_UNUSED(loc)
	recalculateOrbitLines();
}

void Satellites::setFlagOrbitLines(bool b)
{
	Satellite::orbitLinesFlag = b;
}

bool Satellites::getFlagOrbitLines()
{
	return Satellite::orbitLinesFlag;
}

void Satellites::recalculateOrbitLines(void)
{
	for (const auto& sat : std::as_const(satellites))
	{
		if (sat->initialized && sat->displayed && sat->orbitDisplayed)
			sat->recalculateOrbitLines();
	}
}

void Satellites::displayMessage(const QString& message, const QString &hexColor)
{
	messageIDs << GETSTELMODULE(LabelMgr)->labelScreen(message, 30, 30 + (20*messageIDs.count()), true, 16, hexColor, false, 9000);
}


void Satellites::saveCatalog(const QString &path)
{
	saveDataMap(createDataMap(), path);
}

void Satellites::updateFromFiles(const QStringList &paths, bool deleteFiles)
{
	// Container for the new data.
	TleDataHash newTleSets;
	for (const auto& tleFilePath : paths)
	{
		QFile tleFile(tleFilePath);
		if (tleFile.open(QIODevice::ReadOnly|QIODevice::Text))
		{
			parseDataFile(tleFile, newTleSets, autoAddEnabled);
			tleFile.close();

			if (deleteFiles)
				tleFile.remove();
		}
	}
	weHadAnErrorDuringLastUpdate=false; // reset, assuming a case when an online update has failed, and user calls update from local files instead.
	updateSatellites(newTleSets);
}

void Satellites::updateSatellites(TleDataHash& newTleSets)
{
	// Save the update time.
	// One of the reasons it's here is that lastUpdate is used below.
	markLastUpdate();
	
	if (newTleSets.isEmpty())
	{
		qWarning() << "[Satellites] update files contain no TLE sets!";
		updateState = OtherError;
		emit updateStateChanged(updateState);
		return;
	}
	
	if (satelliteListModel)
		satelliteListModel->beginSatellitesChange();
	
	// Right, we should now have a map of all the elements we downloaded.  For each satellite
	// which this module is managing, see if it exists with an updated element, and update it if so...
	int sourceCount = newTleSets.count(); // newTleSets is modified below
	int updatedCount = 0;
	int totalCount = 0;
	int addedCount = 0;
	int missingCount = 0;
	const bool canAutoRemove = autoRemoveEnabled && !weHadAnErrorDuringLastUpdate;
	QStringList toBeRemoved;
	for (const auto& sat : std::as_const(satellites))
	{
		totalCount++;
		
		// Satellites marked as "user-defined" are protected from updates and
		// removal.
		if (sat->userDefined)
		{
			qDebug() << "Satellite ignored (user-protected):"
			         << sat->id << sat->name;
			continue;
		}
		
		QString id = sat->id;
		const auto tle = newTleSets.constFind(id);
		const bool missing = tle == newTleSets.cend();
		if (!missing)
		{
			TleData newTle = tle.value();
			newTleSets.erase(tle);
			if (newTle.name.isEmpty())
				newTle.name = sat->name;

			if (sat->tleElements.first != newTle.first ||
			    sat->tleElements.second != newTle.second ||
			    sat->name != newTle.name)
			{
				// We have updated TLE elements for this satellite
				sat->setNewTleElements(newTle.first, newTle.second);
				
				// Update the name if it has been changed in the source list
				sat->name = newTle.name;

				// Update operational status
				sat->status = newTle.status;

				// we reset this to "now" when we started the update.
				sat->lastUpdated = lastUpdate.first;

				QPair<double, double> stdMagRCS = getStdMagRCS(newTle);
				if (stdMagRCS.first < 99.)
					sat->stdMag = stdMagRCS.first;
				if (stdMagRCS.second > 0.)
					sat->RCS = stdMagRCS.second;

				QList<CommLink> comms = getCommunicationData(newTle);
				if (!comms.isEmpty())
					sat->comms = comms;

				updatedCount++;
			}

			if (sat->status==Satellite::StatusNonoperational && !sat->groups.contains("non-operational"))
				sat->groups.insert("non-operational");
			if (sat->status!=Satellite::StatusNonoperational && sat->groups.contains("non-operational"))
				sat->groups.remove("non-operational");
		}
		else
		{
			missingCount++;
			if (!canAutoRemove)
				qWarning() << "[Satellites]" << sat->id << sat->name
				           << "is missing in the update lists.";
		}

		if (canAutoRemove && (missing || !sat->orbitValid))
		{
			toBeRemoved.append(id);
			if (!sat->orbitValid)
				qInfo() << "[Satellites]" << sat->id << sat->name
				        << "has invalid orbit and will be removed.";
		}
	}
	
	// Only those not in the loaded collection have remained
	// (autoAddEnabled is not checked, because it's already in the flags)
	for (const auto& tleData : newTleSets)
	{
		if (tleData.addThis)
		{
			// Add the satellite...
			if (add(tleData))
				addedCount++;
		}
	}
	if (addedCount)
		std::sort(satellites.begin(), satellites.end());
	
	int removedCount = 0;
	if (!toBeRemoved.isEmpty())
	{
		qWarning() << "[Satellites] purging objects that were not updated...";
		removedCount = removeWithoutModelReset(toBeRemoved);
	}
	
	if (updatedCount > 0 || addedCount > 0 || removedCount > 0)
	{
		saveDataMap(createDataMap());
		updateState = CompleteUpdates;
	}
	else
		updateState = CompleteNoUpdates;
	
	if (satelliteListModel)
		satelliteListModel->endSatellitesChange();

	qDebug() << "[Satellites] update finished."
	         << updatedCount << "/" << totalCount << "updated,"
	         << addedCount << "added,"
	         << missingCount << "missing,"
	         << removedCount << "removed."
	         << sourceCount << "source entries parsed.";

	emit updateStateChanged(updateState);
	emit tleUpdateComplete(updatedCount, totalCount, addedCount, missingCount, removedCount);
	weHadAnErrorDuringLastUpdate=false; // reset for next update cycle
}


bool Satellites::parseDataFile(QFile& openFile, TleDataHash& tleList, bool addFlagValue, const QString &tleURL)
{
	const QString line = openFile.readLine();
	if (line.contains("invalid query", Qt::CaseInsensitive) || line.contains("error", Qt::CaseInsensitive))
	{
		qWarning() << "[Satellites] Skipping parsing file" << openFile.fileName() << "due to error:" << line;
		return false;
	}

	const auto firstLineEntries = line.trimmed().split(QLatin1Char(','));
	if (firstLineEntries.contains(L1S("ARG_OF_PERICENTER")) &&
	    firstLineEntries.contains(L1S("MEAN_MOTION_DDOT")))
	{
		// Two rather long names from the CSV header are present,
		// we must be handling a CSV file rather than TLE.
		return parseCsvFile(openFile, firstLineEntries, tleList, addFlagValue, tleURL);
	}
	// If rewinding fails, the remaining lines may still contain
	// complete TLE sets, so don't check its return value.
	openFile.seek(0);
	return parseTleFile(openFile, tleList, addFlagValue, tleURL);
}

bool Satellites::parseTleFile(QFile& openFile, TleDataHash& tleList, bool addFlagValue, const QString &tleURL)
{
	if (!openFile.isOpen() || !openFile.isReadable())
		return false;
	
	// Code mostly re-used from updateFromFiles()
	int lineNumber = 0;
	TleData lastData;
	bool parsedElements = false;

	// Celestrak's "status code" list
	const QMap<QString, Satellite::OptStatus> satOpStatusMap = {
		{ "+", Satellite::StatusOperational },
		{ "-", Satellite::StatusNonoperational },
		{ "P", Satellite::StatusPartiallyOperational },
		{ "B", Satellite::StatusStandby },
		{ "S", Satellite::StatusSpare },
		{ "X", Satellite::StatusExtendedMission },
		{ "D", Satellite::StatusDecayed },
		{ "?", Satellite::StatusUnknown }
	};
	
	while (!openFile.atEnd())
	{
		QString line = QString(openFile.readLine()).trimmed();
		if (line.length() < 65) // this is title line
		{
			// New entry in the list, so reset all fields
			lastData = TleData();
			lastData.addThis = addFlagValue;
			lastData.sourceURL = tleURL;
			
			// The thing in square brackets after the name is actually
			// Celestrak's "status code". Parse it!
			static const QRegularExpression statusRx("\\s*\\[(\\D{1})\\]\\s*$", QRegularExpression::InvertedGreedinessOption );
			QRegularExpressionMatch match;
			if (line.indexOf(statusRx, 0, &match)>-1)
				lastData.status = satOpStatusMap.value(match.captured(1).toUpper(), Satellite::StatusUnknown);

			//TODO: We need to think of some kind of escaping these
			//characters in the JSON parser. --BM
			static const QRegularExpression statusCodeRx("\\s*\\[([^\\]])*\\]\\s*$");
			line.replace(statusCodeRx,"");  // remove "status code" from name
			static const QRegularExpression reL0("^[0] ");
			line.replace(reL0,"");  // remove "leading zero" from name (example: TLE from )
			lastData.name = line.trimmed(); // remove "extra spaces" from name
		}
		else
		{
			// TODO: Yet another place suitable for a standard TLE regex. --BM
			static const QRegularExpression reL1("^1 .*");
			static const QRegularExpression reL2("^2 .*");
			if (reL1.match(line).hasMatch())
				lastData.first = line;
			else if (reL2.match(line).hasMatch())
			{
				lastData.second = line;
				// The Satellite Catalogue Number is the second number
				// on the second line.
				QString id = getSatIdFromLine2(line);
				if (id.isEmpty())
				{
					qDebug() << "[Satellites] failed to extract SatId from \"" << line << "\"";
					continue;
				}
				lastData.id = id;
				
				if (id.toInt()>=100000)
				{
					// Let's use hook for TLE data with Alpha-5 propagator as for CSV data
					lastData.first.replace(2, 5, "00000");
					lastData.second.replace(2, 5, "00000");
				}
				
				// This is the second line and there will be no more,
				// so if everything is OK, save the elements.
				if (!lastData.name.isEmpty() && !lastData.first.isEmpty())
				{
					parsedElements = true;
					// Some satellites can be listed in multiple files,
					// and only some of those files may be marked for adding,
					// so try to preserve the flag - if it's set,
					// feel free to overwrite the existing value.
					// If not, overwrite only if it's not in the list already.
					// NOTE: Second case overwrite may need to check which TLE set is newer. 
					if (lastData.addThis || !tleList.contains(id))
						tleList.insert(id, lastData); // Overwrite if necessary
				}
				//TODO: Error warnings? --BM
			}
			else
				qWarning().nospace() << "[Satellites] unprocessed line " << lineNumber << " in file "
					<< QDir::toNativeSeparators(openFile.fileName()) << ": " << line;
		}
	}
	return parsedElements;
}

bool Satellites::parseCsvFile(QFile& openFile, const QStringList& headerEntries, TleDataHash& tleList,
                              bool addFlagValue, const QString &tleURL)
{
	if (!openFile.isOpen() || !openFile.isReadable())
		return false;

	int OBJECT_NAME = -1;
	int OBJECT_ID = -1;
	int EPOCH = -1;
	int MEAN_MOTION = -1;
	int ECCENTRICITY = -1;
	int INCLINATION = -1;
	int RA_OF_ASC_NODE = -1;
	int ARG_OF_PERICENTER = -1;
	int MEAN_ANOMALY = -1;
	int EPHEMERIS_TYPE = -1;
	int CLASSIFICATION_TYPE = -1;
	int NORAD_CAT_ID = -1;
	int ELEMENT_SET_NO = -1;
	int REV_AT_EPOCH = -1;
	int BSTAR = -1;
	int MEAN_MOTION_DOT = -1;
	int MEAN_MOTION_DDOT = -1;
	const auto warn = [&tleURL,&headerEntries](const QString& what, const QString& why, const QStringList& lineEntries)
	{
		qWarning().noquote().nospace() << what << " in " << tleURL << ": " << why;
		qWarning() << "Header entries:" << headerEntries;
		if (!lineEntries.isEmpty())
			qWarning() << "Line entries:" << lineEntries;
	};
	for (int idx = 0; idx < headerEntries.size(); ++idx)
	{
		const auto& name = headerEntries[idx];
		if (name == L1S("OBJECT_NAME")) OBJECT_NAME = idx;
		if (name == L1S("OBJECT_ID")) OBJECT_ID = idx;
		if (name == L1S("EPOCH")) EPOCH = idx;
		if (name == L1S("MEAN_MOTION")) MEAN_MOTION = idx;
		if (name == L1S("ECCENTRICITY")) ECCENTRICITY = idx;
		if (name == L1S("INCLINATION")) INCLINATION = idx;
		if (name == L1S("RA_OF_ASC_NODE")) RA_OF_ASC_NODE = idx;
		if (name == L1S("ARG_OF_PERICENTER")) ARG_OF_PERICENTER = idx;
		if (name == L1S("MEAN_ANOMALY")) MEAN_ANOMALY = idx;
		if (name == L1S("EPHEMERIS_TYPE")) EPHEMERIS_TYPE = idx;
		if (name == L1S("CLASSIFICATION_TYPE")) CLASSIFICATION_TYPE = idx;
		if (name == L1S("NORAD_CAT_ID")) NORAD_CAT_ID = idx;
		if (name == L1S("ELEMENT_SET_NO")) ELEMENT_SET_NO = idx;
		if (name == L1S("REV_AT_EPOCH")) REV_AT_EPOCH = idx;
		if (name == L1S("BSTAR")) BSTAR = idx;
		if (name == L1S("MEAN_MOTION_DOT")) MEAN_MOTION_DOT = idx;
		if (name == L1S("MEAN_MOTION_DDOT")) MEAN_MOTION_DDOT = idx;
	}
	if (OBJECT_NAME < 0 || OBJECT_ID < 0 || EPOCH < 0 ||
	    MEAN_MOTION < 0 || ECCENTRICITY < 0 || INCLINATION < 0 ||
	    RA_OF_ASC_NODE < 0 || ARG_OF_PERICENTER < 0 || MEAN_ANOMALY < 0 ||
	    EPHEMERIS_TYPE < 0 || CLASSIFICATION_TYPE < 0 || NORAD_CAT_ID < 0 ||
	    ELEMENT_SET_NO < 0 || REV_AT_EPOCH < 0 || BSTAR < 0 ||
	    MEAN_MOTION_DOT < 0 || MEAN_MOTION_DDOT < 0)
	{
		warn("Bad satellite CSV header", "not all required fields are present", {});
		return false;
	}

	bool parsedElements = false;
	while (!openFile.atEnd())
	{
		const auto lineEntries = QString(openFile.readLine()).trimmed().split(QLatin1Char(','));
		const auto warnAboutLine = [&warn, &lineEntries](const QString& what, const QString& why)
		{
			warn(what, why, lineEntries);
		};
		if (lineEntries.size() != headerEntries.size())
		{
			warnAboutLine("Bad CSV line",
			              QString("number of entries %1  doesn't match number of header entries %2")
			                      .arg(lineEntries.size()).arg(headerEntries.size()));
			continue;
		}
		TleData data{};
		data.addThis = addFlagValue;
		data.sourceURL = tleURL;
		data.name = lineEntries[OBJECT_NAME];
		bool ok = false;
		data.id = lineEntries[NORAD_CAT_ID];
		data.id.toUInt(&ok);
		if (!ok)
		{
			warnAboutLine("Bad CSV line", "failed to parse NORAD id of the object");
			continue;
		}

		// Now generate a TLE from the CSV fields, except the NORAD id
		// will be zeroed out, because it may be longer than 5 digits.
		SatCsvEntry entry;
		bool mmOK = false, eccOK = false, incOK = false, raaOK = false, aopOK = false, maOK = false;
		bool etOK = false, esnOK = false, raeOK = false, bsOK = false, mmdOK = false, mmddOK = false;
		entry.object_id           = lineEntries[OBJECT_ID].trimmed();
		entry.epoch               = lineEntries[EPOCH].trimmed();
		entry.mean_motion         = lineEntries[MEAN_MOTION].trimmed().toDouble(&mmOK);
		entry.eccentricity        = lineEntries[ECCENTRICITY].trimmed().toDouble(&eccOK);
		entry.inclination         = lineEntries[INCLINATION].trimmed().toDouble(&incOK);
		entry.ra_of_asc_node      = lineEntries[RA_OF_ASC_NODE].trimmed().toDouble(&raaOK);
		entry.arg_of_pericenter   = lineEntries[ARG_OF_PERICENTER].trimmed().toDouble(&aopOK);
		entry.mean_anomaly        = lineEntries[MEAN_ANOMALY].trimmed().toDouble(&maOK);
		entry.ephemeris_type      = lineEntries[EPHEMERIS_TYPE].trimmed().toUInt(&etOK);
		entry.classification_type = lineEntries[CLASSIFICATION_TYPE].trimmed();
		entry.element_set_no      = lineEntries[ELEMENT_SET_NO].trimmed().toUInt(&esnOK);
		entry.rev_at_epoch        = lineEntries[REV_AT_EPOCH].trimmed().toUInt(&raeOK);
		entry.bstar               = lineEntries[BSTAR].trimmed().toDouble(&bsOK);
		entry.mean_motion_dot     = lineEntries[MEAN_MOTION_DOT].trimmed().toDouble(&mmdOK);
		entry.mean_motion_ddot    = lineEntries[MEAN_MOTION_DDOT].trimmed().toDouble(&mmddOK);
		if (!(mmOK && eccOK && incOK && raaOK && aopOK && maOK && etOK && esnOK && raeOK && bsOK && mmdOK && mmddOK))
		{
			warnAboutLine("Bad CSV line", "not all numbers are parsable");
			continue;
		}

		data.first = generateTleLine1(entry, warnAboutLine);
		if (data.first.isEmpty()) continue;

		data.second = generateTleLine2(entry, warnAboutLine);
		if (data.second.isEmpty()) continue;

		parsedElements = true;
		// Some satellites can be listed in multiple files,
		// and only some of those files may be marked for adding,
		// so try to preserve the flag - if it's set,
		// feel free to overwrite the existing value.
		// If not, overwrite only if it's not in the list already.
		// NOTE: Second case overwrite may need to check which TLE set is newer. 
		if (data.addThis || !tleList.contains(data.id))
			tleList.insert(data.id, data); // Overwrite if necessary
	}
	return parsedElements;
}

QString Satellites::decodeSatIDFromAlpha5(QString& satId)
{
	const QMap<QString, QString> alpha5 = {
	        { "A", "10" }, { "B", "11" }, { "C", "12" }, { "D", "13" }, { "E", "14" }, { "F", "15" }, { "G", "16" }, { "H", "17" },
	        { "J", "18" }, { "K", "19" }, { "L", "20" }, { "M", "21" }, { "N", "22" }, { "P", "23" }, { "Q", "24" }, { "R", "25" },
	        { "S", "26" }, { "T", "27" }, { "U", "28" }, { "V", "29" }, { "W", "30" }, { "X", "31" }, { "Y", "32" }, { "Z", "33" }
	};

	// Decoding Alpha-5 Propagator (compatible with CSV)
	static const QRegularExpression a5Rx("^[A-Z]\\B");
	QRegularExpressionMatch alpha5Match=a5Rx.match(satId);
	if (alpha5Match.hasMatch())
	{
		QString chr = alpha5Match.captured(0);
		satId.replace(chr, alpha5.value(chr));
	}
	
	return satId;
}

QString Satellites::getSatIdFromLine2(const QString& line)
{
	if (line.isEmpty() || line.size()<10)
		return QString();
	
	QString id = line.mid(2, 5).trimmed();

	// Strip any leading zeros as they should be unique ints as strings.
	static const QRegularExpression re("^[0]*\\B");
	id.remove(re);

	// Check wrong chars of Alpha-5 Propagator
	static const QRegularExpression rx("^[OI]\\B");
	QRegularExpressionMatch wrongMatch = rx.match(id);
	if (wrongMatch.hasMatch())
		return QString();

	// Decoding Alpha-5 Propagator (compatible with CSV)
	id = decodeSatIDFromAlpha5(id);
	
	return id;
}

void Satellites::loadExtraData()
{
	// regular expression to find the comments and empty lines
	static const QRegularExpression commentRx("^(\\s*#.*|\\s*)$");

	// Details: https://github.com/Stellarium/stellarium-data/tree/master/satellites
	QFile satFile(":/satellites/satellites.dat");
	qsMagList.clear();
	rcsList.clear();

	if (satFile.open(QIODevice::ReadOnly))
	{
		QByteArray data = StelUtils::uncompress(satFile);
		satFile.close();

		QBuffer buf(&data);
		buf.open(QIODevice::ReadOnly);
		while (!buf.atEnd())
		{
			QString line = QString::fromUtf8(buf.readLine());

			// Skip comments
			if (commentRx.match(line).hasMatch())
				continue;

			QStringList list = line.split("\t");
			int noradID = list.at(0).trimmed().toInt();
			QString smag = list.at(1).trimmed();
			if (!smag.isEmpty())
				qsMagList.insert(noradID, smag.toDouble());

			QString srcs = list.at(2).trimmed();
			if (!srcs.isEmpty())
				rcsList.insert(noradID, srcs.toDouble());
		}
	}

	QFile commFile(":/satellites/communications.json");
	if (commFile.open(QFile::ReadOnly))
	{
		satComms.clear();
		groupComms.clear();
		QVariantMap commMap = StelJsonParser::parse(&commFile).toMap();
		commFile.close();

		// Communications data for individual satellites
		QVariantMap satellitesCommLink = commMap.value("satellites").toMap();
		QMap<QString, QVariant>::const_iterator cit=satellitesCommLink.constBegin();
		while (cit != satellitesCommLink.constEnd())
		{
			satComms.insert(cit.key().toInt(), cit.value().toMap());
			cit++;
		}
		// Communications data for groups of satellites
		QVariantMap groupsCommLink = commMap.value("groups").toMap();
		QMap<QString, QVariant>::const_iterator grit=groupsCommLink.constBegin();
		while (grit != groupsCommLink.constEnd())
		{
			groupComms.insert(grit.key(), grit.value().toMap());
			grit++;
		}
	}
}

void Satellites::update(double deltaTime)
{
	// Separated because first test should be very fast.
	if (!hintFader && hintFader.getInterstate() <= 0.f)
		return;

	static const StelCore *core = StelApp::getInstance().getCore();

	if (qAbs(core->getTimeRate())>=Satellite::timeRateLimit) // Do not show satellites when time rate is over limit
		return;

	if (core->getCurrentPlanet()!=earth || !isValidRangeDates(core))
		return;

	hintFader.update(static_cast<int>(deltaTime*1000));
	const double JD=core->getJD();
#if (QT_VERSION<QT_VERSION_CHECK(6,0,0))
	for (const auto& sat : std::as_const(satellites))
	{
		if (sat->initialized && sat->displayed)
			sat->update(core, JD);
	}
#else
	// TODO: sat->update is an obvious candidate for parallelisation and without orbits, it indeed helps a lot.
	// Unfortunately, the call to Satellite::computeOrbitPoints(); uses static variables, which messes up the orbit lines.
	// We can compute satellites in parallel, but only if orbits are suppressed, until this is fixed.
	if (getFlagOrbitLines())
	{
		for (const auto& sat : std::as_const(satellites))
		{
			if (sat->initialized && sat->displayed)
				sat->update(core, JD);
		}
	}
	else
	{
		const auto updateSat = [JD](QSharedPointer<Satellite>& sat){
			if (sat->initialized && sat->displayed)
				sat->update(core, JD);
		};
		QtConcurrent::blockingMap(QThreadPool::globalInstance(), satellites, updateSat);
	}
#endif
}

void Satellites::draw(StelCore* core)
{
	// Separated because first test should be very fast.
	if (!hintFader && hintFader.getInterstate() <= 0.f)
		return;

	if (qAbs(core->getTimeRate())>=Satellite::timeRateLimit) // Do not show satellites when time rate is over limit
		return;

	if (core->getCurrentPlanet()!=earth || !isValidRangeDates(core))
		return;

	StelProjectorP prj = core->getProjection(StelCore::FrameJ2000);
	StelPainter painter(prj);
	QFont font=QGuiApplication::font();
	font.setPixelSize(labelFontSize);
	painter.setFont(font);
	Satellite::hintBrightness = hintFader.getInterstate();

	painter.setBlending(true);
	Satellite::hintTexture->bind();
	Satellite::viewportHalfspace = painter.getProjector()->getBoundingCap();
	for (const auto& sat : std::as_const(satellites))
	{
		if (sat && sat->initialized && sat->displayed)
			sat->draw(core, painter);
	}

	// In screen accumulation mode (star trails), circles or pointer should be suppressed.
	if (!core->getFlagClearSky())
		return;

	if (GETSTELMODULE(StelObjectMgr)->getFlagSelectedObjectPointer())
		drawPointer(core, painter);

	if (getFlagUmbraVisible())
		drawCircles(core, painter);
}

void Satellites::drawPointer(StelCore* core, StelPainter& painter)
{
	const StelProjectorP prj = core->getProjection(StelCore::FrameJ2000);

	const QList<StelObjectP> newSelected = GETSTELMODULE(StelObjectMgr)->getSelectedObject("Satellite");
	if (!newSelected.empty())
	{
		const StelObjectP obj = newSelected[0];
		Vec3d pos=obj->getJ2000EquatorialPos(core);
		Vec3d screenpos;

		// Compute 2D pos and return if outside screen
		if (!prj->project(pos, screenpos))
			return;
		painter.setColor(0.4f,0.5f,0.8f);
		texPointer->bind();

		painter.setBlending(true);

		// Size on screen
		float size = obj->getAngularRadius(core)*(2.*M_PI_180)*static_cast<double>(prj->getPixelPerRadAtCenter());
		const float scale = StelApp::getInstance().getScreenScale();
		size += (12. + 3.*std::sin(2. * StelApp::getInstance().getTotalRunTime())) * scale;
		const float radius = 20 * scale;
		const float x = screenpos[0], y = screenpos[1];
		painter.drawSprite2dModeNoDeviceScale(x-size/2, y-size/2, radius, 90);
		painter.drawSprite2dModeNoDeviceScale(x-size/2, y+size/2, radius, 0);
		painter.drawSprite2dModeNoDeviceScale(x+size/2, y+size/2, radius, -90);
		painter.drawSprite2dModeNoDeviceScale(x+size/2, y-size/2, radius, -180);
	}
}

void Satellites::drawCircles(StelCore* core, StelPainter &painter)
{
	StelProjectorP saveProj = painter.getProjector();
	painter.setProjector(core->getProjection(StelCore::FrameHeliocentricEclipticJ2000, StelCore::RefractionAuto));
	painter.setLineSmooth(true);
	QFont font=QGuiApplication::font();
	font.setPixelSize(labelFontSize);
	painter.setFont(font);

	double lambda, beta;
	const Vec3d pos = earth->getEclipticPos();
	const Vec3d dir = - sun->getAberrationPush() + pos;
	StelUtils::rectToSphe(&lambda, &beta, dir);
	const Mat4d rot=Mat4d::zrotation(lambda)*Mat4d::yrotation(-beta);

	SatelliteP sat = nullptr;
	const QList<StelObjectP> newSelected = GETSTELMODULE(StelObjectMgr)->getSelectedObject("Satellite");
	if (!newSelected.empty())
		sat = getById(newSelected[0].staticCast<Satellite>()->getCatalogNumberString());

	Vec4d umbraData;
	if (flagUmbraAtFixedAltitude)
	{
		umbraData=Satellite::getUmbraData(earth->getEquatorialRadius()*AU+fixedUmbraAltitude)/AU;
	}
	else if (!sat.isNull())
	{
		umbraData=sat->getUmbraData()/AU;
	}
	else
		return;

	const double umbraDistance_AU    = umbraData[0];
	const double umbraRadius_AU      = umbraData[1];
	const double penumbraDistance_AU = umbraData[2];
	const double penumbraRadius_AU   = umbraData[3];
	StelVertexArray umbra(StelVertexArray::LineLoop);
	for (int i=0; i<4*360; ++i)
	{
		Vec3d point(umbraDistance_AU, cos(i*M_PI_180*0.25)*umbraRadius_AU, sin(i*M_PI_180*0.25)*umbraRadius_AU);
		rot.transfo(point);
		umbra.vertex.append(pos+point);
	}
	painter.setColor(getUmbraColor(), hintFader.getInterstate());
	painter.drawStelVertexArray(umbra, true);

	// plot a center cross mark
	texCross->bind();
	Vec3d point(umbraDistance_AU, 0.0, 0.0);
	rot.transfo(point);
	Vec3d coord = pos+point;
	painter.drawSprite2dMode(coord, 5.f);
	QString number = QString::number( (getFlagUmbraAtFixedAltitude() ? getUmbraAltitude() : sat->latLongSubPointPosition[2] ), 'f', 1);
	QString cuLabel = QString("%1 (h=%2 %3)").arg(q_("C.U."), number, qc_("km","distance"));
	const float shift = 8.f;
	painter.drawText(coord, cuLabel, 0, shift, shift, false);

	if (getFlagPenumbraVisible())
	{
		StelVertexArray penumbra(StelVertexArray::LineLoop);
		for (int i=0; i<4*360; ++i)
		{
			Vec3d point(penumbraDistance_AU, cos(i*M_PI_180*0.25)*penumbraRadius_AU, sin(i*M_PI_180*0.25)*penumbraRadius_AU);
			rot.transfo(point);
			penumbra.vertex.append(pos+point);
		}

		painter.setColor(getPenumbraColor(), hintFader.getInterstate());
		painter.drawStelVertexArray(penumbra, true);
	}
	painter.setProjector(saveProj);
}

bool Satellites::checkJsonFileFormat()
{
	QFile jsonFile(catalogPath);
	if (!jsonFile.open(QIODevice::ReadOnly))
	{
		qWarning() << "[Satellites] cannot open " << QDir::toNativeSeparators(catalogPath);
		return false;
	}

	QVariantMap map;
	try
	{
		map = StelJsonParser::parse(&jsonFile).toMap();
		jsonFile.close();
	}
	catch (std::runtime_error& e)
	{
		qDebug() << "[Satellites] File format is wrong! Error:" << e.what();
		return false;
	}

	return true;
}

bool Satellites::isValidRangeDates(const StelCore *core) const
{
	double tJD = core->getJD();
	double uJD = lastUpdate.first.isNull() ?  // No updates yet?
			tJD : lastUpdate.second;
	// do not draw anything before Oct 4, 1957, 19:28:34GMT ;-)
	// upper limit for drawing is +5 years after latest update of TLE
	return ((tJD>=2436116.3115) && (tJD<=(uJD+5*365)));
}

#if(SATELLITES_PLUGIN_IRIDIUM == 1)
#ifdef _OLD_IRIDIUM_PREDICTIONS
IridiumFlaresPredictionList Satellites::getIridiumFlaresPrediction()
{
	StelCore* pcore = StelApp::getInstance().getCore();
	double currentJD = pcore->getJD(); // save current JD
	bool isTimeNow = pcore->getIsTimeNow();
	long iJD =currentJD;
	double JDMidnight = iJD + 0.5 - pcore->getCurrentLocation().longitude / 360.f;
	double delta = currentJD - JDMidnight;

	pcore->setJD(iJD + 0.5 - pcore->getCurrentLocation().longitude / 360.f);
	pcore->update(10); // force update to get new coordinates

	IridiumFlaresPredictionList predictions;
	predictions.clear();
	for (const auto& sat : satellites)
	{
		if (sat->initialized && sat->getEnglishName().startsWith("IRIDIUM"))
		{
			double dt  = 0;
			double angle0 = 100;
			double lat0 = -1;
			while (dt<1)
			{
				Satellite::timeShift = dt+delta;
				sat->update(0);

				Vec3d pos = sat->getAltAzPosApparent(pcore);
				double lat = pos.latitude();
				double lon = M_PI - pos.longitude();
				double v =   sat->getVMagnitude(pcore);
				double angle =  sat->sunReflAngle;

				if (angle>0 && angle<2)
				{
					if (angle>angle0 && (v<1) && lat>5*M_PI/180)
					{
						IridiumFlaresPrediction flare;
						flare.datetime = StelUtils::julianDayToISO8601String(currentJD+dt+StelApp::getInstance().getCore()->getUTCOffset(currentJD+dt)/24.f);
						flare.satellite = sat->getEnglishName();
						flare.azimuth   = lon;
						flare.altitude  = lat;
						flare.magnitude = v;

						predictions.append(flare);

						dt +=0.005;
					}
					angle0 = angle;
				}
				if (angle>0)
					dt+=0.000002*angle*angle;
				else
				{
					if (lat0>0 && lat<0)
						dt+=0.05;
					else
						dt+=0.0002;
				}
				lat0 = lat;
			}
		}
	}
	Satellite::timeShift = 0.;
	if (isTimeNow)
		pcore->setTimeNow();
	else
		pcore->setJD(currentJD);

	return predictions;
}
#else

struct SatDataStruct {
	double nextJD;
	double angleToSun;
	double altitude;
	double azimuth;
	double v;
};

IridiumFlaresPredictionList Satellites::getIridiumFlaresPrediction()
{
	StelCore* pcore = StelApp::getInstance().getCore();
	SolarSystem* ssystem = (SolarSystem*)StelApp::getInstance().getModuleMgr().getModule("SolarSystem");

	double currentJD = pcore->getJD(); // save current JD
	bool isTimeNow = pcore->getIsTimeNow();

	double predictionJD = currentJD - 1.;  //  investigate what's seen recently// yesterday
	double predictionEndJD = currentJD + getIridiumFlaresPredictionDepth(); // 7 days interval by default
	pcore->setJD(predictionJD);

	bool useSouthAzimuth = StelApp::getInstance().getFlagSouthAzimuthUsage();

	IridiumFlaresPredictionList predictions;

	// create a lіst of Iridiums
	QMap<SatelliteP,SatDataStruct> iridiums;
	SatDataStruct sds;
	double nextJD = predictionJD + 1./24;

	for (const auto& sat : satellites)
	{
		if (sat->initialized && sat->getEnglishName().startsWith("IRIDIUM"))
		{
			Vec3d pos = sat->getAltAzPosApparent(pcore);
			sds.angleToSun = sat->sunReflAngle;
			sds.altitude = pos.latitude();
			sds.azimuth = pos.longitude();
			sds.v = sat->getVMagnitude(pcore);
			double t;
			if (sds.altitude<0)
				t = qMax(-sds.altitude, 1.) / 2880;
			else
			if (sds.angleToSun>0)
				t = qMax(sds.angleToSun, 1.) / (2*86400);
			else
			{
				//qDebug() << "IRIDIUM warn: alt, angleToSun = " <<sds.altitude << sds.angleToSun;
				t = 0.25/1440; // we should never be here, but assuming 1/4 minute to leave this
			}

			sds.nextJD = predictionJD + t;
			iridiums.insert(sat, sds);
			if (nextJD>sds.nextJD)
				nextJD = sds.nextJD;
		}
	}
	predictionJD = nextJD;

	while (predictionJD<predictionEndJD)
	{
		nextJD = predictionJD + 1./24;
		pcore->setJD(predictionJD);

		ssystem->getEarth()->computePosition(predictionJD, Vec3d(0.));
		pcore->update(0);

		for (auto i = iridiums.begin(); i != iridiums.end(); ++i)
		{
			if ( i.value().nextJD<=predictionJD)
			{
				i.key()->update(0);

				double v = i.key()->getVMagnitude(pcore);
				bool flareFound = false;
				if (v > i.value().v)
				{
					if (i.value().v < 1. // brightness limit
					 && i.value().angleToSun>0.
					 && i.value().angleToSun<2.)
					{
						IridiumFlaresPrediction flare;
						flare.datetime = StelUtils::julianDayToISO8601String(predictionJD+StelApp::getInstance().getCore()->getUTCOffset(predictionJD)/24.f);
						flare.satellite = i.key()->getEnglishName();
						flare.azimuth   = i.value().azimuth;
						if (useSouthAzimuth)
						{
							flare.azimuth += M_PI;
							if (flare.azimuth > M_PI*2)
								flare.azimuth -= M_PI*2;
						}
						flare.altitude  = i.value().altitude;
						flare.magnitude = i.value().v;

						predictions.append(flare);
						flareFound = true;
						//qDebug() << "Flare:" << flare.datetime << flare.satellite;
					}
				}

				Vec3d pos = i.key()->getAltAzPosApparent(pcore);

				i.value().v = flareFound ?  17 : v; // block extra report
				i.value().altitude = pos.latitude();
				i.value().azimuth = M_PI - pos.longitude();
				i.value().angleToSun = i.key()->sunReflAngle;

				double t;
				if (flareFound)
					t = 1./24;
				else
				if (i.value().altitude<0)
					t = qMax((-i.value().altitude)*57,1.) / 5600;
				else
				if (i.value().angleToSun>0)
					t = qMax(i.value().angleToSun,1.) / (4*86400);
				else
				{
					//qDebug() << "IRIDIUM warn2: alt, angleToSun = " <<i.value().altitude << i.value().angleToSun;
					t = 0.25/1440; // we should never be here, but assuming 1/4 minute to leave this
				}
				i.value().nextJD = predictionJD + t;
				if (nextJD>i.value().nextJD)
					nextJD = i.value().nextJD;
			}
		}
		predictionJD = nextJD;
	}

	//Satellite::timeShift = 0.;
	if (isTimeNow)
		pcore->setTimeNow();
	else
		pcore->setJD(currentJD);

	return predictions;
}
#endif
// close SATELLITES_PLUGIN_IRIDIUM
#endif

void Satellites::createSuperGroupsList()
{
	QString communications = "communications", navigation = "navigation", scientific = "scientific",
		earthresources = "earth resources", gps = "gps", glonass = "glonass", geostationary = "geostationary";
	satSuperGroupsMap = {
	        { "geo", communications },
	        { "geo", geostationary },
	        { "intelsat", communications },
	        { "eutelsat", communications },
	        { "telesat", communications },	        
	        { "ses", communications },
	        { "iridium", communications },
	        { "iridium-NEXT", communications },
	        { "starlink", communications },
	        { "qianfan", communications },
	        { "hulianwang", communications },
	        { "kuiper", communications },
	        { "yamal", communications },
	        { "oneweb", communications },
	        { "orbcomm", communications },
	        { "globalstar", communications },
	        { "swarm", communications },
	        { "amateur", communications },
	        { "x-comm", communications },
	        { "other-comm", communications },
	        { "satnogs", communications },
	        { "gorizont", communications },
	        { "raduga", communications },
	        { "raduga", geostationary },
	        { "molniya", communications },
	        { "gnss", navigation },
	        { "gps", navigation },
	        { "gps-ops", navigation },
	        { "gps-ops", gps },
	        { "glonass", navigation },
	        { "glo-ops", navigation },
	        { "glo-ops", glonass },
	        { "galileo", navigation },
	        { "beidou", navigation },
	        { "sbas", navigation },
	        { "nnss", navigation },
	        { "musson", navigation },
	        { "science", scientific },
	        { "geodetic", scientific },
	        { "engineering", scientific },
	        { "education", scientific },
	        { "goes", scientific },
	        { "goes", earthresources },
	        { "resource", earthresources },
	        { "sarsat", earthresources },
	        { "dmc", earthresources },
	        { "tdrss", earthresources },
	        { "argos", earthresources },
	        { "planet", earthresources },
	        { "spire", earthresources }
	};
}

void Satellites::translations()
{
#if 0
	// Satellite groups
	//
	// *** Generic groups (not related to CelesTrak groups)
	//
	// TRANSLATORS: Satellite group: Communication satellites
	N_("communications");
	// TRANSLATORS: Satellite group: Navigation satellites
	N_("navigation");
	// TRANSLATORS: Satellite group: Scientific satellites
	N_("scientific");
	// TRANSLATORS: Satellite group: Earth Resources satellites
	N_("earth resources");
	// TRANSLATORS: Satellite group: Satellites in geostationary orbit
	N_("geostationary");
	// TRANSLATORS: Satellite group: Satellites that are no longer functioning
	N_("non-operational");
	// TRANSLATORS: Satellite group: Satellites belonging to the space observatories
	N_("observatory");	
	// TRANSLATORS: Satellite group: The Indian Regional Navigation Satellite System (IRNSS) is an autonomous regional satellite navigation system being developed by the Indian Space Research Organisation (ISRO) which would be under complete control of the Indian government.
	N_("irnss");
	// TRANSLATORS: Satellite group: The Quasi-Zenith Satellite System (QZSS), is a proposed three-satellite regional time transfer system and Satellite Based Augmentation System for the Global Positioning System, that would be receivable within Japan.
	N_("qzss");
	// TRANSLATORS: Satellite group: Satellites belonging to the COSMOS satellites
	N_("cosmos");
	// TRANSLATORS: Satellite group: Debris of satellites
	N_("debris");
	// TRANSLATORS: Satellite group: Crewed satellites
	N_("crewed");
	// TRANSLATORS: Satellite group: Satellites of ISS resupply missions
	N_("resupply");
	// TRANSLATORS: Satellite group: are known to broadcast TV signals
	N_("tv");
	// TRANSLATORS: Satellite group: Satellites belonging to the GONETS satellites
	N_("gonets");
	//
	// *** Special-Interest Satellites [CelesTrak groups]
	//
	// TRANSLATORS: Satellite group: Last 30 Days' Launches
	// TRANSLATORS: CelesTrak source [Last 30 Days' Launches]: https://celestrak.org/NORAD/elements/gp.php?GROUP=last-30-days&FORMAT=csv
	N_("last-30-days");
	// TRANSLATORS: Satellite group: Space stations	
	// TRANSLATORS: CelesTrak source [Space Stations]: https://celestrak.org/NORAD/elements/gp.php?GROUP=stations&FORMAT=csv
	N_("stations");
	// TRANSLATORS: Satellite group: Bright/naked-eye-visible satellites
	// TRANSLATORS: CelesTrak source [100 (or so) Brightest]: https://celestrak.org/NORAD/elements/gp.php?GROUP=visual&FORMAT=csv
	N_("visual");
	// TRANSLATORS: Satellite group: Active Satellites
	// TRANSLATORS: CelesTrak source [Active Satellites]: https://celestrak.org/NORAD/elements/gp.php?GROUP=active&FORMAT=csv
	N_("active");
	// TRANSLATORS: Satellite group: Analyst Satellites
	// TRANSLATORS: CelesTrak source [Analyst Satellites]: https://celestrak.org/NORAD/elements/gp.php?GROUP=analyst&FORMAT=csv
	N_("analyst");
	//
	// *** Weather & Earth Resources Satellites [CelesTrak groups]
	//
	// TRANSLATORS: Satellite group: Weather (meteorological) satellites
	// TRANSLATORS: CelesTrak source [Weather]: https://celestrak.org/NORAD/elements/gp.php?GROUP=weather&FORMAT=csv
	N_("weather");
	// TRANSLATORS: Satellite group: Earth Resources satellites
	// TRANSLATORS: CelesTrak source [Earth Resources]: https://celestrak.org/NORAD/elements/gp.php?GROUP=resource&FORMAT=csv
	N_("resource");
	// TRANSLATORS: Satellite group: Search & Rescue (SARSAT) satellites
	// TRANSLATORS: CelesTrak source [Search & Rescue (SARSAT)]: https://celestrak.org/NORAD/elements/gp.php?GROUP=sarsat&FORMAT=csv
	N_("sarsat");
	// TRANSLATORS: Satellite group: Disaster Monitoring satellites
	// TRANSLATORS: CelesTrak source [Disaster Monitoring]: https://celestrak.org/NORAD/elements/gp.php?GROUP=dmc&FORMAT=csv
	N_("dmc");
	// TRANSLATORS: Satellite group: The Tracking and Data Relay Satellite System (TDRSS) is a network of communications satellites and ground stations used by NASA for space communications.
	// TRANSLATORS: CelesTrak source [Tracking and Data Relay Satellite System (TDRSS)]: https://celestrak.org/NORAD/elements/gp.php?GROUP=tdrss&FORMAT=csv
	N_("tdrss");
	// TRANSLATORS: Satellite group: ARGOS Data Collection System satellites
	// TRANSLATORS: CelesTrak source [ARGOS Data Collection System]: https://celestrak.org/NORAD/elements/gp.php?GROUP=argos&FORMAT=csv
	N_("argos");
	// TRANSLATORS: Satellite group: Satellites belonging to the Planet satellites
	// TRANSLATORS: CelesTrak source [Planet]: https://celestrak.org/NORAD/elements/gp.php?GROUP=planet&FORMAT=csv
	N_("planet");
	// TRANSLATORS: Satellite group: Satellites belonging to the Spire constellation (LEMUR satellites)
	// TRANSLATORS: CelesTrak source [Spire]: https://celestrak.org/NORAD/elements/gp.php?GROUP=spire&FORMAT=csv
	N_("spire");	
	//
	// *** Communications Satellites [CelesTrak groups]
	//
	// TRANSLATORS: Satellite group: Active Geosynchronous Satellites
	// TRANSLATORS: CelesTrak source [Active Geosynchronous]: https://celestrak.org/NORAD/elements/gp.php?GROUP=geo&FORMAT=csv
	N_("geo");
	// TRANSLATORS: Satellite group: Satellites belonging to the INTELSAT satellites
	// TRANSLATORS: CelesTrak source [Intelsat]: https://celestrak.org/NORAD/elements/gp.php?GROUP=intelsat&FORMAT=csv
	N_("intelsat");
	// TRANSLATORS: Satellite group: Satellites belonging to the EUTELSAT satellites
	// TRANSLATORS: CelesTrak source [Intelsat]: https://celestrak.org/NORAD/elements/gp.php?GROUP=eutelsat&FORMAT=csv
	N_("eutelsat");
	// TRANSLATORS: Satellite group: Satellites belonging to the SES satellites
	// TRANSLATORS: CelesTrak source [SES]: https://celestrak.org/NORAD/elements/gp.php?GROUP=ses&FORMAT=csv
	N_("ses");
	// TRANSLATORS: Satellite group: Satellites belonging to the Iridium NEXT constellation (Iridium is a proper name)
	// TRANSLATORS: CelesTrak source [Iridium NEXT]: https://celestrak.org/NORAD/elements/gp.php?GROUP=iridium-NEXT&FORMAT=csv
	N_("iridium-NEXT");
	// TRANSLATORS: Satellite group: Satellites belonging to the Starlink constellation (Starlink is a proper name)
	// TRANSLATORS: CelesTrak source [Starlink]: https://celestrak.org/NORAD/elements/gp.php?GROUP=starlink&FORMAT=csv
	N_("starlink");
	// TRANSLATORS: Satellite group: Satellites belonging to the OneWeb constellation (OneWeb is a proper name)
	// TRANSLATORS: CelesTrak source [OneWeb]: https://celestrak.org/NORAD/elements/gp.php?GROUP=oneweb&FORMAT=csv
	N_("oneweb");
	// TRANSLATORS: Satellite group: Satellites belonging to the ORBCOMM satellites
	// TRANSLATORS: CelesTrak source [Orbcomm]: https://celestrak.org/NORAD/elements/gp.php?GROUP=orbcomm&FORMAT=csv
	N_("orbcomm");
	// TRANSLATORS: Satellite group: Satellites belonging to the GLOBALSTAR satellites
	// TRANSLATORS: CelesTrak source [Globalstar]: https://celestrak.org/NORAD/elements/gp.php?GROUP=globalstar&FORMAT=csv
	N_("globalstar");
	// TRANSLATORS: Satellite group: Amateur radio (ham) satellites
	// TRANSLATORS: CelesTrak source [Amateur Radio]: https://celestrak.org/NORAD/elements/gp.php?GROUP=amateur&FORMAT=csv
	N_("amateur");
	// TRANSLATORS: Satellite group: Experimental communication satellites
	// TRANSLATORS: CelesTrak source [Experimental]: https://celestrak.org/NORAD/elements/gp.php?GROUP=x-comm&FORMAT=csv
	N_("x-comm");
	// TRANSLATORS: Satellite group: Other communication satellites
	// TRANSLATORS: CelesTrak source [Other Comm]: https://celestrak.org/NORAD/elements/gp.php?GROUP=other-comm&FORMAT=csv
	N_("other-comm");
	// TRANSLATORS: Satellite group: Satellites belonging to the SatNOGS satellites
	// TRANSLATORS: CelesTrak source [SatNOGS]: https://celestrak.org/NORAD/elements/gp.php?GROUP=satnogs&FORMAT=csv
	N_("satnogs");
	// TRANSLATORS: Satellite group: Satellites belonging to the Qianfan constellation (Qianfan is a proper name)
	// TRANSLATORS: CelesTrak source [Qianfan]: https://celestrak.org/NORAD/elements/gp.php?GROUP=qianfan&FORMAT=csv
	N_("qianfan");
	// TRANSLATORS: Satellite group: Satellites belonging to the Hulianwang constellation (Hulianwang is a proper name)
	// TRANSLATORS: CelesTrak source [Hulianwang Digui]: https://celestrak.org/NORAD/elements/gp.php?GROUP=hulianwang&FORMAT=csv
	N_("hulianwang");
	// TRANSLATORS: CelesTrak source [Kuiper]: https://celestrak.org/NORAD/elements/gp.php?GROUP=kuiper&FORMAT=csv
	N_("kuiper");
	// TRANSLATORS: Satellite group: Satellites belonging to the Yamal satellites
	N_("yamal");
	// TRANSLATORS: Satellite group: Satellites belonging to the Gorizont satellites
	N_("gorizont");
	// TRANSLATORS: Satellite group: Satellites belonging to the Raduga satellites
	N_("raduga");
	// TRANSLATORS: Satellite group: Satellites belonging to the Molniya satellites
	N_("molniya");
	//
	// *** Navigation Satellites [CelesTrak groups]
	//
	// TRANSLATORS: Satellite group: Satellites belonging to the GNSS satellites
	// TRANSLATORS: CelesTrak source [GNSS]: https://celestrak.org/NORAD/elements/gnss.txt
	// TRANSLATORS: CelesTrak source [GNSS]: https://celestrak.org/NORAD/elements/gp.php?GROUP=gnss&FORMAT=csv
	N_("gnss");
	// TRANSLATORS: Satellite group: Satellites belonging to the GPS constellation (the Global Positioning System)
	N_("gps");
	// TRANSLATORS: Satellite group: Satellites belonging to the GPS constellation (the Global Positioning System)
	// TRANSLATORS: CelesTrak source [GPS Operational]: https://celestrak.org/NORAD/elements/gp.php?GROUP=gps-ops&FORMAT=csv
	N_("gps-ops");
	// TRANSLATORS: Satellite group: Satellites belonging to the GLONASS constellation (GLObal NAvigation Satellite System)
	N_("glonass");
	// TRANSLATORS: Satellite group: Satellites belonging to the GLONASS constellation (GLObal NAvigation Satellite System)
	// TRANSLATORS: CelesTrak supplemental source [GLONASS Operational]: https://celestrak.org/NORAD/elements/gp.php?GROUP=glo-ops&FORMAT=csv
	N_("glo-ops");
	// TRANSLATORS: Satellite group: Satellites belonging to the Galileo constellation (global navigation satellite system by the European Union)
	// TRANSLATORS: CelesTrak source [Galileo]: https://celestrak.org/NORAD/elements/gp.php?GROUP=galileo&FORMAT=csv
	N_("galileo");
	// TRANSLATORS: Satellite group: Satellites belonging to the BeiDou constellation (BeiDou Navigation Satellite System)
	// TRANSLATORS: CelesTrak source [Beidou]: https://celestrak.org/NORAD/elements/gp.php?GROUP=beidou&FORMAT=csv
	N_("beidou");
	// TRANSLATORS: Satellite group: Satellite-Based Augmentation System (WAAS/EGNOS/MSAS)
	// TRANSLATORS: CelesTrak source [Satellite-Based Augmentation System (WAAS/EGNOS/MSAS)]: https://celestrak.org/NORAD/elements/gp.php?GROUP=sbas&FORMAT=csv
	N_("sbas");
	// TRANSLATORS: Satellite group: Navy Navigation Satellite System (NNSS)
	N_("nnss");
	// TRANSLATORS: Satellite group: Russian LEO Navigation Satellites
	N_("musson");
	//
	// *** Scientific Satellites [CelesTrak groups]
	//
	// TRANSLATORS: Satellite group: Space & Earth Science satellites
	// TRANSLATORS: CelesTrak source [Space & Earth Science]: https://celestrak.org/NORAD/elements/gp.php?GROUP=science&FORMAT=csv
	N_("science");
	// TRANSLATORS: Satellite group: Geodetic satellites
	N_("geodetic");
	// TRANSLATORS: Satellite group: Engineering satellites
	// TRANSLATORS: CelesTrak source [Engineering]: https://celestrak.org/NORAD/elements/gp.php?GROUP=engineering&FORMAT=csv
	N_("engineering");
	// TRANSLATORS: Satellite group: Education satellites
	// TRANSLATORS: CelesTrak source [Education]: https://celestrak.org/NORAD/elements/gp.php?GROUP=education&FORMAT=csv
	N_("education");
	//
	// *** Miscellaneous Satellites [CelesTrak groups]
	//
	// TRANSLATORS: Satellite group: Military satellites
	// TRANSLATORS: CelesTrak source [Miscellaneous Military]: https://celestrak.org/NORAD/elements/gp.php?GROUP=military&FORMAT=csv
	N_("military");
	// TRANSLATORS: Satellite group: Radar Calibration satellites
	// TRANSLATORS: CelesTrak source [Radar Calibration]: https://celestrak.org/NORAD/elements/gp.php?GROUP=radar&FORMAT=csv
	N_("radar");
	// TRANSLATORS: Satellite group: CubeSats (Cube Satellites)
	// TRANSLATORS: CelesTrak source [CubeSats]: https://celestrak.org/NORAD/elements/gp.php?GROUP=cubesat&FORMAT=csv
	N_("cubesat");
	// TRANSLATORS: Satellite group: Other satellites
	N_("other");
	//
	// *** Supplemental Two-Line Element Sets [CelesTrak groups]
	//
	// Probably the meteorological satellites
	// TRANSLATORS: Satellite group: Meteosat
	N_("meteosat");
	// Probably the communications satellites
	// TRANSLATORS: Satellite group: Telesat
	N_("telesat");
	// TRANSLATORS: Satellite group: ISS Segments
	N_("iss");
	// TRANSLATORS: Satellite group: CPF
	N_("cpf");

	// Satellite names - a few famous objects only
	// TRANSLATORS: Satellite name: International Space Station
	N_("ISS (ZARYA)");
	// TRANSLATORS: Satellite name: International Space Station
	N_("ISS (NAUKA)");
	// TRANSLATORS: Satellite name: International Space Station
	N_("ISS");
	// TRANSLATORS: Satellite name: Hubble Space Telescope
	N_("HST");
	// TRANSLATORS: Satellite name: Spektr-R Space Observatory (or RadioAstron)
	N_("SPEKTR-R");
	// TRANSLATORS: Satellite name: Spektr-RG Space Observatory
	N_("SPEKTR-RG");
	// TRANSLATORS: Satellite name: International Gamma-Ray Astrophysics Laboratory (INTEGRAL)
	N_("INTEGRAL");
	// TRANSLATORS: Satellite name: China's first space station name
	N_("TIANGONG 1");
	// TRANSLATORS: Satellite name: name of China's space station module
	N_("TIANHE");
	// TRANSLATORS: Satellite name: China's space station name (with name of base module)
	N_("TIANGONG (TIANHE)");

	// Special terms for communications
	// NOTE: Please remember to update Satellite::getCommLinkInfo() method after updating the list of terms
	// TRANSLATORS: An uplink (UL or U/L) is the link from a ground station to a satellite
	NC_("uplink", "comms");
	// TRANSLATORS: A downlink (DL) is the link from a satellite to a ground station
	NC_("downlink", "comms");
	// TRANSLATORS: The beacon (or radio beacon) is a device in the satellite, which emit one or more signals (normally on a fixed frequency) whose purpose is twofold: station-keeping information (telemetry) and locates the satellite (determines its azimuth and elevation) in the sky
	NC_("beacon", "comms");
	// TRANSLATORS: Telemetry is the collection of measurements or other data at satellites and their automatic transmission to receiving equipment (telecommunication) for monitoring
	NC_("telemetry", "comms");
	// TRANSLATORS: The channel for transmission of video data
	NC_("video", "comms");
	// TRANSLATORS: The broadband is wide bandwidth data transmission which transports multiple signals at a wide range of frequencies
	NC_("broadband", "comms");
	// TRANSLATORS: The channel for transmission of commands
	NC_("command", "comms");
	// TRANSLATORS: Meteorological is a service on the satellite for transmitting meteorological data to a ground station
	NC_("meteorological", "comms");
	// TRANSLATORS: Maritime is a service on the satellite
	NC_("maritime", "comms");
	// TRANSLATORS: Mobile is a service on the satellite
	NC_("mobile", "comms");
	// TRANSLATORS: Mobile telephony is a service on the satellite
	NC_("mobile telephony", "comms");
	// TRANSLATORS: A repeater is an electronic device that receives a signal and retransmits it.
	NC_("repeater", "comms");
	// TRANSLATORS: The digital repeater (or digipiter) is used in channels that transmit data by binary digital signals
	NC_("digipeater", "comms");
	// TRANSLATORS: A radio band is a small frequency band (a contiguous section of the range of the radio spectrum) in which channels are usually used or set aside for the same purpose. S-band for example.
	NC_("-band", "comms");
	NC_("crew voice", "comms");
	NC_("imaging", "comms");
	// TRANSLATORS: Some mode of communication via radio channel
	NC_("mode", "comms");

#endif
}

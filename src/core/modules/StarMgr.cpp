/*
 * Stellarium
 * Copyright (C) 2002 Fabien Chereau
 *
 * The big star catalogue extension to Stellarium:
 * Author and Copyright: Johannes Gajdosik, 2006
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
#include "StarMgr.hpp"
#include "StelObject.hpp"
#include "StelTexture.hpp"

#include "StelTranslator.hpp"
#include "StelGeodesicGrid.hpp"
#include "StelApp.hpp"
#include "StelTextureMgr.hpp"
#include "StelObjectMgr.hpp"
#include "StelLocaleMgr.hpp"
#include "StelSkyCultureMgr.hpp"
#include "StelFileMgr.hpp"
#include "StelModuleMgr.hpp"
#include "StelCore.hpp"
#include "StelPainter.hpp"
#include "StelJsonParser.hpp"
#include "ZoneArray.hpp"
#include "StelSkyDrawer.hpp"
#include "StelModuleMgr.hpp"
#include "ConstellationMgr.hpp"
#include "Planet.hpp"
#include "StelUtils.hpp"
#include "StelHealpix.hpp"
#include "StelObject.hpp"

#include <QGlobalStatic>
#include <QTextStream>
#include <QFile>
#include <QBuffer>
#include <QSettings>
#include <QString>
#include <QRegularExpression>
#include <QDebug>
#include <QFileInfo>
#include <QDir>
#include <QFont>
#include <QCryptographicHash>

#include <cstdlib>

Q_GLOBAL_STATIC(QStringList, spectral_array);
Q_GLOBAL_STATIC(QStringList, component_array);
Q_GLOBAL_STATIC(QStringList, objtype_array);

// This number must be incremented each time the content or file format of the stars catalogs change
// It can also be incremented when the defaultStarsConfig.json file change.
// It should always match the version field of the defaultStarsConfig.json file
static const int StarCatalogFormatVersion = 27;

#if (QT_VERSION>=QT_VERSION_CHECK(5, 14, 0))
constexpr auto SkipEmptyParts = Qt::SkipEmptyParts;
#else
constexpr auto SkipEmptyParts = QString::SkipEmptyParts;
#endif

// Initialise statics
bool StarMgr::flagSciNames = true;
bool StarMgr::flagAdditionalStarNames = true;
bool StarMgr::flagDesignations = false;
bool StarMgr::flagDblStarsDesignation = false;
bool StarMgr::flagVarStarsDesignation = false;
bool StarMgr::flagHIPDesignation = false;

QHash<StarId,QString> StarMgr::commonNamesMap;
QHash<StarId,QString> StarMgr::commonNamesI18nMap;
QHash<QString,StarId> StarMgr::commonNamesI18nUppercaseIndex;
QHash<QString,StarId> StarMgr::commonNamesUppercaseIndex;

// Cultural names: We must store all data here, and have one common index to native names&spelling, pronunciation, english and user-language spelling
QMultiHash<StarId, StelObject::CulturalName> StarMgr::culturalNamesMap; // cultural names
QMultiMap<QString, StarId> StarMgr::culturalNamesUppercaseIndex; // reverse mappings of uppercased names. For names, unfortunately multiple results are possible!

QHash<StarId,QString> StarMgr::sciDesignationsMap;      // Bayer/Flamsteed. TODO: Convert map target to QStringList?
QHash<QString,StarId> StarMgr::sciDesignationsIndex;
QHash<StarId,QString> StarMgr::sciExtraDesignationsMap; // Other sci designations. TODO: Convert map target to QStringList?
QHash<QString,StarId> StarMgr::sciExtraDesignationsIndex;
QHash<StarId, varstar> StarMgr::varStarsMap;
QHash<QString, StarId> StarMgr::varStarsIndex;
QHash<StarId, wds> StarMgr::wdsStarsMap;
QHash<QString, StarId> StarMgr::wdsStarsIndex;
QMap<QString, crossid> StarMgr::crossIdMap;
QHash<int, StarId> StarMgr::saoStarsIndex;
QHash<int, StarId> StarMgr::hdStarsIndex;
QHash<int, StarId> StarMgr::hrStarsIndex;
QHash<StarId, QString> StarMgr::referenceMap;
QHash<StarId, binaryorbitstar> StarMgr::binaryOrbitStarMap;

QStringList initStringListFromFile(const QString& file_name)
{
	QStringList list;
	QFile f(file_name);
	if (f.open(QIODevice::ReadOnly | QIODevice::Text))
	{
		while (!f.atEnd())
		{
			QString s = QString::fromUtf8(f.readLine());
			s.chop(1);
			list << s;
		}
		f.close();
	}
	return list;
}

QString StarMgr::convertToSpectralType(int index)
{
	if (index < 0 || index >= spectral_array->size())
	{
		qDebug() << "convertToSpectralType: bad index: " << index << ", max: " << spectral_array->size();
		return "";
	}
	return spectral_array->at(index);
}

QString StarMgr::convertToComponentIds(int index)
{
	if (index < 0 || index >= component_array->size())
	{
		qDebug() << "convertToComponentIds: bad index: " << index << ", max: " << component_array->size();
		return "";
	}
	return component_array->at(index);
}

QString StarMgr::convertToOjectTypes(int index)
{
	if (index < 0 || index >= objtype_array->size())
	{
		qDebug() << "convertToObjTypeIds: bad index: " << index << ", max: " << objtype_array->size();
		return "";
	}
	return objtype_array->at(index).trimmed();
}


void StarMgr::initTriangle(int lev,int index, const Vec3f &c0, const Vec3f &c1, const Vec3f &c2)
{
	gridLevels[lev]->initTriangle(index,c0,c1,c2);
}


StarMgr::StarMgr(void)
	: StelObjectModule()
	, flagStarName(false)
	, labelsAmount(0.)
	, gravityLabel(false)
	, maxGeodesicGridLevel(-1)
	, lastMaxSearchLevel(-1)
	, hipIndex(new HipIndexStruct[NR_OF_HIP+1])
	, fontSize(12)
{
	setObjectName("StarMgr");
	objectMgr = GETSTELMODULE(StelObjectMgr);
	Q_ASSERT(objectMgr);
}

/*************************************************************************
 Reimplementation of the getCallOrder method
*************************************************************************/
double StarMgr::getCallOrder(StelModuleActionName actionName) const
{
	if (actionName==StelModule::ActionDraw)
		return StelApp::getInstance().getModuleMgr().getModule("ConstellationMgr")->getCallOrder(actionName)+10;
	return 0;
}


StarMgr::~StarMgr(void)
{
	for (auto* z : std::as_const(gridLevels))
		delete z;
	gridLevels.clear();
	if (hipIndex)
		delete[] hipIndex;
}

// Allow untranslated name here if set in constellationMgr!
QString StarMgr::getCommonNameI18n(StarId hip)
{
	return commonNamesI18nMap.value(hip, QString());
}

// Get the cultural names for a star with a specified
// Hipparcos or Gaia catalogue number.
// @param hip The Hipparcos/Gaia number of star
// @return cultural names of star
QList<StelObject::CulturalName> StarMgr::getCulturalNames(StarId hip)
{
	// As returned, the latest added comes first!
	// Our SC JSONs are typically human generated, with most common first, so reverse the results.

	QList<StelObject::CulturalName>cNames=culturalNamesMap.values(hip);
	std::reverse(cNames.begin(), cNames.end());
	return cNames;
}

QString StarMgr::getCommonEnglishName(StarId hip)
{
	return commonNamesMap.value(hip, QString());
}

QString StarMgr::getSciDesignation(StarId hip)
{
	return sciDesignationsMap.value(hip, QString());
}

QString StarMgr::getSciExtraDesignation(StarId hip)
{
	return sciExtraDesignationsMap.value(hip, QString());
}

QString StarMgr::getCrossIdentificationDesignations(const QString &hip)
{
	Q_ASSERT(hip==hip.trimmed());
	QStringList designations;
	//auto cr = crossIdMap.find(hip);
	//if (cr==crossIdMap.end() && hip.right(1).toUInt()==0) // What was the purpose of this? check for 0 (bug) or space (just trim!)?
	//	cr = crossIdMap.find(hip.left(hip.size()-1));

	if (crossIdMap.contains(hip))
	{
		crossid crossIdData = crossIdMap.value(hip);
		if (crossIdData.hr>0)
			designations << QString("HR %1").arg(crossIdData.hr);

		if (crossIdData.hd>0)
			designations << QString("HD %1").arg(crossIdData.hd);

		if (crossIdData.sao>0)
			designations << QString("SAO %1").arg(crossIdData.sao);
	}

	return designations.join(" - ");
}

QString StarMgr::getWdsDesignation(StarId hip)
{
	return (wdsStarsMap.contains(hip) ? QString("WDS J%1").arg(wdsStarsMap.value(hip).designation) : QString());
}

int StarMgr::getWdsLastObservation(StarId hip)
{
	return (wdsStarsMap.contains(hip) ? wdsStarsMap.value(hip).observation : 0);
}

float StarMgr::getWdsLastPositionAngle(StarId hip)
{
	return (wdsStarsMap.contains(hip) ? wdsStarsMap.value(hip).positionAngle : 0);
}

float StarMgr::getWdsLastSeparation(StarId hip)
{
	return (wdsStarsMap.contains(hip) ? wdsStarsMap.value(hip).separation : 0);
}

QString StarMgr::getGcvsDesignation(StarId hip)
{
	return (varStarsMap.contains(hip) ? varStarsMap.value(hip).designation : QString());
}

QString StarMgr::getGcvsVariabilityType(StarId hip)
{
	return (varStarsMap.contains(hip) ? varStarsMap.value(hip).vtype : QString());
}

float StarMgr::getGcvsMaxMagnitude(StarId hip)
{
	return (varStarsMap.contains(hip) ? varStarsMap.value(hip).maxmag : -99.f);
}

int StarMgr::getGcvsMagnitudeFlag(StarId hip)
{
	return (varStarsMap.contains(hip) ? varStarsMap.value(hip).mflag : 0);
}


float StarMgr::getGcvsMinMagnitude(StarId hip, bool firstMinimumFlag)
{
	if (varStarsMap.contains(hip))
	{
		varstar var=varStarsMap.value(hip);
		return (firstMinimumFlag ? var.min1mag : var.min2mag);
	}
	return -99.f;
}

QString StarMgr::getGcvsPhotometricSystem(StarId hip)
{
	return (varStarsMap.contains(hip) ? varStarsMap.value(hip).photosys : QString());
}

double StarMgr::getGcvsEpoch(StarId hip)
{
	return (varStarsMap.contains(hip) ? varStarsMap.value(hip).epoch : -99.);
}

double StarMgr::getGcvsPeriod(StarId hip)
{
	return (varStarsMap.contains(hip) ? varStarsMap.value(hip).period : -99.);
}

int StarMgr::getGcvsMM(StarId hip)
{
	return (varStarsMap.contains(hip) ? varStarsMap.value(hip).Mm : -99);
}

QString StarMgr::getGcvsSpectralType(StarId hip)
{
	return (varStarsMap.contains(hip) ? varStarsMap.value(hip).stype : QString());
}

binaryorbitstar StarMgr::getBinaryOrbitData(StarId hip)
{
	return binaryOrbitStarMap.value(hip, binaryorbitstar());
}

void StarMgr::copyDefaultConfigFile()
{
	try
	{
		StelFileMgr::makeSureDirExistsAndIsWritable(StelFileMgr::getUserDir()+"/stars/hip_gaia3");
		starConfigFileFullPath = StelFileMgr::getUserDir()+"/stars/hip_gaia3/starsConfig.json";
		qDebug() << "Creates file " << QDir::toNativeSeparators(starConfigFileFullPath);
		QFile::copy(StelFileMgr::getInstallationDir()+"/stars/hip_gaia3/defaultStarsConfig.json", starConfigFileFullPath);
		QFile::setPermissions(starConfigFileFullPath, QFile::permissions(starConfigFileFullPath) | QFileDevice::WriteOwner);
	}
	catch (std::runtime_error& e)
	{
		qWarning() << e.what();
		qFatal("Could not create configuration file stars/hip_gaia3/starsConfig.json");
	}
}

void StarMgr::init()
{
	QSettings* conf = StelApp::getInstance().getSettings();
	Q_ASSERT(conf);

	starConfigFileFullPath = StelFileMgr::findFile("stars/hip_gaia3/starsConfig.json", StelFileMgr::Flags(StelFileMgr::Writable|StelFileMgr::File));
	if (starConfigFileFullPath.isEmpty())
	{
		qWarning() << "Could not find the starsConfig.json file: will copy the default one.";
		copyDefaultConfigFile();
	}

	QFile fic(starConfigFileFullPath);
	if(fic.open(QIODevice::ReadOnly))
	{
		starSettings = StelJsonParser::parse(&fic).toMap();
		fic.close();
	}

	// Increment the 1 each time any star catalog file change
	if (starSettings.value("version").toInt()!=StarCatalogFormatVersion)
	{
		qWarning() << "Found an old starsConfig.json file, upgrade..";
		fic.remove();
		copyDefaultConfigFile();
		QFile fic2(starConfigFileFullPath);
		if(fic2.open(QIODevice::ReadOnly))
		{
			starSettings = StelJsonParser::parse(&fic2).toMap();
			fic2.close();
		}
	}

	loadData(starSettings);

	populateStarsDesignations();
	populateHipparcosLists();
	populateDoubleStarsList();
	populateVariableStarsList();

	StelApp *app = &StelApp::getInstance();
	setFontSize(app->getScreenFontSize());
	connect(app, &StelApp::screenFontSizeChanged, this, &StarMgr::setFontSize);

	setFlagStars(conf->value("astro/flag_stars", true).toBool());
	setFlagLabels(conf->value("astro/flag_star_name",true).toBool());
	setLabelsAmount(conf->value("stars/labels_amount",3.).toDouble());
	setFlagAdditionalNames(conf->value("astro/flag_star_additional_names",true).toBool());
	setDesignationUsage(conf->value("astro/flag_star_designation_usage", false).toBool());
	setFlagDblStarsDesignation(conf->value("astro/flag_star_designation_dbl", false).toBool());
	setFlagVarStarsDesignation(conf->value("astro/flag_star_designation_var", false).toBool());
	setFlagHIPDesignation(conf->value("astro/flag_star_designation_hip", false).toBool());

	objectMgr->registerStelObjectMgr(this);
	texPointer = StelApp::getInstance().getTextureManager().createTexture(StelFileMgr::getInstallationDir()+"/textures/pointeur2.png");   // Load pointer texture

	app->getCore()->getGeodesicGrid(maxGeodesicGridLevel)->visitTriangles(maxGeodesicGridLevel,initTriangleFunc,this);
	connect(app, &StelApp::languageChanged, this, &StarMgr::updateI18n);
	connect(&app->getSkyCultureMgr(), &StelSkyCultureMgr::currentSkyCultureChanged, this, &StarMgr::updateSkyCulture);

	QString displayGroup = N_("Display Options");
	addAction("actionShow_Stars", displayGroup, N_("Stars"), "flagStarsDisplayed", "S");
	addAction("actionShow_Stars_Labels", displayGroup, N_("Stars labels"), "flagLabelsDisplayed", "Alt+S");
	// Details: https://github.com/Stellarium/stellarium/issues/174
	addAction("actionShow_Stars_MagnitudeLimitIncrease", displayGroup, N_("Increase the magnitude limit for stars"), "increaseStarsMagnitudeLimit()");
	addAction("actionShow_Stars_MagnitudeLimitReduce", displayGroup, N_("Reduce the magnitude limit for stars"), "reduceStarsMagnitudeLimit()");
}


void StarMgr::drawPointer(StelPainter& sPainter, const StelCore* core)
{
	const QList<StelObjectP> newSelected = objectMgr->getSelectedObject("Star");
	if (!newSelected.empty())
	{
		const StelObjectP obj = newSelected[0];
		Vec3d pos=obj->getJ2000EquatorialPos(core);

		Vec3f screenpos;
		// Compute 2D pos and return if outside screen
		if (!sPainter.getProjector()->project(pos, screenpos))
			return;

		sPainter.setColor(obj->getInfoColor());
		texPointer->bind();
		sPainter.setBlending(true);
		const float angle = static_cast<float>(StelApp::getInstance().getAnimationTime()) * 40;
		const float scale = StelApp::getInstance().getScreenScale();
		const float radius = 13.f * scale;
		sPainter.drawSprite2dModeNoDeviceScale(screenpos[0], screenpos[1], radius, angle);
	}
}

bool StarMgr::checkAndLoadCatalog(const QVariantMap& catDesc, const bool load)
{
	const bool checked = catDesc.value("checked").toBool();
	QString catalogFileName = catDesc.value("fileName").toString();

	// See if it is an absolute path, else prepend default path
	if (!(StelFileMgr::isAbsolute(catalogFileName)))
		catalogFileName = "stars/hip_gaia3/"+catalogFileName;

	QString catalogFilePath = StelFileMgr::findFile(catalogFileName);
	if (catalogFilePath.isEmpty())
	{
		// The file is supposed to be checked, but we can't find it
		if (checked)
		{
			qWarning().noquote() << "Could not find star catalog" << QDir::toNativeSeparators(catalogFileName);
			setCheckFlag(catDesc.value("id").toString(), false);
		}
		return false;
	}
	// Possibly fixes crash on Vista
	if (!StelFileMgr::isReadable(catalogFilePath))
	{
		qWarning().noquote() << "User does not have permissions to read catalog" << QDir::toNativeSeparators(catalogFilePath);
		return false;
	}

	if (!checked)
	{
		// The file is not checked but we found it, maybe from a previous download/version
		qInfo().noquote() << "Found file" << QDir::toNativeSeparators(catalogFilePath) << ", checking md5sum...";

		QFile file(catalogFilePath);
		if(file.open(QIODevice::ReadOnly | QIODevice::Unbuffered))
		{
			// Compute the MD5 sum
			QCryptographicHash md5Hash(QCryptographicHash::Md5);
			const qint64 cat_sz = file.size();
			qint64 maxStarBufMd5 = qMin(cat_sz, 9223372036854775807LL);
			uchar *cat = maxStarBufMd5 ? file.map(0, maxStarBufMd5) : Q_NULLPTR;
			if (!cat)
			{
				// The OS was not able to map the file, revert to slower not mmap based method
				static const qint64 maxStarBufMd5 = 1024*1024*8;
				char* mmd5buf = static_cast<char*>(malloc(maxStarBufMd5));
				while (!file.atEnd())
				{
					qint64 sz = file.read(mmd5buf, maxStarBufMd5);
#if QT_VERSION >= QT_VERSION_CHECK(6, 4, 0)
					md5Hash.addData(QByteArrayView(mmd5buf, static_cast<int>(sz)));
#else
					md5Hash.addData(mmd5buf, static_cast<int>(sz));
#endif
				}
				free(mmd5buf);
			}
			else
			{
#if QT_VERSION >= QT_VERSION_CHECK(6, 4, 0)
				md5Hash.addData(QByteArrayView(reinterpret_cast<const char*>(cat), static_cast<int>(cat_sz)));
#else
				md5Hash.addData(reinterpret_cast<const char*>(cat), static_cast<int>(cat_sz));
#endif
				file.unmap(cat);
			}
			file.close();
			if (md5Hash.result().toHex()!=catDesc.value("checksum").toByteArray())
			{
				qWarning().noquote() << "Error: File" << QDir::toNativeSeparators(catalogFileName) << "is corrupt, MD5 mismatch! Found" << md5Hash.result().toHex() << "expected" << catDesc.value("checksum").toByteArray();
				file.remove();
				return false;
			}
			qInfo() << "MD5 sum correct!";
			setCheckFlag(catDesc.value("id").toString(), true);
		}
	}

	if (load)
	{
		bool useMmap;

#if defined(Q_OS_ANDROID)
		useMmap = false;
#else
		useMmap = true;
#endif

		ZoneArray* z = ZoneArray::create(catalogFilePath, useMmap);
		if (z)
		{
			if (z->level<gridLevels.size())
			{
				qWarning().noquote() << QDir::toNativeSeparators(catalogFileName) << ", " << z->level << ": duplicate level";
				delete z;
				return true;
			}
			Q_ASSERT(z->level==maxGeodesicGridLevel+1);
			Q_ASSERT(z->level==gridLevels.size());
			++maxGeodesicGridLevel;
			gridLevels.append(z);
		}
		return true;
	}
	else
	{
		qWarning().noquote() << "Star catalog: " << QDir::toNativeSeparators(catalogFileName) << "is found but not loaded because at least one of the lower levels is missing!";
		return false;
	}
}

void StarMgr::setCheckFlag(const QString& catId, bool b)
{
	// Update the starConfigFileFullPath file to take into account that we now have a new catalog
	int idx=0;
	for (const auto& catV : std::as_const(catalogsDescription))
	{
		++idx;
		QVariantMap m = catV.toMap();
		if (m.value("id").toString()!=catId)
			continue;
		const bool checked = m.value("checked").toBool();
		if (checked==b)
			return;
		m["checked"]=b;
		catalogsDescription[idx-1]=m;		
	}
	starSettings["catalogs"]=catalogsDescription;
	QFile tmp(starConfigFileFullPath);
	if(tmp.open(QIODevice::WriteOnly))
	{
		StelJsonParser::write(starSettings, &tmp);
		tmp.close();
	}
}

void StarMgr::loadData(const QVariantMap &starsConfig)
{
	// Please do not init twice:
	Q_ASSERT(maxGeodesicGridLevel < 0);

	qInfo() << "Loading star data ...";

	catalogsDescription = starsConfig.value("catalogs").toList();
	bool isSuccessing = true;
	foreach (const QVariant& catV, catalogsDescription)
	{
		QVariantMap m = catV.toMap();
		isSuccessing = checkAndLoadCatalog(m, isSuccessing);
	}

	for (int i=0; i<=NR_OF_HIP; i++)
	{
		hipIndex[i].a = Q_NULLPTR;
		hipIndex[i].z = Q_NULLPTR;
		hipIndex[i].s = Q_NULLPTR;
	}
	for (auto* z : std::as_const(gridLevels))
		z->updateHipIndex(hipIndex);

	const QString cat_hip_sp_file_name = starsConfig.value("hipSpectralFile").toString();
	if (cat_hip_sp_file_name.isEmpty())
	{
		qWarning() << "ERROR: stars:cat_hip_sp_file_name not found";
	}
	else
	{
		QString tmpFic = StelFileMgr::findFile("stars/hip_gaia3/" + cat_hip_sp_file_name);
		if (tmpFic.isEmpty())
			qWarning() << "ERROR while loading data from" << QDir::toNativeSeparators(("stars/hip_gaia3/" + cat_hip_sp_file_name));
		else
			*spectral_array = initStringListFromFile(tmpFic);
	}

	const QString cat_objtype_file_name = starsConfig.value("objecttypesFile").toString();
	if (cat_objtype_file_name.isEmpty())
	{
		qWarning() << "ERROR: stars:cat_objtype_file_name not found";
	}
	else
	{
		QString tmpFic = StelFileMgr::findFile("stars/hip_gaia3/" + cat_objtype_file_name);
		if (tmpFic.isEmpty())
			qWarning() << "ERROR while loading data from" << QDir::toNativeSeparators(("stars/hip_gaia3/" + cat_objtype_file_name));
		else
			*objtype_array = initStringListFromFile(tmpFic);
	}

	// create an array with the first element being an empty string, and then contain strings A,B,C,...,Z
	component_array->append("");
	for (int i=0; i<26; i++)
		component_array->append(QString(QChar('A'+i)));

	lastMaxSearchLevel = maxGeodesicGridLevel;
	qInfo().noquote() << "Finished loading star catalogue data, max_geodesic_level:" << maxGeodesicGridLevel;
}

void StarMgr::populateHipparcosLists()
{
	hipparcosStars.clear();
	hipStarsHighPM.clear();
	doubleHipStars.clear();
	variableHipStars.clear();
	algolTypeStars.clear();
	classicalCepheidsTypeStars.clear();
	carbonStars.clear();
	bariumStars.clear();
	const int pmLimit = 1000; // arc-second per year!
	for (int hip=0; hip<=NR_OF_HIP; hip++)
	{
		const Star1 *const s = hipIndex[hip].s;
		if (s)
		{
			const SpecialZoneArray<Star1> *const a = hipIndex[hip].a;
			const SpecialZoneData<Star1> *const z = hipIndex[hip].z;
			StelObjectP so = s->createStelObject(a,z);
			hipparcosStars.push_back(so);
			QString spectrum = convertToSpectralType(s->getSpInt());
			// Carbon stars have spectral type, which start with C letter
			if (spectrum.startsWith("C", Qt::CaseInsensitive))
				carbonStars.push_back(so);

			// Barium stars have spectral class G to K and contains "Ba" string
			if ((spectrum.startsWith("G", Qt::CaseInsensitive) || spectrum.startsWith("K", Qt::CaseInsensitive)) && spectrum.contains("Ba", Qt::CaseSensitive))
				bariumStars.push_back(so);

			if (!getGcvsVariabilityType(s->getHip()).isEmpty())
			{
				QPair<StelObjectP, float> sa(so, static_cast<float>(getGcvsPeriod(s->getHip())));
				variableHipStars.push_back(sa);
				
				QString vartype = getGcvsVariabilityType(s->getHip());
				if (vartype.contains("EA"))
					algolTypeStars.push_back(QPair<StelObjectP, float>(so, sa.second));
				else if (vartype.contains("DCEP") && !vartype.contains("DCEPS"))
					classicalCepheidsTypeStars.push_back(QPair<StelObjectP, float>(so, sa.second));
			}
			if (!getWdsDesignation(s->getHip()).isEmpty())
			{
				doubleHipStars.push_back(QPair<StelObjectP, float>(so, getWdsLastSeparation(s->getHip())));
			}
			float pm = s->getPMTotal();
			if (qAbs(pm)>=pmLimit)
			{
				QPair<StelObjectP, float> spm(so, pm / 1000.f);  // in arc-seconds per year
				hipStarsHighPM.push_back(spm);
			}
		}
        }

        qInfo().nospace() << "Lists of stars: " << hipparcosStars.count() << " HIP stars, " << doubleHipStars.count() << " are binaries, " << variableHipStars.count()
                          << " variable (" << algolTypeStars.count() << " Algol-type, " << classicalCepheidsTypeStars.count() << " Cepheids), " << carbonStars.count()
                          << " Carbon stars, " << bariumStars.count() << " Barium stars, and " << hipStarsHighPM.count() << " have PM>1000mas/yr.";
}

void StarMgr::populateDoubleStarsList()
{
	static const char*const names[][2] = {
		{"16 Cyg A", "HIP 96895"}, {"21 Tau", "HIP 17579"}, {"27 Tau", "HIP 17847"},
		{"36 Oph", "HIP 84405 A"}, {"42 Ori", "HIP 26237"}, {"44 Boo", "HIP 73695"},
		{"55 Aqr", "HIP 110960 A"}, {"55 Cnc", "HIP 43587"}, {"61 Cyg B", "HIP 104217"},
		{"65 UMa", "HIP 58112"}, {"70 Oph", "HIP 88601 A"}, {"77 Tau", "HIP 20885"},
		{"HIP 28393", "HIP 28393"}, {"HIP 84709", "HIP 84709"}, {"T Dra", "HIP 87820"},
		{"V1016 Ori", "HIP 26220"}, {"α Gem", "HIP 36850 A"}, {"α Leo", "HIP 49669"},
		{"α UMi", "HIP 11767"}, {"α1 Cen", "HIP 71683"}, {"α1 Cru", "HIP 60718"},
		{"α1 Her", "HIP 84345 A"}, {"α2 CVn", "HIP 63125"}, {"α2 Cap", "HIP 100064"},
		{"α2 Lib", "HIP 72622"}, {"β Mon", "HIP 30867 A"}, {"β Ori", "HIP 24436"},
		{"β1 Cyg", "HIP 95947"}, {"β1 Sco", "HIP 78820"}, {"γ Vir", "HIP 61941"},
		{"γ1 And", "HIP 9640"}, {"γ1 Ari", "HIP 8832 A"}, {"γ1 Del", "HIP 102531"},
		{"γ1 Leo", "HIP 50583"}, {"δ1 Lyr", "HIP 92728"}, {"δ1 Tau", "HIP 20455"},
		{"ε Ari", "HIP 13914"}, {"ε Boo", "HIP 72105"}, {"ε1 Lyr", "HIP 91919 A"},
		{"ε2 Lyr", "HIP 91926 A"}, {"ζ Crv", "HIP 60189"}, {"ζ Her", "HIP 81693 A"},
		{"ζ UMa", "HIP 65378 A"}, {"ζ1 Cnc", "HIP 40167"}, {"ζ1 Sco", "HIP 82671"},
		{"η Cas", "HIP 3821"}, {"ι Cas", "HIP 11569 A"}, {"ι Ori", "HIP 26241"},
		{"κ Vel", "HIP 45941"}, {"λ Sco", "HIP 85927"}, {"μ1 Sco", "HIP 82514"},
		{"ν1 Dra", "HIP 85819"}, {"ν1 Sgr", "HIP 92761"}, {"ξ Boo", "HIP 72659 A"},
		{"ο1 Cyg", "HIP 99675"}, {"ο2 Cyg", "HIP 99848"}, {"ο2 Eri", "HIP 19849"},
		{"σ Cas", "HIP 118243 A"}, {"σ2 UMa", "HIP 45038 A"}, {"φ2 Cnc", "HIP 41404 A"},
		{"ω1 Sco", "HIP 78933"}
	};
	for (const auto& [name,searchable] : names)
		doubleStars[name] = searchByID(searchable);
}

void StarMgr::populateVariableStarsList()
{
	static const char*const names[][2] = {
		{"30 Her", "HIP 80704"}, {"68 Her", "HIP 84573"}, {"AE Aur", "HIP 24575"},
		{"EU Del", "HIP 101810"}, {"R And", "HIP 1901"}, {"R Aql", "HIP 93820"},
		{"R Aqr", "HIP 117054"}, {"R Aur", "HIP 24645"}, {"R CMa", "HIP 35487"},
		{"R CrB", "HIP 77442"}, {"R Cru", "HIP 60455"}, {"R Gem", "HIP 34356"},
		{"R Hor", "HIP 13502"}, {"R Hya", "HIP 65835"}, {"R Leo", "HIP 48036"},
		{"R Lep", "HIP 23203"}, {"R Sct", "HIP 92202"}, {"RR Lyr", "HIP 95497"},
		{"RY Sgr", "HIP 94730"}, {"S Cen", "HIP 60534"}, {"S Cnc", "HIP 42853"},
		{"SU Cyg", "HIP 97150"}, {"T Cep", "HIP 104451"}, {"T CrB", "HIP 78322"},
		{"U Ant", "HIP 51821"}, {"U Cep", "HIP 4843"}, {"U CrB", "HIP 74881"},
		{"U Mon", "HIP 36521"}, {"U Sgr", "HIP 90836"}, {"V Aql", "HIP 93666"},
		{"VV Ori", "HIP 26063"}, {"VY CMa", "HIP 35793"}, {"VZ Cam", "HIP 36547"},
		{"W Boo", "HIP 71995"}, {"W UMa", "HIP 47727"}, {"WZ Cas", "HIP 99"},
		{"l Car", "HIP 47854"}, {"α Cen C", "HIP 70890"}, {"α CrB", "HIP 76267"},
		{"α Ori", "HIP 27989"}, {"α UMi", "HIP 11767"}, {"α1 Her", "HIP 84345 A"},
		{"β Dor", "HIP 26069"}, {"β Lyr", "HIP 92420"}, {"β Peg", "HIP 113881"},
		{"β Per", "HIP 14576"}, {"γ Cas", "HIP 4427"}, {"δ Cep", "HIP 110991"},
		{"δ Ori", "HIP 25930"}, {"ε Aur", "HIP 23416"}, {"ε Peg", "HIP 107315"},
		{"ζ Gem", "HIP 34088"}, {"ζ Phe", "HIP 5348"}, {"η Aql", "HIP 97804"},
		{"η Gem", "HIP 29655"}, {"θ Aps", "HIP 68815"}, {"κ Pav", "HIP 93015"},
		{"λ Tau", "HIP 18724"}, {"μ Cep", "HIP 107259"}, {"ο Cet", "HIP 10826"},
		{"χ Cyg", "HIP 97629"}
	};
	for (const auto& [name, searchable] : names)
		variableStars[name] = searchByID(searchable);
}

// Load common names from file
StarMgr::CommonNames StarMgr::loadCommonNames(const QString& commonNameFile) const
{
	CommonNames commonNames;

	if (commonNameFile.isEmpty()) return commonNames;

	qInfo().noquote() << "Loading star names from" << QDir::toNativeSeparators(commonNameFile);
	QFile cnFile(commonNameFile);
	if (!cnFile.open(QIODevice::ReadOnly | QIODevice::Text))
	{
		qWarning().noquote() << "Could not open" << QDir::toNativeSeparators(commonNameFile);
		return commonNames;
	}

	int readOk=0;
	int totalRecords=0;
	int lineNumber=0;
	QString record;
	// Allow empty and comment lines where first char (after optional blanks) is #
	static const QRegularExpression commentRx("^(\\s*#.*|\\s*)$");
	// record structure is delimited with a | character.  We will
	// use a QRegularExpression to extract the fields. with white-space padding permitted
	// (i.e. it will be stripped automatically) Example record strings:
	// "   677|_("Alpheratz")"
	// "113368|_("Fomalhaut")"
	// Note: Stellarium doesn't support sky cultures made prior to version 25.1 now!
	static const QRegularExpression recordRx("^\\s*(\\d+)\\s*\\|[_]*[(]\"(.*)\"[)]\\s*([\\,\\d\\s]*)");

	while(!cnFile.atEnd())
	{
		record = QString::fromUtf8(cnFile.readLine()).trimmed();
		lineNumber++;
		if (commentRx.match(record).hasMatch())
			continue;

		totalRecords++;
		QRegularExpressionMatch recMatch=recordRx.match(record);
		if (!recMatch.hasMatch())
		{
			qWarning().noquote() << "Parse error at line" << lineNumber << "in" << QDir::toNativeSeparators(commonNameFile)
					     << " - record does not match record pattern";
			qWarning().noquote() << "Problematic record:" << record;
			continue;
		}
		else
		{
			// The record is the right format.  Extract the fields
			bool ok;
			StarId hip = recMatch.captured(1).toULongLong(&ok);
			if (!ok)
			{
				qWarning().noquote() << "Parse error at line" << lineNumber << "in" << QDir::toNativeSeparators(commonNameFile)
						     << " - failed to convert " << recMatch.captured(1) << "to a number";
				continue;
			}
			QString englishCommonName = recMatch.captured(2).trimmed();
			if (englishCommonName.isEmpty())
			{
				qWarning().noquote() << "Parse error at line" << lineNumber << "in" << QDir::toNativeSeparators(commonNameFile)
						     << " - empty name field";
				continue;
			}

			const QString englishNameCap = englishCommonName.toUpper();
			commonNames.byHIP[hip] = englishCommonName;
			commonNames.hipByName[englishNameCap] = hip;

			QString reference = recMatch.captured(3).trimmed();
			if (!reference.isEmpty())
			{
				if (referenceMap.contains(hip))
					referenceMap[hip] = referenceMap[hip].append("," + reference);
				else
					referenceMap[hip] = reference;
			}

			readOk++;
		}
	}
	cnFile.close();

	qInfo().noquote() << "Loaded" << readOk << "/" << totalRecords << "common star names";
	return commonNames;
}

// Identify a star HIP/Gaia StarId from its common name and the commonnames list.
// @param data the JSON array assigned to the "NAME commonName" entry of the current skyculture's index.json
// @param commonName the name given in the common_names entry in the current skyculture's index.json
// @param commonNamesIndexToSearchWhileLoading the part of CommonNames that provides HIPO for a given name.
void StarMgr::loadCultureSpecificNameForNamedObject(const QJsonArray& data, const QString& commonName,
                                                    const QMap<QString, int>& commonNamesIndexToSearchWhileLoading,
                                                    const QSet<int> &excludedRefs)
{
	const StelTranslator& trans = StelApp::getInstance().getLocaleMgr().getSkyTranslator();

	const QString commonNameUpper=commonName.toUpper();
	if (!commonNamesIndexToSearchWhileLoading.contains(commonNameUpper))
	{
		// This may actually not even be a star, so we shouldn't emit any warning, just return
		return;
	}
	const int HIP = commonNamesIndexToSearchWhileLoading.value(commonNameUpper);

	for (const QJsonValue& entry : data)
	{
		// See if we have configured unwanted references. We can only attempt to exclude entries which actually have references.
		QVariantList refsVariants=entry["references"].toArray().toVariantList();
		if (!refsVariants.isEmpty())
		{
			QSet<int> refs;
			foreach(const QVariant &v, refsVariants) {
			    refs << v.value<int>();
			}
			if (refs.subtract(excludedRefs).isEmpty())
				continue;
		}

		StelObject::CulturalName cName {
			entry["native"].toString(),
			entry["pronounce"].toString(),
			trans.qTranslateStarPronounce(entry["pronounce"].toString()),
			entry["transliteration"].toString(),
			entry["english"].toString(),
			trans.qTranslateStar(entry["english"].toString()),
			entry["IPA"].toString(),
			QString(),
			QString(),
			StelObject::CulturalNameSpecial::None
		};
		QString byname=entry["byname"].toString();
		if (!byname.isEmpty())
		{
			cName.byname = byname;
		}

		//if (culturalNamesMap.contains(HIP))
		//	qInfo() << "Adding additional cultural name for HIP" << HIP << ":" <<  cName.native << "/" << cName.pronounceI18n << "/" << cName.translated;
		culturalNamesMap.insert(HIP, cName); // add as possibly multiple entry to HIP.
		if (!cName.native.isEmpty())
			culturalNamesUppercaseIndex.insert(cName.native.toUpper(), HIP);
		if (!cName.pronounceI18n.isEmpty())
			culturalNamesUppercaseIndex.insert(cName.pronounceI18n.toUpper(), HIP);
		if (!cName.transliteration.isEmpty())
			culturalNamesUppercaseIndex.insert(cName.transliteration.toUpper(), HIP);
		if (!cName.translatedI18n.isEmpty())
			culturalNamesUppercaseIndex.insert(cName.translatedI18n.toUpper(), HIP);
	}
}

// data: the array containing one or more name dicts
void StarMgr::loadCultureSpecificNameForStar(const QJsonArray& data, const StarId HIP, const QSet<int> &excludedRefs)
{
	const StelTranslator& trans = StelApp::getInstance().getLocaleMgr().getSkyTranslator();

	for (const QJsonValue& entry : data)
	{
		// See if we have configured unwanted references. We can only attempt to exclude entries which actually have references.
		QVariantList refsVariants=entry["references"].toArray().toVariantList();
		if (!refsVariants.isEmpty())
		{
			QSet<int> refs;
			foreach(const QVariant &v, refsVariants) {
			    refs << v.value<int>();
			}
			//qInfo() << "Star" << entry["native"].toString() << "has refs" << refs;
			if (refs.subtract(excludedRefs).isEmpty())
			{
				//qInfo() << "Star name" << entry["native"].toString() << "has lost support. Skipping.";
				continue;
			}
			//else
			//	qInfo() << "Star" << entry["native"].toString() << "still has refs" << refs.subtract(excludedRefs);
		}

		StelObject::CulturalName cName{entry["native"].toString(), entry["pronounce"].toString(), trans.qTranslateStar(entry["pronounce"].toString()),
					entry["transliteration"].toString(), entry["english"].toString(), trans.qTranslateStar(entry["english"].toString()), entry["IPA"].toString()};
		QString byname=entry["byname"].toString();
		if (!byname.isEmpty())
		{
			cName.byname=byname;
			cName.bynameI18n=trans.qTranslateStar(byname);
		}
		//if (culturalNamesMap.contains(HIP))
		//	qInfo() << "Adding additional cultural name for HIP" << HIP << ":" <<  cName.native << "/" << cName.pronounceI18n << "/" << cName.translated << "/" << cName.translatedI18n;
		culturalNamesMap.insert(HIP, cName); // add as possibly multiple entry to HIP.
		if (!cName.native.isEmpty())
			culturalNamesUppercaseIndex.insert(cName.native.toUpper(), HIP);
		if (!cName.pronounceI18n.isEmpty())
			culturalNamesUppercaseIndex.insert(cName.pronounceI18n.toUpper(), HIP);
		if (!cName.transliteration.isEmpty())
			culturalNamesUppercaseIndex.insert(cName.transliteration.toUpper(), HIP);
		if (!cName.translatedI18n.isEmpty())
			culturalNamesUppercaseIndex.insert(cName.translatedI18n.toUpper(), HIP);
	}
	//qInfo() << "Skyculture has " << culturalNamesMap.size() << "entries, index has" << culturalNamesIndex.size();
}

void StarMgr::loadCultureSpecificNames(const QJsonObject& data, const QMap<QString, int>& commonNamesIndexToSearchWhileLoading, const QSet<int> &excludedRefs)
{
	for (auto it = data.begin(); it != data.end(); ++it)
	{
		const auto key = it.key();
		// Let's allow Hipparcos and Gaia designations only
		if (key.startsWith("HIP "))
		{
			loadCultureSpecificNameForStar(it.value().toArray(), key.mid(4).toUInt(), excludedRefs);
		}
		else if (key.startsWith("Gaia DR3 "))
		{
			loadCultureSpecificNameForStar(it.value().toArray(), key.mid(9).toULongLong(), excludedRefs);
		}
		else if (key.startsWith("NAME "))
		{
			loadCultureSpecificNameForNamedObject(it.value().toArray(), key.mid(5), commonNamesIndexToSearchWhileLoading, excludedRefs);
		}
	}
}

// Load scientific designations from file
void StarMgr::loadSciDesignations(const QString& sciNameFile, QHash<StarId, QString>&map, QHash<QString, StarId>&index)
{
	map.clear();
	index.clear();
	qInfo().noquote() << "Loading scientific star designations from" << QDir::toNativeSeparators(sciNameFile);

	QFile snFile(sciNameFile);
	if (!snFile.open(QIODevice::ReadOnly | QIODevice::Text))
	{
		qWarning().noquote() << "Could not open" << QDir::toNativeSeparators(sciNameFile);
		return;
	}
	const QStringList& allRecords = QString::fromUtf8(snFile.readAll()).split('\n');
	snFile.close();

	int readOk=0;
	int totalRecords=0;
	int lineNumber=0;
	// record structure is delimited with a | character. Example record strings:
	// " 10819|c_And"
	// "113726|1_And"
	for (const QString& record : allRecords)
	{
		++lineNumber;
		// skip comments and empty lines
		if (record.startsWith("//") || record.startsWith("#") || record.isEmpty())
			continue;

		++totalRecords;
		const QStringList& fields = record.split('|');
		if (fields.size()!=2)
		{
			qWarning().noquote() << "Parse error at line" << lineNumber << "in" << QDir::toNativeSeparators(sciNameFile)
					     << " - record does not match record pattern. Skipping line.";
			continue;
		}
		else
		{
			// The record is the right format.  Extract the fields
			bool ok;
			StarId hip = fields.at(0).toLongLong(&ok);
			if (!ok)
			{
				qWarning().noquote() << "Parse error at line" << lineNumber << "in" << QDir::toNativeSeparators(sciNameFile)
						     << " - failed to convert " << fields.at(0) << "to a number";
				continue;
			}

			QString sci_name = fields.at(1).trimmed();
			if (sci_name.isEmpty())
			{
				qWarning().noquote() << "Parse error at line" << lineNumber << "in" << QDir::toNativeSeparators(sciNameFile)
						     << " - empty name field";
				continue;
			}

			sci_name.replace('_',' ');
			// Don't set the main sci name if it's already set - it's additional sci name
			if (map.contains(hip))
			{
				map[hip].append(" - " + sci_name);
			}
			else
				map.insert(hip, sci_name);
			index[sci_name] = hip;

			++readOk;
		}
	}
	qInfo().noquote() << "Loaded" << readOk << "/" << totalRecords << "scientific designations";
}

// Load GCVS from file
void StarMgr::loadGcvs(const QString& GcvsFileName)
{
	varStarsMap.clear();
	varStarsIndex.clear();

	qInfo().noquote() << "Loading variable stars data from" << QDir::toNativeSeparators(GcvsFileName);

	QFile vsFile(GcvsFileName);
	if (!vsFile.open(QIODevice::ReadOnly))
	{
		qDebug().noquote() << "Cannot open file" << QDir::toNativeSeparators(GcvsFileName);
		return;
	}
	QByteArray data = StelUtils::uncompress(vsFile);
	vsFile.close();
	//check if decompressing was successful
	if(data.isEmpty())
	{
		qDebug().noquote() << "Could not decompress file" << QDir::toNativeSeparators(GcvsFileName);
		return;
	}
	//create and open a QBuffer for reading
	QBuffer buf(&data);
	buf.open(QIODevice::ReadOnly);

	int readOk=0;
	int totalRecords=0;
	// Version of GCVS catalog
	static const QRegularExpression versionRx("\\s*Version:\\s*([\\d\\-\\.]+)\\s*");

	// record structure is delimited with a tab character.
	while (!buf.atEnd())
	{
		QString record = QString::fromUtf8(buf.readLine());

		// skip comments and empty lines
		if (record.startsWith("//") || record.startsWith("#") || record.isEmpty())
		{
			QRegularExpressionMatch versionMatch=versionRx.match(record);
			if (versionMatch.hasMatch())
				qInfo().noquote() << "[...]" << QString("GCVS %1").arg(versionMatch.captured(1).trimmed());
			continue;
		}

		totalRecords++;
		const QStringList& fields = record.split('\t');

		bool ok;
		StarId hip = fields.at(0).toLongLong(&ok);
		if (!ok)
			continue;

		// Don't set the star if it's already set
		if (varStarsMap.contains(hip))
			continue;

		varstar variableStar;

		variableStar.designation = fields.at(1).trimmed();
		variableStar.vtype = fields.at(2).trimmed();
		variableStar.maxmag = fields.at(3).isEmpty() ? 99.f : fields.at(3).toFloat();
		variableStar.mflag = fields.at(4).toInt();
		variableStar.min1mag = fields.at(5).isEmpty() ? 99.f : fields.at(5).toFloat();
		variableStar.min2mag = fields.at(6).isEmpty() ? 99.f : fields.at(6).toFloat();
		variableStar.photosys = fields.at(7).trimmed();
		variableStar.epoch = fields.at(8).toDouble();
		variableStar.period = fields.at(9).toDouble();
		variableStar.Mm = fields.at(10).toInt();
		variableStar.stype = fields.at(11).trimmed();

		varStarsMap[hip] = variableStar;
		varStarsIndex[variableStar.designation.toUpper()] = hip;
		++readOk;
	}

	buf.close();
	qInfo().noquote() << "Loaded" << readOk << "/" << totalRecords << "variable stars";
}

// Load WDS from file
void StarMgr::loadWds(const QString& WdsFileName)
{
	wdsStarsMap.clear();
	wdsStarsIndex.clear();

	qInfo().noquote() << "Loading double stars from" << QDir::toNativeSeparators(WdsFileName);
	QFile dsFile(WdsFileName);
	if (!dsFile.open(QIODevice::ReadOnly | QIODevice::Text))
	{
		qWarning().noquote() << "Could not open" << QDir::toNativeSeparators(WdsFileName);
		return;
	}
	const QStringList& allRecords = QString::fromUtf8(dsFile.readAll()).split('\n');
	dsFile.close();

	int readOk=0;
	int totalRecords=0;
	int lineNumber=0;

	// record structure is delimited with a tab character.
	for (const auto& record : allRecords)
	{
		++lineNumber;
		// skip comments and empty lines
		if (record.startsWith("//") || record.startsWith("#") || record.isEmpty())
			continue;

		++totalRecords;
		const QStringList& fields = record.split('\t');

		bool ok;
		StarId hip = fields.at(0).toLongLong(&ok);
		if (!ok)
		{
			qWarning() << "Parse error at line" << lineNumber << "in" << QDir::toNativeSeparators(WdsFileName)
				   << " - failed to convert " << fields.at(0) << "to a number";
			continue;
		}

		// Don't set the star if it's already set
		if (wdsStarsMap.contains(hip))
		{
			qWarning() << "HIP" << hip << "already processed. Ignoring record:" << record;
			continue;
		}

		wds doubleStar = {fields.at(1).trimmed(), fields.at(2).toInt(), fields.at(3).toFloat(),fields.at(4).toFloat()};
		wdsStarsMap[hip] = doubleStar;
		wdsStarsIndex[QString("WDS J%1").arg(doubleStar.designation.toUpper())] = hip;
		++readOk;
	}

	qInfo().noquote() << "Loaded" << readOk << "/" << totalRecords << "double stars";
}

// Load cross-identification data from file
void StarMgr::loadCrossIdentificationData(const QString& crossIdFile)
{
	crossIdMap.clear();
	saoStarsIndex.clear();	
	hdStarsIndex.clear();	
	hrStarsIndex.clear();

	qInfo().noquote() << "Loading cross-identification data from" << QDir::toNativeSeparators(crossIdFile);
	QFile ciFile(crossIdFile);
	if (!ciFile.open(QIODevice::ReadOnly))
	{
		qWarning().noquote() << "Could not open" << QDir::toNativeSeparators(crossIdFile);
		return;
	}

	QDataStream in(&ciFile);
	in.setByteOrder(QDataStream::LittleEndian);

	crossid crossIdData;

	int readOk = 0;
	int totalRecords = 0;
	StarId hip;
	unsigned char component;
	int sao, hd, hr;
	QString hipstar;
	quint64 hipTemp;

	while (!in.atEnd())
	{
		++totalRecords;

		in >> hipTemp >> component >> sao >> hd >> hr;
		hip = static_cast<StarId>(hipTemp);

		if (in.status() != QDataStream::Ok)
		{
			qWarning().noquote() << "Parse error in" << QDir::toNativeSeparators(crossIdFile)
						 << " - failed to read data";
			break;
		}

		hipstar = QString("%1%2").arg(hip).arg(component == 0 ? QString() : QString(QChar('A' + component - 1)));
		crossIdData.sao = sao;
		crossIdData.hd = hd;
		crossIdData.hr = hr;

		crossIdMap[hipstar] = crossIdData;
		if (crossIdData.sao > 0)
			saoStarsIndex[crossIdData.sao] = hip;
		if (crossIdData.hd > 0)
			hdStarsIndex[crossIdData.hd] = hip;
		if (crossIdData.hr > 0)
			hrStarsIndex[crossIdData.hr] = hip;

		++readOk;
	}

	ciFile.close();
	qInfo().noquote() << "Loaded" << readOk << "/" << totalRecords << "cross-identification data records for stars";
}

// load binary system orbital parameters data
void StarMgr::loadBinaryOrbitalData(const QString& orbitalParamFile)
{
	qInfo().noquote() << "Loading orbital parameters data for binary system from" << QDir::toNativeSeparators(orbitalParamFile);
	QFile opFile(orbitalParamFile);
	if (!opFile.open(QIODevice::ReadOnly | QIODevice::Text))
	{
		qWarning().noquote() << "Could not open" << QDir::toNativeSeparators(orbitalParamFile);
		return;
	}
	const QStringList& allRecords = QString::fromUtf8(opFile.readAll()).split('\n');
	opFile.close();

	binaryorbitstar orbitalData;

	int readOk=0;
	int totalRecords=0;
	int lineNumber=0;
	StarId hip;
	for (const auto& record : allRecords)
	{
		++lineNumber;
		// skip comments and empty lines
		if (record.startsWith("//") || record.startsWith("#") || record.isEmpty())
			continue;

		++totalRecords;
		const QStringList& fields = record.split('\t');
		if (fields.size()!=18)
		{
			qWarning().noquote() << "Parse error at line" << lineNumber << "in" << QDir::toNativeSeparators(orbitalParamFile)
					     << " - record does not match record pattern";
			continue;
		}
		else
		{
			// The record is the right format.  Extract the fields
			bool ok, allOK=true;
			orbitalData.binary_period    = fields.at(2).toDouble(&ok);  allOK &= ok;
			orbitalData.eccentricity     = fields.at(3).toFloat(&ok);   allOK &= ok;
			orbitalData.inclination      = fields.at(4).toFloat(&ok);   allOK &= ok;
			orbitalData.big_omega        = fields.at(5).toFloat(&ok);   allOK &= ok;
			orbitalData.small_omega      = fields.at(6).toFloat(&ok);   allOK &= ok;
			orbitalData.periastron_epoch = fields.at(7).toDouble(&ok);  allOK &= ok;
			orbitalData.semi_major       = fields.at(8).toDouble(&ok);  allOK &= ok;
			orbitalData.bary_distance    = fields.at(9).toDouble(&ok);  allOK &= ok;
			orbitalData.data_epoch       = fields.at(10).toDouble(&ok); allOK &= ok;
			orbitalData.bary_ra          = fields.at(11).toDouble(&ok); allOK &= ok;
			orbitalData.bary_dec         = fields.at(12).toDouble(&ok); allOK &= ok;
			orbitalData.bary_rv          = fields.at(13).toDouble(&ok); allOK &= ok;
			orbitalData.bary_pmra        = fields.at(14).toDouble(&ok); allOK &= ok;
			orbitalData.bary_pmdec       = fields.at(15).toDouble(&ok); allOK &= ok;
			orbitalData.primary_mass     = fields.at(16).toFloat(&ok);  allOK &= ok;
			orbitalData.secondary_mass   = fields.at(17).toFloat(&ok);  allOK &= ok;
			// do primary star
			hip = fields.at(0).toLongLong(&ok); allOK &= ok;
			orbitalData.hip = hip;
			orbitalData.primary = true;
			binaryOrbitStarMap[hip] = orbitalData;
			// do secondary star
			hip = fields.at(1).toLongLong(&ok); allOK &= ok;
			orbitalData.hip = hip;
			orbitalData.primary = false;
			binaryOrbitStarMap[hip] = orbitalData;

			if (!allOK)
			{
				qWarning().noquote() << "Parse error at line" << lineNumber << "in" << QDir::toNativeSeparators(orbitalParamFile)
						     << " - failed to convert " << fields.at(0) << "to a number";
				continue;
			}
			++readOk;
		}
	}

	qInfo().noquote() << "Loaded" << readOk << "/" << totalRecords << "orbital parameters data for binary system";
}

int StarMgr::getMaxSearchLevel() const
{
	int rval = -1;
	for (const auto* z : gridLevels)
	{
		const float mag_min = 0.001f*z->mag_min;
		RCMag rcmag;
		if (StelApp::getInstance().getCore()->getSkyDrawer()->computeRCMag(mag_min, &rcmag)==false)
			break;
		rval = z->level;
	}
	return rval;
}


// Draw all the stars
void StarMgr::draw(StelCore* core)
{
	const StelProjectorP prj = core->getProjection(StelCore::FrameJ2000);
	StelSkyDrawer* skyDrawer = core->getSkyDrawer();
	// If stars are turned off don't waste time below
	// projecting all stars just to draw disembodied labels
	if (!static_cast<bool>(starsFader.getInterstate()))
		return;

	static StelSkyCultureMgr* scMgr = GETSTELMODULE(StelSkyCultureMgr);
	const bool currentSkycultureUsesCommonStarnames=scMgr->getFlagOverrideUseCommonNames() ||
							scMgr->currentSkycultureUsesCommonNames();

	int maxSearchLevel = getMaxSearchLevel();
	double margin = 0.;  // pixel margin to be applied to viewport convex polygon
	if (core->getSkyDrawer()->getFlagHasAtmosphere())
	{
		// Saemundsson's inversion formula for atmospheric refraction is not exact, so need some padding in terms of arcseconds
		margin = 30000. * MAS2RAD * prj->getPixelPerRadAtCenter();  // 0.5 arcmin
	}
	
	QVector<SphericalCap> viewportCaps = prj->getViewportConvexPolygon(margin, margin)->getBoundingSphericalCaps();
	viewportCaps.append(core->getVisibleSkyArea());

	// prepare for aberration: Explan. Suppl. 2013, (7.38)
	const bool withAberration=core->getUseAberration();
	Vec3d vel(0.);
	if (withAberration)
	{
		vel = core->getAberrationVec(core->getJDE());
	}

	const GeodesicSearchResult* geodesic_search_result = core->getGeodesicGrid(maxSearchLevel)->search(viewportCaps, maxSearchLevel, vel);

	// Set temporary static variable for optimization
	const float names_brightness = labelsFader.getInterstate() * starsFader.getInterstate();

	// Prepare openGL for drawing many stars
	StelPainter sPainter(prj);
	QFont font=QGuiApplication::font();
	font.setPixelSize(fontSize);
	sPainter.setFont(font);

	skyDrawer->preDrawPointSource(&sPainter);

	// Prepare a table for storing precomputed RCMag for all ZoneArrays
	RCMag rcmag_table[RCMAG_TABLE_SIZE];
	const float starStreakScale = core->getFlagClearSky()? 1.0f:0.6f;
	
	// Draw all the stars of all the selected zones
	for (const auto* z : std::as_const(gridLevels))
	{
		int limitMagIndex=RCMAG_TABLE_SIZE;
		// overshoot by 7 mag because some stars (like HIP 16757) can get brighter than its catalogs min magnitude
		const float mag_min = 0.001f*z->mag_min - 7.f;
		for (int i=0;i<RCMAG_TABLE_SIZE;++i)
		{
			const float mag = mag_min+0.05*i;  // 0.05 mag MagStepIncrement
			if (skyDrawer->computeRCMag(mag, &rcmag_table[i])==false)
			{
				if (i==0)
					goto exit_loop;
				
				// The last magnitude at which the star is visible
				limitMagIndex = i-1;
				
				// We reached the point where stars are not visible anymore
				// Fill the rest of the table with zero and leave.
				for (;i<RCMAG_TABLE_SIZE;++i)
				{
					rcmag_table[i].luminance=0;
					rcmag_table[i].radius=0;
				}
				break;
			}
			rcmag_table[i].radius *= starsFader.getInterstate() * starStreakScale;
			rcmag_table[i].luminance *= starStreakScale;
		}
		lastMaxSearchLevel = z->level;

		int maxMagStarName = 0;
		if (labelsFader.getInterstate()>0.f)
		{
			// Adapt magnitude limit of the stars labels according to FOV and labelsAmount
			float maxMag = (skyDrawer->getLimitMagnitude()-6.5f)*0.7f+(static_cast<float>(labelsAmount)*1.2f)-2.f;
			int x = static_cast<int>((maxMag-mag_min)/0.05);  // 0.05 mag MagStepIncrement
			if (x > 0)
				maxMagStarName = x;
		}
		int zone;
		double withParallax = core->getUseParallax() * core->getParallaxFactor();
		Vec3d diffPos(0., 0., 0.);
		if (withParallax) {
			diffPos = core->getParallaxDiff(core->getJDE());
		}
		for (GeodesicSearchInsideIterator it1(*geodesic_search_result,z->level);(zone = it1.next()) >= 0;)
			z->draw(&sPainter, zone, true, rcmag_table, limitMagIndex, core, maxMagStarName, names_brightness, viewportCaps, withAberration, vel, withParallax, diffPos, currentSkycultureUsesCommonStarnames);
		for (GeodesicSearchBorderIterator it1(*geodesic_search_result,z->level);(zone = it1.next()) >= 0;)
			z->draw(&sPainter, zone, false, rcmag_table, limitMagIndex, core, maxMagStarName,names_brightness, viewportCaps, withAberration, vel, withParallax, diffPos, currentSkycultureUsesCommonStarnames);
		// always check the last zone because it is a global zone
		z->draw(&sPainter, (20<<(z->level<<1)), false, rcmag_table, limitMagIndex, core, maxMagStarName, names_brightness, viewportCaps, withAberration, vel, withParallax, diffPos, currentSkycultureUsesCommonStarnames);
	}
	exit_loop:

	// Finish drawing many stars
	skyDrawer->postDrawPointSource(&sPainter);

	if (objectMgr->getFlagSelectedObjectPointer())
		drawPointer(sPainter, core);
}


// Return a QList containing the stars located
// inside the limFov circle around position vv (in J2000 frame without aberration)
QList<StelObjectP > StarMgr::searchAround(const Vec3d& vv, double limFov, const StelCore* core) const
{
	QList<StelObjectP > result;
	if (!getFlagStars())
		return result;

	Vec3d v(vv);
	v.normalize();

	// find any vectors h0 and h1 (length 1), so that h0*v=h1*v=h0*h1=0
	int i;
	{
		const double a0 = fabs(v[0]);
		const double a1 = fabs(v[1]);
		const double a2 = fabs(v[2]);
		if (a0 <= a1)
		{
			if (a0 <= a2) i = 0;
			else i = 2;
		} else
		{
			if (a1 <= a2) i = 1;
			else i = 2;
		}
	}
	Vec3d h0(0.0,0.0,0.0);
	h0[i] = 1.0;
	Vec3d h1 = h0 ^ v;
	h1.normalize();
	h0 = h1 ^ v;
	h0.normalize();

	// Now we have h0*v=h1*v=h0*h1=0.
	// Construct a region with 4 corners e0,e1,e2,e3 inside which all desired stars must be:
	double f = 1.4142136 * tan(limFov * M_PI_180);
	h0 *= f;
	h1 *= f;
	Vec3d e0 = v + h0;
	Vec3d e1 = v + h1;
	Vec3d e2 = v - h0;
	Vec3d e3 = v - h1;
	f = 1.0/e0.norm();
	e0 *= f;
	e1 *= f;
	e2 *= f;
	e3 *= f;
	// Search the triangles
	SphericalConvexPolygon c(e3, e2, e2, e0);
	Vec3d vel(0.);
	const GeodesicSearchResult* geodesic_search_result = core->getGeodesicGrid(lastMaxSearchLevel)->search(c.getBoundingSphericalCaps(),lastMaxSearchLevel,vel);

	double withParallax = core->getUseParallax() * core->getParallaxFactor();
	Vec3d diffPos(0., 0., 0.);
	if (withParallax) {
		diffPos = core->getParallaxDiff(core->getJDE());
	}

	// Iterate over the stars inside the triangles
	f = cos(limFov * M_PI/180.);
	for (auto* z : gridLevels)
	{
		//qDebug() << "search inside(" << it->first << "):";
		int zone;
		for (GeodesicSearchInsideIterator it1(*geodesic_search_result,z->level);(zone = it1.next()) >= 0;)
		{
			z->searchAround(core, zone, v, withParallax, diffPos, f, result);
			//qDebug() << " " << zone;
		}
		//qDebug() << StelUtils::getEndLineChar() << "search border(" << it->first << "):";
		for (GeodesicSearchBorderIterator it1(*geodesic_search_result,z->level); (zone = it1.next()) >= 0;)
		{
			z->searchAround(core, zone, v, withParallax, diffPos, f, result);
			//qDebug() << " " << zone;
		}
		// always search the last zone because it is a global zone
		z->searchAround(core, (20<<(z->level<<1)), v, withParallax, diffPos, f, result);
	}
	return result;
}

// Return a QList containing the stars located within region (in J2000 frame without aberration)
// Debugging info is available in a debug build. The reason for the minimum opening angle in StelCore::getGeodesicGrid() is still a bit unclear.
QList<StelObjectP > StarMgr::searchWithin(const SphericalRegionP region, const StelCore* core, const bool hipOnly, const float maxMag) const
{
	QList<StelObjectP> result;
	if (!getFlagStars())
		return result;

	// For unidentified reasons, the geodesic search result is empty when the cap used in search (below) has d>0.83.
	QVector<SphericalCap> caps=region->getBoundingSphericalCaps();
	QVector<SphericalCap> largerCaps;
	foreach (auto &cap, caps)
	{
#ifndef NDEBUG
		qDebug() << "Cap: " << cap.n << cap.d;
#endif
		largerCaps.append(SphericalCap(cap.n, qMin(cap.d, 0.75))); // 0.83 seemed still too small, unclear why. 0.75 seems to work.
	}
	// prepare for aberration: Explan. Suppl. 2013, (7.38)
	const bool withAberration=core->getUseAberration();
	Vec3d vel(0.);
	if (withAberration)
	{
		vel = core->getAberrationVec(core->getJDE());
	}
	const GeodesicSearchResult* geodesic_search_result = core->getGeodesicGrid(maxGeodesicGridLevel)->search(largerCaps,maxGeodesicGridLevel,vel);

#ifndef NDEBUG
	// Just some temporary debug output.
	geodesic_search_result->print();
#endif

#ifndef NDEBUG
	qDebug() << "We have" << gridLevels.count() << " ZoneArrays in gridLevels at maxGeodesicGridLevel:" << maxGeodesicGridLevel;
#endif
	// Draw all the stars of all the selected zones
	for (const  auto* z : std::as_const(gridLevels))
	{
		if (hipOnly && z->level>3) // There are no hip numbers after level 3.
		{
#ifndef NDEBUG
			qDebug() << "StarMgr::searchWithin(): Skip ZoneArray with level" << z->level << "(" << z->fname << ")";
#endif
			continue;
		}
#ifndef NDEBUG
		qDebug() << "Z level=" << z->level << "mag_min=" << z->mag_min;
#endif
		int zone;
		double withParallax = core->getUseParallax() * core->getParallaxFactor();
		Vec3d diffPos(0., 0., 0.);
		if (withParallax) {
			diffPos = core->getParallaxDiff(core->getJDE());
		}

		for (GeodesicSearchInsideIterator it1(*geodesic_search_result,z->level);(zone = it1.next()) >= 0;)
		{
#ifndef NDEBUG
			qDebug() << "Inside: Zone z->fname:" << z->fname << "Level z=" << z->level << "zone=" << zone;
#endif
			z->searchWithin(core, zone, region, withParallax, diffPos, hipOnly, maxMag, result);
		}
		for (GeodesicSearchBorderIterator it1(*geodesic_search_result,z->level);(zone = it1.next()) >= 0;)
		{
#ifndef NDEBUG
			qDebug() << "Border: Zone z->fname:" << z->fname << "Level z=" << z->level << "zone=" << zone;
#endif
			z->searchWithin(core, zone, region, withParallax, diffPos, hipOnly, maxMag, result);
		}
		// always check the last zone because it is a global zone
#ifndef NDEBUG
		qDebug() << "Global 20<<(z->level<<1)=" << (20<<(z->level<<1));
#endif
		z->searchWithin(core, (20<<(z->level<<1)), region, withParallax, diffPos, hipOnly, maxMag, result);
	}

#ifndef NDEBUG
	qInfo() << "Region contains" << result.length() << "entries";
#endif
	return result;
}



//! Update i18 names from english names according to passed translator.
//! The translation is done using gettext with translated strings defined in translations.h
void StarMgr::updateI18n()
{
	const StelTranslator& trans = StelApp::getInstance().getLocaleMgr().getSkyTranslator();
	commonNamesI18nMap.clear();
	commonNamesI18nUppercaseIndex.clear();
	for (QHash<StarId,QString>::ConstIterator it(commonNamesMap.constBegin());it!=commonNamesMap.constEnd();it++)
	{
		const StarId i = it.key();
		const QString t(trans.qTranslateStar(it.value()));
		commonNamesI18nMap[i] = t;
		commonNamesI18nUppercaseIndex[t.toUpper()] = i;
	}
	culturalNamesUppercaseIndex.clear();
	for (QMultiHash<StarId,StelObject::CulturalName>::iterator it(culturalNamesMap.begin());it!=culturalNamesMap.end();++it)
	{
		StarId HIP=it.key();
		StelObject::CulturalName &cName=it.value();
		cName.pronounceI18n=trans.qTranslateStar(cName.pronounce);
		cName.translatedI18n=trans.qTranslateStar(cName.translated);
		cName.bynameI18n=trans.qTranslateStar(cName.byname);
		it.value() = cName;

		// rebuild index
		if (!cName.native.isEmpty())
			culturalNamesUppercaseIndex.insert(cName.native.toUpper(), HIP);
		if (!cName.pronounceI18n.isEmpty())
			culturalNamesUppercaseIndex.insert(cName.pronounceI18n.toUpper(), HIP);
		if (!cName.transliteration.isEmpty())
			culturalNamesUppercaseIndex.insert(cName.transliteration.toUpper(), HIP);
		if (!cName.translatedI18n.isEmpty())
			culturalNamesUppercaseIndex.insert(cName.translatedI18n.toUpper(), HIP);
	}
}

// Search the star by HP number
StelObjectP StarMgr::searchHP(int hp) const
{
	if (0 < hp && hp <= NR_OF_HIP)
	{
		const Star1 *const s = hipIndex[hp].s;
		if (s)
		{
			const SpecialZoneArray<Star1> *const a = hipIndex[hp].a;
			const SpecialZoneData<Star1> *const z = hipIndex[hp].z;
			return s->createStelObject(a,z);
		}
	}
	return StelObjectP();
}

// Search the star by Gaia source_id
StelObjectP StarMgr::searchGaia(StarId source_id) const
{
	int matched = 0;
	int index = 0;
	// get the level 12 HEALPix index of the source
	int lv12_pix = source_id / 34359738368;
	Vec3d v;
	StelObjectP so;
	healpix_pix2vec(int(pow(2., 12.)), lv12_pix, v.v);  // search which pixel the source is in and turn to coordinates
	Vec3f vf = v.toVec3f();

	// As deep as the deepest catalogue: one which was added while running is deeper than the grid in use
	const StelGeodesicGrid*const grid = StelApp::getInstance().getCore()->getGeodesicGrid(maxGeodesicGridLevel);
	for (const auto* z : gridLevels)
	{
		// search the zone where the source is in
		index = grid->getZoneNumberForPoint(vf, z->level);
		so = z->searchGaiaID(index, source_id, matched);
		if (matched)
			return so;
		
		// then search the global zone 
		so = z->searchGaiaID((20<<(z->level<<1)), source_id, matched);
		if (matched)
			return so;
	}
	return StelObjectP();
}

StelObjectP StarMgr::searchByNameI18n(const QString& nameI18n) const
{
	QString nameI18nUpper = nameI18n.toUpper();

	// Search by I18n common name
	if (commonNamesI18nUppercaseIndex.contains(nameI18nUpper))
		return searchHP(commonNamesI18nUppercaseIndex.value(nameI18nUpper));

	// Search by cultural names? (Any names: native/pronounceI18n/translatedI18n/transliteration
	if (getFlagAdditionalNames() && culturalNamesUppercaseIndex.contains(nameI18nUpper))
	{
		// This only returns the first-found number.
		StarId starId=culturalNamesUppercaseIndex.value(nameI18nUpper);
		return (starId <= NR_OF_HIP ? searchHP(starId) : searchGaia(starId));
	}

	return searchByName(nameI18n);
}

StelObjectP StarMgr::searchByName(const QString& name) const
{
	QString nameUpper = name.toUpper();
	StarId sid;

	// Search by HP number if it's an HP formatted number. The final part (A/B/...) is ignored
	static const QRegularExpression rx("^\\s*(HP|HIP)\\s*(\\d+)\\s*.*$", QRegularExpression::CaseInsensitiveOption);
	QRegularExpressionMatch match=rx.match(nameUpper);
	if (match.hasMatch())
		return searchHP(match.captured(2).toInt());

	// Search by SAO number if it's an SAO formatted number
	static const QRegularExpression rx2("^\\s*(SAO)\\s*(\\d+)\\s*$", QRegularExpression::CaseInsensitiveOption);
	match=rx2.match(nameUpper);
	if (match.hasMatch())
	{
		const int saoIndex=match.captured(2).toInt();
		if (saoStarsIndex.contains(saoIndex))
		{
			sid = saoStarsIndex.value(saoIndex);
			return (sid <= NR_OF_HIP) ? searchHP(sid) : searchGaia(sid);
		}
	}

	// Search by HD number if it's an HD formatted number
	static const QRegularExpression rx3("^\\s*(HD)\\s*(\\d+)\\s*$", QRegularExpression::CaseInsensitiveOption);
	match=rx3.match(nameUpper);
	if (match.hasMatch())
	{
		const int hdIndex=match.captured(2).toInt();
		if (hdStarsIndex.contains(hdIndex))
		{
			sid = hdStarsIndex.value(hdIndex);
			return (sid <= NR_OF_HIP) ? searchHP(sid) : searchGaia(sid);
		}
	}

	// Search by HR number if it's an HR formatted number
	static const QRegularExpression rx4("^\\s*(HR)\\s*(\\d+)\\s*$", QRegularExpression::CaseInsensitiveOption);
	match=rx4.match(nameUpper);
	if (match.hasMatch())
	{
		const int hrIndex=match.captured(2).toInt();
		if (hrStarsIndex.contains(hrIndex))
		{
			sid = hrStarsIndex.value(hrIndex);
			return (sid <= NR_OF_HIP) ? searchHP(sid) : searchGaia(sid);
		}
	}

	// Search by Gaia number if it's an Gaia formatted number.
	static const QRegularExpression rx5("^\\s*(Gaia DR3)\\s*(\\d+)\\s*.*$", QRegularExpression::CaseInsensitiveOption);
	match=rx5.match(nameUpper);
	if (match.hasMatch())
		return searchGaia(match.captured(2).toLongLong());

	// Search by English common name
	if (commonNamesUppercaseIndex.contains(nameUpper))
	{
		sid = commonNamesUppercaseIndex.value(nameUpper);
		return (sid <= NR_OF_HIP) ? searchHP(sid) : searchGaia(sid);
	}

	if (getFlagAdditionalNames())
	{
		if (culturalNamesUppercaseIndex.contains(nameUpper))
		{
			// This only returns the first-found number.
			sid=culturalNamesUppercaseIndex.value(nameUpper);
			return (sid <= NR_OF_HIP ? searchHP(sid) : searchGaia(sid));
		}
	}

	// Search by scientific name
	if (sciDesignationsIndex.contains(name)) // case sensitive!
	{
		sid = sciDesignationsIndex.value(name);
		return (sid <= NR_OF_HIP) ? searchHP(sid) : searchGaia(sid);
	}
	if (sciDesignationsIndex.contains(nameUpper)) // case insensitive!
	{
		sid = sciDesignationsIndex.value(nameUpper);
		return (sid <= NR_OF_HIP) ? searchHP(sid) : searchGaia(sid);
	}

	// Search by scientific name
	if (sciExtraDesignationsIndex.contains(name)) // case sensitive!
	{
		sid = sciExtraDesignationsIndex.value(name);
		return (sid <= NR_OF_HIP) ? searchHP(sid) : searchGaia(sid);
	}
	if (sciExtraDesignationsIndex.contains(nameUpper)) // case insensitive!
	{
		sid = sciExtraDesignationsIndex.value(nameUpper);
		return (sid <= NR_OF_HIP) ? searchHP(sid) : searchGaia(sid);
	}

	// Search by GCVS name
	if (varStarsIndex.contains(nameUpper))
	{
		sid = varStarsIndex.value(nameUpper);
		return (sid <= NR_OF_HIP) ? searchHP(sid) : searchGaia(sid);
	}

	// Search by WDS name
	if (wdsStarsIndex.contains(nameUpper))
	{
		sid = wdsStarsIndex.value(nameUpper);
		return (sid <= NR_OF_HIP) ? searchHP(sid) : searchGaia(sid);
	}

	return StelObjectP();
}

StelObjectP StarMgr::searchByID(const QString &id) const
{
	return searchByName(id);
}

namespace
{
bool isGreekLetterChar(QChar c)
{
	const ushort u = c.unicode();
	return (u >= 0x0391 && u <= 0x03A9) || (u >= 0x03B1 && u <= 0x03C9);
}

bool isAsciiLetter(QChar c)
{
	const ushort u = c.unicode();
	return (u >= 'A' && u <= 'Z') || (u >= 'a' && u <= 'z');
}

bool isAsciiDigit(QChar c)
{
	const ushort u = c.unicode();
	return u >= '0' && u <= '9';
}

bool isDigitsOnly(const QString& text)
{
	for (const QChar c : text)
	{
		if (!isAsciiDigit(c))
			return false;
	}
	return true;
}

bool isLatinDesignationToken(const QString& token)
{
	return !token.isEmpty() && isAsciiLetter(token.at(0)) && isDigitsOnly(token.mid(1));
}

bool isGreekDesignationToken(const QString& token)
{
	return !token.isEmpty() && isGreekLetterChar(token.at(0)) && isDigitsOnly(token.mid(1));
}

QString stripLeadingZeros(const QString& digits)
{
	int i = 0;
	while (i + 1 < digits.size() && digits.at(i) == QLatin1Char('0'))
		++i;
	return digits.mid(i);
}

// An omitted index in the query matches every indexed variant ("θ Ori" matches
// both "θ1 Ori" and "θ2 Ori"); an explicit one has to be equal, ignoring zero
// padding the user may have typed ("alf01 And" == "α1 And").
bool indexMatches(const QString& queryIndex, const QString& nameIndex)
{
	return queryIndex.isEmpty() || stripLeadingZeros(queryIndex) == stripLeadingZeros(nameIndex);
}

QStringList splitDesignationTokens(const QString& text)
{
	// Catalog files use '_' between the tokens; accept it in queries as well.
	QString normalized = text;
	normalized.replace(QLatin1Char('_'), QLatin1Char(' '));
	return normalized.simplified().split(QLatin1Char(' '), SkipEmptyParts);
}

// Index of the constellation abbreviation in a designation such as "α CMa",
// "θ1 Ori" or "γ And B". Component designations carry one extra trailing token
// after the constellation abbreviation.
int constellationTokenIndex(const QStringList& tokens)
{
	if (tokens.size() < 2)
		return -1;
	int idx = tokens.size() - 1;
	if (tokens.at(idx).size() == 1)
		--idx;
	if (idx < 1)
		return -1;
	const QString& constellation = tokens.at(idx);
	if (constellation.size() != 3)
		return -1;
	for (const QChar c : constellation)
	{
		if (!isAsciiLetter(c))
			return -1;
	}
	return idx;
}

// Query tokens together with their Greek-letter interpretation. Built once per
// search so the per-entry matching below does not repeat the tokenization and
// Greek-letter conversion for every designation in the index.
struct DesignationQuery
{
	explicit DesignationQuery(const QString& query)
		: tokens(splitDesignationTokens(query))
	{
		greekForms.reserve(tokens.size());
		for (const QString& token : tokens)
			greekForms.append(StelUtils::getGreekCharByName(token));
	}

	bool hasDesignationAndConstellation() const { return tokens.size() >= 2; }

	QStringList tokens;
	QStringList greekForms;
};

bool designationTokenMatches(const QString& nameToken, const QString& queryToken, const QString& queryGreekForm)
{
	// Greek-letter Bayer designation with an optional index ("α", "θ1").
	// The query may spell the letter as the Greek character itself, as its
	// full English name, as a 3+ letter prefix or as a common abbreviation
	// ("alpha", "alf", "omic", "omicron").
	if (isGreekDesignationToken(nameToken))
	{
		if (!isGreekDesignationToken(queryGreekForm))
			return false;
		if (queryGreekForm.at(0).toLower() != nameToken.at(0).toLower())
			return false;
		return indexMatches(queryGreekForm.mid(1), nameToken.mid(1));
	}

	// Latin-letter Bayer designation with an optional index ("b", "b4").
	if (isLatinDesignationToken(nameToken))
	{
		if (!isLatinDesignationToken(queryToken))
			return false;
		if (queryToken.at(0).toLower() != nameToken.at(0).toLower())
			return false;
		return indexMatches(queryToken.mid(1), nameToken.mid(1));
	}

	// Flamsteed number.
	if (isDigitsOnly(nameToken))
	{
		return isDigitsOnly(queryToken)
			&& stripLeadingZeros(queryToken) == stripLeadingZeros(nameToken);
	}

	// Any other designation token that may be added to name.fab later (for
	// example a Gould designation "82G" or "G.") is matched literally and
	// completely, so an incomplete token such as "82 G" cannot match it.
	return nameToken.compare(queryToken, Qt::CaseInsensitive) == 0;
}

// Decide whether a name.fab designation (or a GCVS Bayer-style designation)
// matches the query. The designation and constellation are separate tokens: a
// query only matches once it provides the complete designation token(s), a
// whitespace separator and at least the start of the constellation
// abbreviation ("α CMa", "alp Ori", "22 And", "82G Eri", "82 G. Eri").
// Queries such as "α", "alp", "22" or "82 G" do not match designations.
bool designationMatchesQuery(const QString& name, const DesignationQuery& query)
{
	if (!query.hasDesignationAndConstellation())
		return false;

	const QStringList nameTokens = splitDesignationTokens(name);
	const int constellationIdx = constellationTokenIndex(nameTokens);
	if (constellationIdx < 1)
		return false;

	const int lastQueryIdx = query.tokens.size() - 1;
	// Every designation token before the constellation has to be supplied.
	if (lastQueryIdx < constellationIdx)
		return false;

	for (int i = 0; i < constellationIdx; ++i)
	{
		if (!designationTokenMatches(nameTokens.at(i), query.tokens.at(i), query.greekForms.at(i)))
			return false;
	}

	// Tokens between the designation and the last token have to be complete
	// (e.g. the "G." of "82 G. Eri"): an incomplete designation must not match.
	for (int i = constellationIdx; i < lastQueryIdx; ++i)
	{
		if (i >= nameTokens.size()
		    || nameTokens.at(i).compare(query.tokens.at(i), Qt::CaseInsensitive) != 0)
			return false;
	}

	// The final token is a prefix of the constellation (or component) token.
	if (lastQueryIdx >= nameTokens.size())
		return false;
	return nameTokens.at(lastQueryIdx).startsWith(query.tokens.at(lastQueryIdx), Qt::CaseInsensitive);
}
}

//! Find and return the list of at most maxNbItem objects auto-completing the passed object name.
QVector<QPair<QString,StelObjectP>> StarMgr::listMatchingObjects(const QString& objPrefix, int maxNbItem, bool useStartOfWords) const
{
	QVector<QPair<QString,StelObjectP>> result;
	if (maxNbItem <= 0 || !getFlagStars())
		return result;

	const QString objPrefixUpper = objPrefix.toUpper();
	bool found;

	// Search for common names
	QHashIterator<QString, StarId> i(commonNamesI18nUppercaseIndex);
	while (i.hasNext())
	{
		i.next();
		if (useStartOfWords && i.key().startsWith(objPrefixUpper))
			found = true;
		else found = (!useStartOfWords && i.key().contains(objPrefixUpper));

		if (found)
		{
			if (maxNbItem<=0)
				break;
			const StarId id = i.value();
			const auto star = id <= NR_OF_HIP ? searchHP(id) : searchGaia(id);
			if(star)
			{
				result.append({getCommonNameI18n(id), star});
				--maxNbItem;
			}
		}
	}

	QHashIterator<QString, StarId> j(commonNamesUppercaseIndex);
	while (j.hasNext())
	{
		j.next();
		if (useStartOfWords && j.key().startsWith(objPrefixUpper))
			found = true;
		else found = (!useStartOfWords && j.key().contains(objPrefixUpper));

		if (found)
		{
			if (maxNbItem<=0)
				break;
			const StarId id = j.value();
			const auto star = id <= NR_OF_HIP ? searchHP(id) : searchGaia(id);
			if(star)
			{
				result.append({getCommonEnglishName(id), star});
				--maxNbItem;
			}
		}
	}

	if (getFlagAdditionalNames())
	{
#if  (QT_VERSION<QT_VERSION_CHECK(6,0,0))
		QMapIterator<QString, StarId>it(culturalNamesUppercaseIndex);
#else
		QMultiMapIterator<QString, StarId>it(culturalNamesUppercaseIndex);
#endif
		while (it.hasNext())
		{
			it.next();
			QString name=it.key();

			if (useStartOfWords && name.startsWith(objPrefixUpper, Qt::CaseInsensitive))
				found = true;
			else found = (!useStartOfWords && name.contains(objPrefixUpper, Qt::CaseInsensitive));

			if (found)
			{
				if (maxNbItem<=0)
					break;

				// We must retrieve the original mixed-case spelling
				const QList<StelObject::CulturalName> cNames=getCulturalNames(it.value());
				QString finalName;
				for (const StelObject::CulturalName &cName: cNames)
				{
					if (!cName.native.compare(name, Qt::CaseInsensitive))
						finalName=cName.native;
					else if (!cName.pronounceI18n.compare(name, Qt::CaseInsensitive))
						finalName=cName.pronounceI18n;
					else if (!cName.transliteration.compare(name, Qt::CaseInsensitive))
						finalName=cName.transliteration;
					else if (!cName.translatedI18n.compare(name, Qt::CaseInsensitive))
						finalName=cName.translatedI18n;
				}
				if (finalName.isEmpty())
				{
					qWarning() << "No original string found for " << name
						   << "(This should not be possible...)";
					finalName=name;
				}

				const StarId id = it.value();
				const auto star = id <= NR_OF_HIP ? searchHP(id) : searchGaia(id);
				if(star)
				{
					result.append({finalName, star});
					--maxNbItem;
				}
			}
		}
	}

	// Prefix matching for the extra designations index (e.g. double star
	// companion names such as "β 860"). Unlike name.fab, these entries are not
	// "designation + constellation", so they keep the regex based matching.
	// need special character escape because many stars have name starting with "*"
	auto designationPattern = [](const QString& prefix)
	{
		// If the first character is a Greek letter, an optional numeric index
		// may follow it ("θ1 Ori", "α2 Cen"). QRegularExpression::escape()
		// also escapes non-ASCII characters, so escape the leading Greek
		// letter separately and insert the optional index right after it
		// (inserting into the escaped string would land between the backslash
		// and the letter).
		if (!prefix.isEmpty() && isGreekLetterChar(prefix.at(0)) &&
		    (prefix.size() == 1 || !prefix.at(1).isDigit()))
		{
			return QRegularExpression::escape(prefix.left(1)) + "\\d*" + QRegularExpression::escape(prefix.mid(1));
		}
		return QRegularExpression::escape(prefix);
	};
	QRegularExpression bayerRegEx(designationPattern(objPrefix));
	QRegularExpression bayerRegExCI(designationPattern(objPrefixUpper),
					QRegularExpression::CaseInsensitiveOption);

	// Inner filter: the index entry matched via the designation pattern, so a
	// name from that entry may carry a Bayer index the query did not spell out.
	auto sciNameMatches = [useStartOfWords](const QString& name, const QString& prefix, const QRegularExpression& rx)
	{
		if (useStartOfWords)
			return name.startsWith(prefix, Qt::CaseInsensitive) || rx.match(name).capturedStart() == 0;
		return name.contains(prefix, Qt::CaseInsensitive) || rx.match(name).hasMatch();
	};

	// A lone Greek letter or a spelling of one ("α", "alp", "alf", "bet") must
	// not act as a prefix for the extra designations index: it would list
	// hundreds of entries such as "β 860". The name.fab index below needs no
	// such guard because designationMatchesQuery() requires a complete
	// designation followed by a constellation.
	const QString trimmedPrefix = objPrefix.trimmed();
	const bool searchExtraDesignations = [&]()
	{
		if (trimmedPrefix.isEmpty() || trimmedPrefix.contains(QLatin1Char(' ')))
			return true;
		int end = trimmedPrefix.size();
		while (end > 0 && trimmedPrefix.at(end - 1).isDigit())
			--end;
		if (end < trimmedPrefix.size())
			return true; // carries an index such as "alf1" or "α1"
		const QString head = trimmedPrefix.left(end);
		if (head.size() == 1 && isGreekLetterChar(head.at(0)))
			return false;
		const QString greek = StelUtils::getGreekCharByName(head);
		return greek == head || greek.size() != 1 || !isGreekLetterChar(greek.at(0));
	}();

	// Search name.fab entries (scientific designations). A designation only
	// identifies a star together with its constellation ("α CMa", "alf Ori",
	// "22 And"), so designationMatchesQuery() checks designation and
	// constellation tokens explicitly instead of using a raw string prefix.
	// sciDesignationsIndex is an unordered QHash, so never stop the scan on a
	// non-matching key; maxNbItem bounds the work instead.
	const DesignationQuery designationQuery(objPrefix);
	if (designationQuery.hasDesignationAndConstellation())
	{
		QHashIterator<QString, StarId> it(sciDesignationsIndex);
		while (it.hasNext())
		{
			it.next();
			if (maxNbItem <= 0)
				break;
			if (!designationMatchesQuery(it.key(), designationQuery))
				continue;
			const StarId id = it.value();
			const auto star = id <= NR_OF_HIP ? searchHP(id) : searchGaia(id);
			if (star)
			{
				result.append({it.key(), star});
				--maxNbItem;
			}
		}
	}

	// The two scans below stop after maxNbItem entries of an unsorted table. Add a completely typed designation
	// first, or it can be missing when many others start with it ("HDS 1", "HDS 10", "HDS 100", ...).
	const auto exactExtra = sciExtraDesignationsIndex.constFind(objPrefix);
	if (searchExtraDesignations && maxNbItem>0 && exactExtra != sciExtraDesignationsIndex.constEnd())
	{
		const StarId id = exactExtra.value();
		const auto star = id <= NR_OF_HIP ? searchHP(id) : searchGaia(id);
		if (star)
		{
			result.append({exactExtra.key(), star});
			--maxNbItem;
		}
	}

	QHashIterator<QString,StarId>ite(sciExtraDesignationsIndex);
	while (searchExtraDesignations && ite.hasNext())
	{
		ite.next();
		if (ite.key().indexOf(bayerRegEx)==0 || ite.key().indexOf(objPrefix)==0)
		{
			if (maxNbItem<=0)
				break;
			const StarId id = ite.value();
			QStringList names = getSciExtraDesignation(id).split(" - ");
			for (const auto &name : std::as_const(names))
			{
				found = sciNameMatches(name, objPrefix, bayerRegExCI);
				if (!found) continue;

				const auto star = id <= NR_OF_HIP ? searchHP(id) : searchGaia(id);
				if(star)
				{
					if (maxNbItem<=0)
						break;
					result.append({name, star});
					--maxNbItem;
				}
			}
		}
	}

	ite.toFront(); // reset
	while (searchExtraDesignations && ite.hasNext())
	{
		ite.next();
		if (ite.key().indexOf(bayerRegExCI)==0 || ite.key().startsWith(objPrefix, Qt::CaseInsensitive))
		{
			if (maxNbItem<=0)
				break;
			const StarId id = ite.value();
			QStringList names = getSciExtraDesignation(id).split(" - ");
			for (const auto &name : std::as_const(names))
			{
				found = sciNameMatches(name, objPrefix, bayerRegExCI);
				if (!found) continue;

				const auto star = id <= NR_OF_HIP ? searchHP(id) : searchGaia(id);
				if(star)
				{
					if (maxNbItem<=0)
						break;
					result.append({name, star});
					--maxNbItem;
				}
			}
		}
	}

	// Search for sci names for var stars. varStarsIndex is an unordered QHash
	// too, so scan all entries rather than stopping at the first non-match.
	// The GCVS catalog also lists Bayer-designated variable stars ("α And");
	// they follow the same designation+constellation rule as name.fab, while
	// other variable star designations ("R Cen") keep the prefix match.
	QHashIterator<QString,StarId>itv(varStarsIndex);
	while (searchExtraDesignations && itv.hasNext())
	{
		itv.next();
		const QString& key = itv.key();
		const bool matches = !key.isEmpty() && isGreekLetterChar(key.at(0))
			? designationMatchesQuery(key, designationQuery)
			: key.startsWith(objPrefixUpper);
		if (matches)
		{
			if (maxNbItem<=0)
				break;
			const StarId id = itv.value();
			const auto star = id <= NR_OF_HIP ? searchHP(id) : searchGaia(id);
			if(star)
			{
				result.append({getGcvsDesignation(itv.value()), star});
				--maxNbItem;
			}
		}
	}

	StarId sid;
	// Add exact Hp catalogue numbers. The final part (A/B/...) is ignored
	static const QRegularExpression hpRx("^(HIP|HP)\\s*(\\d+)\\s*.*$", QRegularExpression::CaseInsensitiveOption);
	QRegularExpressionMatch match=hpRx.match(objPrefixUpper);
	if (match.hasMatch())
	{
		bool ok;
		int hpNum = match.captured(2).toInt(&ok);
		if (ok)
		{
			StelObjectP s = searchHP(hpNum);
			if (s && maxNbItem>0)
			{
				result.append({QString("HIP%1").arg(hpNum), s});
				maxNbItem--;
			}
		}
	}

	// Add exact SAO catalogue numbers
	static const QRegularExpression saoRx("^(SAO)\\s*(\\d+)\\s*$", QRegularExpression::CaseInsensitiveOption);
	match=saoRx.match(objPrefixUpper);
	if (match.hasMatch())
	{
		int saoNum = match.captured(2).toInt();
		if (saoStarsIndex.contains(saoNum))
		{
			sid = saoStarsIndex.value(saoNum);
			StelObjectP s =  (sid <= NR_OF_HIP) ? searchHP(sid) : searchGaia(sid);
			if (s && maxNbItem>0)
			{
				result.append({QString("SAO%1").arg(saoNum), s});
				maxNbItem--;
			}
		}
	}

	// Add exact HD catalogue numbers
	static const QRegularExpression hdRx("^(HD)\\s*(\\d+)\\s*$", QRegularExpression::CaseInsensitiveOption);
	match=hdRx.match(objPrefixUpper);
	if (match.hasMatch())
	{
		int hdNum = match.captured(2).toInt();
		if (hdStarsIndex.contains(hdNum))
		{
			sid = hdStarsIndex.value(hdNum);
			StelObjectP s =  (sid <= NR_OF_HIP) ? searchHP(sid) : searchGaia(sid);
			if (s && maxNbItem>0)
			{
				result.append({QString("HD%1").arg(hdNum), s});
				maxNbItem--;
			}
		}
	}

	// Add exact HR catalogue numbers
	static const QRegularExpression hrRx("^(HR)\\s*(\\d+)\\s*$", QRegularExpression::CaseInsensitiveOption);
	match=hrRx.match(objPrefixUpper);
	if (match.hasMatch())
	{
		int hrNum = match.captured(2).toInt();
		if (hrStarsIndex.contains(hrNum))
		{
			sid = hrStarsIndex.value(hrNum);
			StelObjectP s =  (sid <= NR_OF_HIP) ? searchHP(sid) : searchGaia(sid);
			if (s && maxNbItem>0)
			{
				result.append({QString("HR%1").arg(hrNum), s});
				maxNbItem--;
			}
		}
	}

	// Add exact WDS catalogue numbers
	static const QRegularExpression wdsRx("^(WDS)\\s*(\\S+)\\s*$", QRegularExpression::CaseInsensitiveOption);
	if (wdsRx.match(objPrefixUpper).hasMatch())
	{
		QHashIterator<QString, StarId>wds(wdsStarsIndex);
		while (wds.hasNext())
		{
			wds.next();
			if (wds.key().startsWith(objPrefixUpper))
			{
				if (maxNbItem==0)
					break;
				const StarId id = wds.value();
				const auto star = id <= NR_OF_HIP ? searchHP(id) : searchGaia(id);
				if(star)
				{
					result.append({getWdsDesignation(wds.value()), star});
					--maxNbItem;
				}
			}
		}
	}

	// Add exact Gaia DR3 catalogue numbers.
	static const QRegularExpression gaiaRx("^\\s*(Gaia DR3)\\s*(\\d+)\\s*.*$", QRegularExpression::CaseInsensitiveOption);
	match=gaiaRx.match(objPrefixUpper);
	if (match.hasMatch())
	{
		bool ok;
		StarId gaiaNum = match.captured(2).toLongLong(&ok);
		if (ok)
		{
			StelObjectP s = searchGaia(gaiaNum);
			if (s && maxNbItem>0)
			{
				result.append({QString("Gaia DR3 %1").arg(gaiaNum), s});
				maxNbItem--;
			}
		}
	}

	std::sort(result.begin(), result.end(), [](auto& a, auto& b){ return a.first < b.first; });
	return result;
}

// Set display flag for Stars.
void StarMgr::setFlagStars(bool b)
{
	starsFader=b;
	StelApp::immediateSave("astro/flag_stars", b);
	emit starsDisplayedChanged(b);
}
// Set display flag for Star names (labels).
void StarMgr::setFlagLabels(bool b) {labelsFader=b; StelApp::immediateSave("astro/flag_star_name", b); emit starLabelsDisplayedChanged(b);}
// Set the amount of star labels. The real amount is also proportional with FOV.
// The limit is set in function of the stars magnitude
// @param a the amount between 0 and 10. 0 is no labels, 10 is maximum of labels
void StarMgr::setLabelsAmount(double a)
{
	if(!qFuzzyCompare(a,labelsAmount))
	{
		labelsAmount=a;
		StelApp::immediateSave("stars/labels_amount", a);
		emit labelsAmountChanged(a);
	}
}

// Define font file name and size to use for star names display
void StarMgr::setFontSize(int newFontSize)
{
	fontSize=newFontSize;
}

// Set flag for usage designations of stars for their labels instead common names.
void StarMgr::setDesignationUsage(const bool flag)
{
	if(flagDesignations!=flag)
	{
		flagDesignations=flag;
		StelApp::immediateSave("astro/flag_star_designation_usage", flag);
		emit designationUsageChanged(flag);
	}
}
// Set flag for usage traditional designations of double stars.
void StarMgr::setFlagDblStarsDesignation(const bool flag)
{
	if(flagDblStarsDesignation!=flag)
	{
		flagDblStarsDesignation=flag;
		StelApp::immediateSave("astro/flag_star_designation_dbl", flag);
		emit flagDblStarsDesignationChanged(flag);
	}
}
// Set flag for usage designations of variable stars.
void StarMgr::setFlagVarStarsDesignation(const bool flag)
{
	if(flagVarStarsDesignation!=flag)
	{
		flagVarStarsDesignation=flag;
		StelApp::immediateSave("astro/flag_star_designation_var", flag);
		emit flagVarStarsDesignationChanged(flag);
	}
}
// Set flag for usage Hipparcos catalog designations of stars.
void StarMgr::setFlagHIPDesignation(const bool flag)
{
	if(flagHIPDesignation!=flag)
	{
		flagHIPDesignation=flag;
		StelApp::immediateSave("astro/flag_star_designation_hip", flag);
		emit flagHIPDesignationChanged(flag);
	}
}
// Show additional star names.
void StarMgr::setFlagAdditionalNames(bool flag)
{
	if (flagAdditionalStarNames!=flag)
	{
		flagAdditionalStarNames=flag;
		StelApp::immediateSave("astro/flag_star_additional_names", flag);
		emit flagAdditionalNamesDisplayedChanged(flag);
	}
}

void StarMgr::updateSkyCulture(const StelSkyCulture& skyCulture)
{
	const StelTranslator& trans = StelApp::getInstance().getLocaleMgr().getSkyTranslator();

	const QString commonStarsFileName = StelFileMgr::findFile("skycultures/common_star_names.fab");
	CommonNames commonNames;
	if (commonStarsFileName.isEmpty())
		qWarning() << "Could not load common_star_names.fab";
	else
		commonNames = loadCommonNames(commonStarsFileName);

	QMap<QString, int> commonNamesIndexToSearchWhileLoading = commonNames.hipByName;
	commonNamesMap.clear();
	commonNamesI18nMap.clear();
	commonNamesI18nUppercaseIndex.clear();
	commonNamesUppercaseIndex.clear();
	culturalNamesMap.clear();
	culturalNamesUppercaseIndex.clear();

	static QSettings* conf = StelApp::getInstance().getSettings();
	Q_ASSERT(conf);
	QString exclude=conf->value("SCExcludeReferences/"+skyCulture.id, QString()).toString();
	QSet<int>excludeRefs;
	if (!exclude.isEmpty())
	{
		const QStringList excludeRefStrings = exclude.split(",", SkipEmptyParts);
		//qInfo() << "Skyculture" << skyCulture.id << "configured to exclude references" << excludeRefStrings;
		for (const QString &s: excludeRefStrings)
		{
			bool ok;
			int numRef=s.toInt(&ok); // ok=false for strings e.g. from asterisms
			if (ok)
				excludeRefs.insert(numRef);
		}
		qInfo() << "Skyculture" << skyCulture.id << "configured to exclude references" << excludeRefs;
	}

	if (!skyCulture.names.isEmpty())
		loadCultureSpecificNames(skyCulture.names, commonNamesIndexToSearchWhileLoading, excludeRefs);

	// Load common names (i.e., standardized IAU approved star names). These are used for reference if user includes "Modern" names in the display settings.
	// If a skyculture has set fallbackToInternationalNames, it means the names will be incorporated in the actual skyculture.
	for (auto it = commonNames.hipByName.begin(); it != commonNames.hipByName.end(); ++it)
	{
		const StarId HIP = it.value();
		const QString& englishName = commonNames.byHIP[HIP];
		const QString englishNameUpper = englishName.toUpper();

		const QString& i18nName = trans.qTranslateStar(commonNames.byHIP[HIP]);
		const QString i18nNameUpper = i18nName.toUpper();

		// TODO: Why do we have to reload the commonname* structures? Just load once at program start? Translate if needed, OK.
		if (!commonNamesMap.contains(HIP))
		{
			commonNamesMap[HIP] = englishName;
			commonNamesUppercaseIndex[englishNameUpper] = HIP;
			commonNamesI18nMap[HIP] = i18nName;
			commonNamesI18nUppercaseIndex[i18nNameUpper] = HIP;
		}

		if (skyCulture.fallbackToInternationalNames)
		{
			// Add name from commonNames, but only if not already in list.
			auto starIds=culturalNamesUppercaseIndex.values(englishNameUpper);
			if (!starIds.contains(HIP))
			{
				StelObject::CulturalName cName{englishName, QString(), QString(),
							englishName, englishName, i18nName, QString()};
				//if (culturalNamesMap.contains(HIP))
				//	qInfo() << "Adding additional cultural name for HIP" << HIP << ":" <<  cName.native << "/" << cName.pronounceI18n << "/" << cName.translated << "/" << cName.translatedI18n;
				culturalNamesMap.insert(HIP, cName); // add as possibly multiple entry to HIP.
				if (!cName.native.isEmpty())
					culturalNamesUppercaseIndex.insert(cName.native.toUpper(), HIP);
				if (!cName.translatedI18n.isEmpty())
					culturalNamesUppercaseIndex.insert(cName.translatedI18n.toUpper(), HIP);
			}
		}
	}

	// Turn on sci names/catalog names for modern cultures only
	setFlagSciNames(skyCulture.englishName.contains("modern", Qt::CaseInsensitive));
	updateI18n();
}

void StarMgr::increaseStarsMagnitudeLimit()
{
	static StelCore* core = StelApp::getInstance().getCore();
	core->getSkyDrawer()->setCustomStarMagnitudeLimit(core->getSkyDrawer()->getCustomStarMagnitudeLimit() + 0.1);
}

void StarMgr::reduceStarsMagnitudeLimit()
{
	static StelCore* core = StelApp::getInstance().getCore();
	core->getSkyDrawer()->setCustomStarMagnitudeLimit(core->getSkyDrawer()->getCustomStarMagnitudeLimit() - 0.1);
}

void StarMgr::populateStarsDesignations()
{
	QString filePath;
	filePath = StelFileMgr::findFile("stars/hip_gaia3/name.fab");
	if (filePath.isEmpty())
		qWarning() << "Could not load scientific star names file: stars/hip_gaia3/name.fab";
	else
		loadSciDesignations(filePath, sciDesignationsMap, sciDesignationsIndex);

	filePath = StelFileMgr::findFile("stars/hip_gaia3/extra_name.fab");
	if (filePath.isEmpty())
		qWarning() << "Could not load scientific star extra names file: stars/hip_gaia3/extra_name.fab";
	else
		loadSciDesignations(filePath, sciExtraDesignationsMap, sciExtraDesignationsIndex);

	filePath = StelFileMgr::findFile("stars/hip_gaia3/gcvs.cat");
	if (filePath.isEmpty())
		qWarning() << "Could not load variable stars file: stars/hip_gaia3/gcvs.cat";
	else
		loadGcvs(filePath);

	filePath = StelFileMgr::findFile("stars/hip_gaia3/wds_hip_part.dat");
	if (filePath.isEmpty())
		qWarning() << "Could not load double stars file: stars/hip_gaia3/wds_hip_part.dat";
	else
		loadWds(filePath);

	filePath = StelFileMgr::findFile("stars/hip_gaia3/cross-id.cat");
	if (filePath.isEmpty())
		qWarning() << "Could not load cross-identification data file: stars/hip_gaia3/cross-id.cat";
	else
		loadCrossIdentificationData(filePath);
	
	filePath = StelFileMgr::findFile("stars/hip_gaia3/binary_orbitparam.dat");
	if (filePath.isEmpty())
		qWarning() << "Could not load binary orbital parameters data file: stars/hip_gaia3/binary_orbitparam.dat";
	else
		loadBinaryOrbitalData(filePath);
}

QVector<QPair<QString,StelObjectP>> StarMgr::listAllObjects(bool inEnglish) const
{
	QMap<QString,StelObjectP> map;
	if (inEnglish)
	{
		for (auto it = commonNamesMap.constKeyValueBegin(); it != commonNamesMap.constKeyValueEnd(); ++it)
		{
			const StarId id = (*it).first;
			const QString name = (*it).second;
			const auto star = id <= NR_OF_HIP ? searchHP(id) : searchGaia(id);
			if(star) map[name] = star;
		}

#if  (QT_VERSION<QT_VERSION_CHECK(6,0,0))
		QHashIterator<StarId, StelObject::CulturalName> ci(culturalNamesMap);
#else
		QMultiHashIterator<StarId, StelObject::CulturalName> ci(culturalNamesMap);
#endif
		while (ci.hasNext())
		{
			ci.next();
			const StarId id = ci.key();
			const auto star = id <= NR_OF_HIP ? searchHP(id) : searchGaia(id);
			if (star)
			{
				map[ci.value().native] = star;
				map[ci.value().translated] = star;
				map[ci.value().pronounce] = star;
				map[ci.value().transliteration] = star;
			}
		}
	}
	else
	{
		for (auto it = commonNamesI18nMap.constKeyValueBegin(); it != commonNamesI18nMap.constKeyValueEnd(); ++it)
		{
			const StarId id = (*it).first;
			const QString name = (*it).second;
			const auto star = id <= NR_OF_HIP ? searchHP(id) : searchGaia(id);
			if(star) map[name] = star;
		}

#if  (QT_VERSION<QT_VERSION_CHECK(6,0,0))
		QHashIterator<StarId, StelObject::CulturalName> ci(culturalNamesMap);
#else
		QMultiHashIterator<StarId, StelObject::CulturalName> ci(culturalNamesMap);
#endif
		while (ci.hasNext())
		{
			ci.next();
			const StarId id = ci.key();
			const auto star = id <= NR_OF_HIP ? searchHP(id) : searchGaia(id);
			if (star)
			{
				map[ci.value().native] = star;
				map[ci.value().translatedI18n] = star;
				map[ci.value().pronounceI18n] = star;
				map[ci.value().transliteration] = star;
			}
		}
	}
	map.remove("");
	QVector<QPair<QString,StelObjectP>> result;
	for (auto it = map.constKeyValueBegin(); it != map.constKeyValueEnd(); ++it)
		result.append({(*it).first, (*it).second});
	return result;
}

QVector<QPair<QString,StelObjectP>> StarMgr::listAllObjectsByType(const QString &objType, bool inEnglish) const
{
	QMap<QString,StelObjectP> map;
	// type 1
	bool isStarT1 = false;
	QList<StelObjectP> starsT1;
	// type 2
	bool isStarT2 = false;
	QList<StelACStarData> starsT2;
	int type = objType.toInt();	
	switch (type)
	{
		case 0: // Interesting double stars
		{
			map = doubleStars;
			break;
		}
		case 1: // Interesting variable stars
		{
			map = variableStars;
			break;
		}
		case 2: // Bright double stars
		{
			starsT2 = doubleHipStars;
			isStarT2 = true;
			break;
		}
		case 3: // Bright variable stars
		{
			starsT2 = variableHipStars;
			isStarT2 = true;
			break;
		}
		case 4:
		{
			starsT2 = hipStarsHighPM;
			isStarT2 = true;
			break;
		}
		case 5: // Variable stars: Algol-type eclipsing systems
		{
			starsT2 = algolTypeStars;
			isStarT2 = true;
			break;
		}
		case 6: // Variable stars: the classical cepheids
		{
			starsT2 = classicalCepheidsTypeStars;
			isStarT2 = true;
			break;
		}
		case 7: // Bright carbon stars
		{
			starsT1 = carbonStars;
			isStarT1 = true;
			break;
		}
		case 8: // Bright barium stars
		{
			starsT1 = bariumStars;
			isStarT1 = true;
			break;
		}
		default:
		{
			// No stars yet?
			break;
		}
	}

	QString starName;
	if (isStarT1)
	{
		for (const auto& star : std::as_const(starsT1))
		{
			starName = inEnglish ? star->getEnglishName() : star->getNameI18n();
			if (!starName.isEmpty())
				map[starName] = star;
			else
				map[star->getID()] = star;
		}
	}

	if (isStarT2)
	{
		for (const auto& star : std::as_const(starsT2))
		{
			starName = inEnglish ? star.first->getEnglishName() : star.first->getNameI18n();
			if (!starName.isEmpty())
				map[starName] = star.first;
			else
				map[star.first->getID()] = star.first;
		}
	}

	QVector<QPair<QString,StelObjectP>> result;	
	for (auto it = map.constKeyValueBegin(); it != map.constKeyValueEnd(); ++it)
		result.append({(*it).first, (*it).second});
	return result;
}

QString StarMgr::getStelObjectType() const
{
	return STAR_TYPE;
}

//! cultural names
//! Return screen label (to be used in the sky display. Most users will use some short label)
QString StarMgr::getCulturalScreenLabel(StarId hip)
{
	static StelSkyCultureMgr *scMgr=GETSTELMODULE(StelSkyCultureMgr);
	QStringList list=getCultureLabels(hip, scMgr->getScreenLabelStyle());
	//qDebug() << "culturalScreenLabel: " << list;
	return list.isEmpty() ? QString() : list.constFirst();
}

//! Return InfoString label (to be used in the InfoString).
//! When dealing with foreign skycultures, many users will want this to be longer, with more name components.
QString StarMgr::getCulturalInfoLabel(StarId hip)
{
	static const QString ZWS{"\u200b"}; // zero-width space (we use them to combine cultural label groups)
	static StelSkyCultureMgr *scMgr=GETSTELMODULE(StelSkyCultureMgr);
	QStringList list=getCultureLabels(hip, scMgr->getInfoLabelStyle());
	return list.isEmpty() ? "" : list.join(ZWS + " - " + ZWS);
}

QStringList StarMgr::getCultureLabels(StarId hip, StelObject::CulturalDisplayStyle style)
{
	static StelSkyCultureMgr *scMgr=GETSTELMODULE(StelSkyCultureMgr);
	// Retrieve list in order as read from JSON
	QList<StelObject::CulturalName>culturalNames=getCulturalNames(hip);
	if (culturalNames.isEmpty())
	{
		return QStringList();
	}

	QStringList labels;
	for (auto &cName: culturalNames)
		{
			QString commonNamei18=getCommonNameI18n(hip);
			if (commonNamei18.isEmpty())
			{
				QString sciDes=getSciDesignation(hip);
				if (sciDes.isEmpty())
					sciDes=getSciExtraDesignation(hip);

				commonNamei18=sciDes.split(" - ").first();
			}
			QString label=scMgr->createCulturalLabel(cName, style, commonNamei18);
			labels << label;
		}
	labels.removeDuplicates();
	labels.removeAll(QString(""));
	labels.removeAll(QString());
	return labels;
}



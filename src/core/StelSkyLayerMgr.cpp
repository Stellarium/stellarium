/*
 * Stellarium
 * Copyright (C) 2008 Fabien Chereau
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

#include "StelSkyLayerMgr.hpp"
#include "StelApp.hpp"
#include "StelCore.hpp"
#include "StelFileMgr.hpp"
#include "StelSkyImageTile.hpp"
#include "StelModuleMgr.hpp"
#include "StelPainter.hpp"
#include "MilkyWay.hpp"
#include "StelTranslator.hpp"
#include "StelProgressController.hpp"
#include "StelLoadingBarDebouncer.hpp"

#include <QNetworkAccessManager>
#include <stdexcept>
#include <QDebug>
#include <QString>
#include <QVariantMap>
#include <QVariantList>
#include <QDir>
#include <QSettings>

StelSkyLayerMgr::StelSkyLayerMgr(void) : flagShow(true)
{
	setObjectName("StelSkyLayerMgr");
}

StelSkyLayerMgr::~StelSkyLayerMgr()
{
	for (auto* s : std::as_const(allSkyLayers))
		delete s;
}

/*************************************************************************
 Reimplementation of the getCallOrder method
*************************************************************************/
double StelSkyLayerMgr::getCallOrder(StelModuleActionName actionName) const
{
	if (actionName==StelModule::ActionDraw)
		return GETSTELMODULE(MilkyWay)->getCallOrder(actionName)+5;
	return 0;
}

// read from stream
void StelSkyLayerMgr::init()
{
	QSettings* conf = StelApp::getInstance().getSettings();
	const int decimation=conf->value("astro/nebula_texture_decimation", 1).toInt();
	loadCollection(decimation);

	conf->beginGroup("skylayers");
	for (const auto& key : conf->childKeys())
	{
		QString uri = conf->value(key, "").toString();
		if (!uri.isEmpty())
		{
			if (key=="clilayer")
				insertSkyImage(uri, "Command-line layer");
			else
				insertSkyImage(uri);
		}
	}
	conf->endGroup();

	setFlagShow(!conf->value("astro/flag_nebula_display_no_texture", false).toBool());
	addAction("actionShow_DSO_Textures", N_("Display Options"), N_("Deep-sky objects background images"), "flagShow", "I");
	addAction("actionShow_DSO_Textures_Reload", N_("Display Options"), N_("Reload the deep-sky objects background images"), "loadCollection()", "Ctrl+I");
}

void StelSkyLayerMgr::loadCollection(int decimateBy)
{
	// Delete the old layers, with their loading bars: they are no longer drawn, so they would never end their loads.
	// This runs outside the drawing (e.g. from Ctrl+I), but their textures are freed only in the main GL context.
	if (!allSkyLayers.isEmpty())
		StelApp::getInstance().ensureGLContextCurrent();
	for (auto* e : std::as_const(allSkyLayers))
	{
		disconnect(e->layer.data(), &StelSkyLayer::loadingStateChanged, this, &StelSkyLayerMgr::loadingStateChanged);
		delete e;
	}
	allSkyLayers.clear();

	QString path = StelFileMgr::findFile("nebulae/default/textures.json");
	if (path.isEmpty())
		qWarning() << "ERROR while loading nebula texture set default";
	else
		insertSkyImage(path, QString(), true, decimateBy);

#ifdef USE_STATIC_PLUGIN_NEBULATEXTURES
	// [NebulaTextures] The custom textures need to be loaded synchronously at the program startup in order to take effect
	QSettings* conf = StelApp::getInstance().getSettings();
	if(conf->value("plugins_load_at_startup/NebulaTextures", false).toBool()){
		path = StelFileMgr::findFile("modules/NebulaTextures/custom_textures.json", StelFileMgr::File);
		if (path.isEmpty())
			qWarning() << "Custom nebula textures doesn't exist";
		else
			insertSkyImage(path, QString(), true, decimateBy);
	}
#endif
}

QString StelSkyLayerMgr::insertSkyLayer(StelSkyLayerP tile, const QString& keyHint, bool ashow)
{
	SkyLayerElem* bEl = new SkyLayerElem(tile, ashow);
	QString key = tile->getKeyHint();
	if (key.isEmpty() || key=="no name")
	{
		if (!keyHint.isEmpty())
		{
			key = keyHint;
		}
		else
		{
			key = "no name";
		}
	}
	if (allSkyLayers.contains(key))
	{
		QString suffix = "_01";
		int i=1;
		while (allSkyLayers.contains(key+suffix))
		{
			suffix=QString("_%1").arg(i);
			++i;
		}
		key+=suffix;
	}
	allSkyLayers.insert(key,bEl);
	connect(bEl->layer.data(), &StelSkyLayer::loadingStateChanged, this, &StelSkyLayerMgr::loadingStateChanged);
	// The debouncer is deleted with bEl, which disconnects these
	connect(bEl->loadingBar, &StelLoadingBarDebouncer::showBar, bEl->loadingBar, [bEl](int percent){bEl->showProgressBar(percent);});
	connect(bEl->loadingBar, &StelLoadingBarDebouncer::barValueChanged, bEl->loadingBar, [bEl](int percent){bEl->progressBar->setValue(percent);});
	connect(bEl->loadingBar, &StelLoadingBarDebouncer::hideBar, bEl->loadingBar, [bEl](){bEl->hideProgressBar();});
	bEl->loadingBar->setActive(flagShow && bEl->show);
	return key;
}

// Add a new image from its URI (URL or local file name)
QString StelSkyLayerMgr::insertSkyImage(const QString& uri, const QString& keyHint, bool ashow, int decimateBy)
{
	return insertSkyLayer(StelSkyLayerP(new StelSkyImageTile(uri, Q_NULLPTR, decimateBy)), keyHint, ashow);
}

// Remove a sky image tile from the list of background images
void StelSkyLayerMgr::removeSkyLayer(const QString& key)
{
	//qDebug() << "StelSkyLayerMgr::removeSkyLayer removing image:" << key;

	if (key=="*")
	{
		QStringList keys = getAllKeys();

		for (auto &k : std::as_const(keys))
		{
			// TODO: This list should contain all possible names of layers that are
			//       not inserted by scripts and therefore should not be accidentally deleted.
			//       So far I know of Nebulae, and maybe the custom nebulae from the NebulaeTextures plugin.
			QStringList permanentList= {"Nebulae"};
			//qDebug() << "Removing SkyImage " << k;
			if (! permanentList.contains(k))
				removeSkyLayer(k);
		}
		return;
	}

	if (allSkyLayers.contains(key))
	{
		SkyLayerElem* bEl = allSkyLayers[key];
		// This runs outside the drawing (e.g. from a script), but the layer's textures, freed once its last reference
		// goes, are freed only in the main GL context
		StelApp::getInstance().ensureGLContextCurrent();
		disconnect(bEl->layer.data(), &StelSkyLayer::loadingStateChanged, this, &StelSkyLayerMgr::loadingStateChanged);
		delete bEl;
		allSkyLayers.remove(key);
	}
	else
	{
		qDebug() << "StelSkyLayerMgr::removeSkyLayer there is no such key" << key << "nothing is removed";
	}
}

// Remove a sky image tile from the list of background images
void StelSkyLayerMgr::removeSkyLayer(StelSkyLayerP l)
{
	const QString k = keyForLayer(l.data());
	if (!k.isEmpty())
		removeSkyLayer(k);
}

// Draw all the multi-res images collection
void StelSkyLayerMgr::draw(StelCore* core)
{
	if (!flagShow)
		return;

	StelPainter sPainter(core->getProjection(StelCore::FrameJ2000));
	sPainter.setBlending(true, GL_ONE, GL_ONE); //additive blending
	for (auto* s : std::as_const(allSkyLayers))
	{
		if (s->show) 
		{
			sPainter.setProjector(core->getProjection(s->layer->getFrameType()));
			s->layer->draw(core, sPainter, 1.);
		}
	}
}

void noDelete(StelSkyLayer*) {}

// Called when loading of data started or stopped for one collection.
// The progress bar itself is shown and hidden by the layer's StelLoadingBarDebouncer.
void StelSkyLayerMgr::loadingStateChanged(bool b)
{
	if (!b)
		emit collectionLoaded();
}

StelSkyLayerMgr::SkyLayerElem* StelSkyLayerMgr::skyLayerElemForLayer(const StelSkyLayer* t)
{
    for (auto* e : std::as_const(allSkyLayers))
	{
		if (e->layer==t)
		{
			return e;
		}
	}
	return Q_NULLPTR;
}

QString StelSkyLayerMgr::keyForLayer(const StelSkyLayer* t)
{
	return allSkyLayers.key(skyLayerElemForLayer(t));
}

StelSkyLayerMgr::SkyLayerElem::SkyLayerElem(StelSkyLayerP t, bool ashow)
	: layer(t), progressBar(Q_NULLPTR), loadingBar(new StelLoadingBarDebouncer), show(ashow)
{
	loadingBar->track(layer.data());
}

StelSkyLayerMgr::SkyLayerElem::~SkyLayerElem()
{
	delete loadingBar;
	loadingBar = Q_NULLPTR;
	hideProgressBar();
}

void StelSkyLayerMgr::SkyLayerElem::showProgressBar(int percent)
{
	Q_ASSERT(progressBar==Q_NULLPTR);
	progressBar = StelApp::getInstance().addProgressBar();
	QString serverStr = layer->getShortServerCredits();
	QString shortName = qc_(layer->getShortName(), "dataset short name");
	if (serverStr.isEmpty())
	{
		// TRANSLATORS: The full phrase is "Loading '%SHORT_NAME%'" in progress bar
		progressBar->setFormat(q_("Loading '%1'").arg(shortName));
	}
	else
	{
		// TRANSLATORS: The full phrase is "Loading '%SHORT_NAME%' from %URL%" in progress bar
		progressBar->setFormat(q_("Loading '%1' from %2").arg(shortName, serverStr));
	}
	progressBar->setRange(0,100);
	progressBar->setValue(qMax(percent, 0));
}

void StelSkyLayerMgr::SkyLayerElem::hideProgressBar()
{
	if (progressBar)
		StelApp::getInstance().removeProgressBar(progressBar);
	progressBar = Q_NULLPTR;
}

bool StelSkyLayerMgr::loadSkyImage(const QString& id, const QString& filename,
				   double long0, double lat0,
				   double long1, double lat1,
				   double long2, double lat2,
				   double long3, double lat3,
				   double minRes, double maxBright,
				   bool visible, StelCore::FrameType frameType,
				   bool withAberration, int decimateBy)
{
	Q_UNUSED(decimateBy)
	if (allSkyLayers.contains(id))
	{
		qWarning() << "Image ID" << id << "already exists, removing old image before loading";
		removeSkyLayer(id);
	}

	QString path = StelFileMgr::findFile(filename);
	if (path.isEmpty())
	{
		qWarning() << "Could not find image" << QDir::toNativeSeparators(filename);
		return false;
	}
	QVariantMap vm;
	QVariantList cl; // coordinates list for adding worldCoords and textureCoords
	QVariantList c;  // a list for a pair of coordinates
	QVariantList ol; // outer list - we want a structure 3 levels deep...
	vm["imageUrl"] = QVariant(path);
	vm["maxBrightness"] = QVariant(maxBright);
	vm["minResolution"] = QVariant(minRes);
	vm["shortName"] = QVariant(id);
	vm["withAberration"] = QVariant(withAberration);

	// textureCoords (define the ordering of worldCoords)
	cl.clear();
	ol.clear();
	c.clear(); c.append(0); c.append(0); cl.append(QVariant(c));
	c.clear(); c.append(1); c.append(0); cl.append(QVariant(c));
	c.clear(); c.append(1); c.append(1); cl.append(QVariant(c));
	c.clear(); c.append(0); c.append(1); cl.append(QVariant(c));
	ol.append(QVariant(cl));
	vm["textureCoords"] = ol;

	// world coordinates
	cl.clear();
	ol.clear();
	c.clear(); c.append(long0); c.append(lat0); cl.append(QVariant(c));
	c.clear(); c.append(long1); c.append(lat1); cl.append(QVariant(c));
	c.clear(); c.append(long2); c.append(lat2); cl.append(QVariant(c));
	c.clear(); c.append(long3); c.append(lat3); cl.append(QVariant(c));
	ol.append(QVariant(cl));
	vm["worldCoords"] = ol;

	vm["alphaBlend"] = true; // new 2017-3: Make black correctly see-through.

	StelSkyLayerP tile = StelSkyLayerP(new StelSkyImageTile(vm, Q_NULLPTR));
	tile->setFrameType(frameType);
	
	try
	{
		QString key = insertSkyLayer(tile, filename, visible);
		if (key == id)
			return true;
		else
			return false;
	}
	catch (std::runtime_error& e)
	{
		qWarning() << e.what();
		return false;
	}
}

void StelSkyLayerMgr::setFlagShow(bool b)
{
	if (flagShow != b)
	{
		flagShow = b;
		// A layer that is not drawn reports no progress: hide its loading bar until it is drawn again
		for (auto* e : std::as_const(allSkyLayers))
			e->loadingBar->setActive(flagShow && e->show);
		StelApp::immediateSave("astro/flag_nebula_display_no_texture", !b);
		emit flagShowChanged(b);
	}
}

void StelSkyLayerMgr::showLayer(const QString& id, bool b)
{
	if (allSkyLayers.contains(id))
	{
		if (allSkyLayers[id]!=Q_NULLPTR)
		{
			allSkyLayers[id]->show = b;
			allSkyLayers[id]->loadingBar->setActive(flagShow && b);
		}
	}
}

bool StelSkyLayerMgr::getShowLayer(const QString& id) const
{
	if (allSkyLayers.contains(id))
	{
		if (allSkyLayers[id]!=Q_NULLPTR)
			return allSkyLayers[id]->show;
	}
	return false;
}


//! Get the list of all the currently loaded layers.
QMap<QString, StelSkyLayerP> StelSkyLayerMgr::getAllSkyLayers() const
{
	QMap<QString, StelSkyLayerP> res;
	for (QMap<QString, StelSkyLayerMgr::SkyLayerElem*>::ConstIterator iter=allSkyLayers.constBegin();iter!=allSkyLayers.constEnd();++iter)
	{
		//qDebug() << iter.key() << iter.value()->layer->getShortName();
		res.insert(iter.key(), iter.value()->layer);
	}
	return res;
}

StelSkyLayerP StelSkyLayerMgr::getSkyLayer(const QString& key) const
{
	if (allSkyLayers.contains(key))
		return allSkyLayers[key]->layer;
	return StelSkyLayerP();
}

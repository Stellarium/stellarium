/*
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

#include "MultiLevelJsonBase.hpp"
#include "StelJsonParser.hpp"
#include "StelApp.hpp"
#include "StelFileMgr.hpp"
#include "StelProjector.hpp"
#include "StelCore.hpp"
#include "StelUtils.hpp"

#include <QDebug>
#include <QFile>
#include <QFileInfo>
#include <QUrl>
#include <QDir>
#include <QBuffer>
#include <QThread>
#include <QCoreApplication>
#include <QNetworkAccessManager>
#include <QNetworkRequest>
#include <QNetworkReply>
#include <stdexcept>
#include <cstdio>
#include <utility>

// #include <QNetworkDiskCache>

// Init statics
QNetworkAccessManager* MultiLevelJsonBase::networkAccessManager = Q_NULLPTR;

QNetworkAccessManager& MultiLevelJsonBase::getNetworkAccessManager()
{
	if (networkAccessManager==Q_NULLPTR)
	{
		networkAccessManager = new QNetworkAccessManager(&StelApp::getInstance());
// Cache on JSON files doesn't work, and I don't know why.
// There may be a problem in Qt for text objects caching (compression is activated in cache)
// 		QNetworkDiskCache* cache = new QNetworkDiskCache(networkAccessManager);
// 		QString cachePath = StelApp::getInstance().getCacheDir();
// 		cache->setCacheDirectory(cachePath+"/JSONCache");
// 		networkAccessManager->setCache(cache);
		connect(networkAccessManager, &QNetworkAccessManager::finished, &StelApp::getInstance(), &StelApp::reportFileDownloadFinished);
	}
	return *networkAccessManager;
}

/*************************************************************************
  Class used to load a JSON file in a thread
 *************************************************************************/
class JsonLoadThread : public QThread
{
	public:
		JsonLoadThread(MultiLevelJsonBase* atile, QByteArray content, bool aqZcompressed, bool agzCompressed, std::function<void()> abeforeParse) : QThread(static_cast<QObject*>(atile)),
			data(content), qZcompressed(aqZcompressed), gzCompressed(agzCompressed), beforeParse(std::move(abeforeParse)){}
		void run() override;
		//! The parsed map, once finished. The thread keeps its result itself, so that it may outlive its tile.
		QVariantMap result;
		//! Set to true if the parsing failed, once finished.
		bool errorOccured = false;
	private:
		QByteArray data;
		const bool qZcompressed;
		const bool gzCompressed;
		const std::function<void()> beforeParse;
};

void JsonLoadThread::run()
{
	try
	{
		if (beforeParse)
			beforeParse();
		QBuffer buf(&data);
		buf.open(QIODevice::ReadOnly);
		result = MultiLevelJsonBase::loadFromJSON(buf, qZcompressed, gzCompressed);
	}
	catch (std::runtime_error& e)
	{
		qWarning() << "Can't parse loaded JSON description: " << e.what();
		errorOccured = true;
	}
}

MultiLevelJsonBase::MultiLevelJsonBase(MultiLevelJsonBase* parent) : StelSkyLayer(parent)
	, errorOccured(false)
	, downloading(false)
	, httpReply(Q_NULLPTR)
	, deletionDelay(2.)
	, loadThread(Q_NULLPTR)
	, timeWhenDeletionScheduled(-1.) // Avoid tiles to be deleted just after constructed
	, loadingState(false)
	, lastPercent(0)
{
	if (parent!=Q_NULLPTR)
	{
		deletionDelay = parent->deletionDelay;
	}
}

void MultiLevelJsonBase::initFromUrl(const QString& url)
{
	const MultiLevelJsonBase* parent = qobject_cast<MultiLevelJsonBase*>(QObject::parent());
	constructorUrl = url;
	if (!url.startsWith("http", Qt::CaseInsensitive) && (parent==Q_NULLPTR || !parent->getBaseUrl().startsWith("http", Qt::CaseInsensitive)))
	{
		// Assume a local file
		QString fileName = StelFileMgr::findFile(url);
		if (fileName.isEmpty())
		{
			if (parent==Q_NULLPTR)
			{
				qWarning() << "NULL parent";
				errorOccured = true;
				return;
			}
			fileName = StelFileMgr::findFile(parent->getBaseUrl()+url);
			if (fileName.isEmpty())
			{
				qWarning() << "Can't find JSON description: " << url;
				errorOccured = true;
				return;
			}
		}
		QFileInfo finf(fileName);
		baseUrl = finf.absolutePath()+'/';
		QFile f(fileName);
		if(f.open(QIODevice::ReadOnly))
		{
			const bool compressed = fileName.endsWith(".qZ");
			const bool gzCompressed = fileName.endsWith(".gz");
			try
			{
				loadFromQVariantMap(loadFromJSON(f, compressed, gzCompressed));
			}
			catch (std::runtime_error& e)
			{
				qWarning() << "Can't parse JSON document: " << QDir::toNativeSeparators(fileName) << ":" << e.what();
				errorOccured = true;
				f.close();
				return;
			}
			f.close();
		}
	}
	else
	{
		// Use a very short deletion delay to ensure that tiles which are outside screen are discarded before they are even downloaded
		// This is useful to reduce bandwidth when the user moves the view rapidly
		deletionDelay = 0.001;
		QUrl qurl;
		if (url.startsWith("http", Qt::CaseInsensitive))
		{
			qurl.setUrl(url);
		}
		else
		{
			Q_ASSERT(parent->getBaseUrl().startsWith("http", Qt::CaseInsensitive));
			qurl.setUrl(parent->getBaseUrl()+url);
		}
		QNetworkRequest req(qurl);
		req.setRawHeader("User-Agent", StelUtils::getUserAgentString().toLatin1());
		startDownload(getNetworkAccessManager(), req);
		QString turl = qurl.toString();
		baseUrl = turl.left(turl.lastIndexOf('/')+1);
	}
}

// Constructor from a map used for JSON files with more than 1 level
void MultiLevelJsonBase::initFromQVariantMap(const QVariantMap& map)
{
	const MultiLevelJsonBase* parent = qobject_cast<MultiLevelJsonBase*>(QObject::parent());
	if (parent!=Q_NULLPTR)
	{
		baseUrl = parent->getBaseUrl();
		constructorUrl = parent->constructorUrl + "/?";
	}
	try
	{
		loadFromQVariantMap(map);
	}
	catch (std::runtime_error& e)
	{
		qWarning() << "Invalid variant map: " << e.what();
		errorOccured = true;
		return;
	}
	downloading = false;
}

// Destructor
MultiLevelJsonBase::~MultiLevelJsonBase()
{
	if (httpReply)
	{
		// The JSON file is still downloading: stop the request, and free its reply, which the network manager
		// would otherwise keep until exit. abort() emits finished(), so disconnect it from this tile first.
		disconnect(httpReply, Q_NULLPTR, this, Q_NULLPTR);
		httpReply->abort();
		httpReply->deleteLater();
		httpReply = Q_NULLPTR;
	}
	if (loadThread)
	{
		// The JSON file may still be parsed. The parser can't be interrupted, and a QThread must not be
		// destroyed while it runs.
		disconnect(loadThread, &JsonLoadThread::finished, this, &MultiLevelJsonBase::jsonLoadFinished);
		if (loadThread->isFinished() || QThread::currentThread()->loopLevel()==0 || QCoreApplication::closingDown())
		{
			// Done or about to be, or no event loop would delete it later (e.g. at exit): wait for it
			loadThread->wait();
			delete loadThread;
		}
		else
		{
			// Don't block the GUI: it can't stay a child of this tile, so let it finish, then delete itself.
			// It doesn't access this tile.
			loadThread->setParent(Q_NULLPTR);
			connect(loadThread, &JsonLoadThread::finished, loadThread, &QObject::deleteLater);
			// If the application quits first, that deferred deletion never comes: wait for the thread then
			if (QCoreApplication* app = QCoreApplication::instance())
			{
				JsonLoadThread* thread = loadThread;
				connect(app, &QCoreApplication::aboutToQuit, thread, [thread]{
					thread->wait();
					delete thread;
				});
			}
			// It may have finished before the connections were made
			if (loadThread->isFinished())
			{
				loadThread->wait();
				delete loadThread;
			}
		}
		loadThread = Q_NULLPTR;
	}
	for (auto* tile : std::as_const(subTiles))
	{
		tile->deleteLater();
	}
	subTiles.clear();
}


void MultiLevelJsonBase::scheduleChildsDeletion()
{
	for (auto* tile : std::as_const(subTiles))
	{
		if (tile->timeWhenDeletionScheduled<0)
			tile->timeWhenDeletionScheduled = StelApp::getInstance().getTotalRunTime();
	}
}

// If a deletion was scheduled, cancel it.
void MultiLevelJsonBase::cancelDeletion()
{
	timeWhenDeletionScheduled=-1.;
	for (auto* tile : std::as_const(subTiles))
	{
		tile->cancelDeletion();
	}
}

// Load the tile information from a JSON file
QVariantMap MultiLevelJsonBase::loadFromJSON(QIODevice& input, bool qZcompressed, bool gzCompressed)
{
	QVariantMap map;
	if (qZcompressed && input.size()>0)
	{
		QByteArray ar = qUncompress(input.readAll());
		input.close();
		QBuffer buf(&ar);
		buf.open(QIODevice::ReadOnly);
		map = StelJsonParser::parse(&buf).toMap();
		buf.close();
	}
	else if (gzCompressed)
	{
		QByteArray ar = StelUtils::uncompress(input.readAll());
		input.close();
		map = StelJsonParser::parse(ar).toMap();
	}
	else
	{
		map = StelJsonParser::parse(&input).toMap();
	}

	if (map.isEmpty())
		throw std::runtime_error("empty JSON file, cannot load");
	return map;
}


// Called when the download for the JSON file terminated
void MultiLevelJsonBase::downloadFinished()
{
	//qDebug() << "Finished downloading " << httpReply->request().url().path();
	Q_ASSERT(downloading);
	if (httpReply->error()!=QNetworkReply::NoError)
	{
		if (httpReply->error()!=QNetworkReply::OperationCanceledError)
			qWarning() << "Problem while downloading JSON description for " << httpReply->request().url().path() << ": "<< httpReply->errorString();
		errorOccured = true;
		httpReply->deleteLater();
		httpReply=Q_NULLPTR;
		downloading=false;
		timeWhenDeletionScheduled = StelApp::getInstance().getTotalRunTime();
		return;
	}

	QByteArray content = httpReply->readAll();
	if (content.isEmpty())
	{
		qWarning() << "Empty JSON description for " << httpReply->request().url().path();
		errorOccured = true;
		httpReply->deleteLater();
		httpReply=Q_NULLPTR;
		downloading=false;
		return;
	}

	const bool qZcompressed = httpReply->request().url().path().endsWith(".qZ");
	const bool gzCompressed = httpReply->request().url().path().endsWith(".gz");
	httpReply->deleteLater();
	httpReply=Q_NULLPTR;

	startJsonLoad(content, qZcompressed, gzCompressed);
}

void MultiLevelJsonBase::startDownload(QNetworkAccessManager& manager, const QNetworkRequest& request)
{
	Q_ASSERT(httpReply==Q_NULLPTR);
	httpReply = manager.get(request);
	//qDebug() << "Started downloading " << httpReply->request().url().path();
	Q_ASSERT(httpReply->error()==QNetworkReply::NoError);
	connect(httpReply, &QNetworkReply::finished, this, &MultiLevelJsonBase::downloadFinished);
	downloading = true;
}

void MultiLevelJsonBase::startJsonLoad(const QByteArray& content, bool qZcompressed, bool gzCompressed, std::function<void()> beforeParse)
{
	Q_ASSERT(loadThread==Q_NULLPTR);
	loadThread = new JsonLoadThread(this, content, qZcompressed, gzCompressed, std::move(beforeParse));
	connect(loadThread, &JsonLoadThread::finished, this, &MultiLevelJsonBase::jsonLoadFinished);
	loadThread->start(QThread::LowestPriority);
}

// Called when the element is fully loaded from the JSON file
void MultiLevelJsonBase::jsonLoadFinished()
{
	loadThread->wait();
	const QVariantMap map = loadThread->result;
	if (loadThread->errorOccured)
		errorOccured = true;
	delete loadThread;
	loadThread = Q_NULLPTR;
	downloading = false;
	if (errorOccured)
		return;
	try
	{
		loadFromQVariantMap(map);
	}
	catch (std::runtime_error& e)
	{
		qWarning() << "Invalid variant map: " << e.what();
		errorOccured = true;
		return;
	}
}


// Delete all the subtiles which were not displayed since more than lastDrawTrigger seconds
void MultiLevelJsonBase::deleteUnusedSubTiles()
{
	if (subTiles.isEmpty())
		return;
	const double now = StelApp::getInstance().getTotalRunTime();
	bool deleteAll = true;
	for (auto* tile : std::as_const(subTiles))
	{
		if (tile->timeWhenDeletionScheduled<0 || (now-tile->timeWhenDeletionScheduled)<deletionDelay)
		{
			deleteAll = false;
			break;
		}
	}
	if (deleteAll==true)
	{
		//qDebug() << "Delete all tiles for " << this << ": " << constructorUrl;
		for (auto* tile : std::as_const(subTiles))
			tile->deleteLater();
		subTiles.clear();
	}
	else
	{
		// Nothing to delete at this level, propagate
		for (auto* tile : std::as_const(subTiles))
			tile->deleteUnusedSubTiles();
	}
}

void MultiLevelJsonBase::updatePercent(int tot, int toBeLoaded)
{
	// Loading means that some of the tiles in view are not ready yet
	if (tot<=0 || toBeLoaded<=0)
	{
		if (loadingState==true)
		{
			loadingState=false;
			emit loadingStateChanged(false);
		}
		return;
	}

	if (loadingState==false)
	{
		loadingState=true;
		// Report the first percentage of each load, even if the previous load reported the same one
		lastPercent=-1;
		emit loadingStateChanged(true);
	}
	// The percentage of the tiles in view which are already loaded
	const int p = qBound(0, static_cast<int>(100.f*(tot-toBeLoaded)/tot), 100);
	if (p==lastPercent)
		return;
	lastPercent=p;
	emit percentLoadedChanged(p);
}

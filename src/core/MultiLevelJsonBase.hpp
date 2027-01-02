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

#ifndef MULTILEVELJSONBASE_HPP
#define MULTILEVELJSONBASE_HPP

#include "StelSkyLayer.hpp"

#include <QList>
#include <QString>
#include <QVariantMap>
#include <QNetworkReply>
#include <functional>

class QIODevice;
class StelCore;

//! Abstract base class for managing multi-level tree objects stored in JSON format.
//! The JSON files can be stored on disk or remotely and are loaded into threads.
class MultiLevelJsonBase : public StelSkyLayer
{
	Q_OBJECT

	friend class JsonLoadThread;

public:
	//! Default constructor.
	MultiLevelJsonBase(MultiLevelJsonBase* parent=Q_NULLPTR);

	//! Init the element from a URL.
	//! This method should be called by the constructors of the subclass.
	void initFromUrl(const QString& url);

	//! Init the element from a QVariantMap.
	//! This method should be called by the constructors of the subclass.
	void initFromQVariantMap(const QVariantMap& map);

	//! Destructor.
	~MultiLevelJsonBase() override;

	//! Return the short name for this image to be used in the loading bar.
	//! Note: ShortName should be used in the same form by NebulaTexturesDialog::get_aTile (NebulaTextures Plugin).
	QString getShortName() const override {return shortName;}

	//! Return true if an error occurred while loading the data.
	bool hasErrorOccured() const {return errorOccured;}

	//! Get the depth level in the tree.
	int getLevel() const {return parent()==Q_NULLPTR ? 0 : (qobject_cast<MultiLevelJsonBase*>(parent()))->getLevel()+1;}

	//! Convert the image information to a map following the JSON structure.
	//! It can be saved as JSON using the StelJsonParser methods.
	QVariantMap toQVariantMap() const;

	//! Schedule a deletion for all the children.
	//! It will practically occur after the deletionDelay has expired.
	void scheduleChildsDeletion();

	//! Return the list of all the created subtiles for this tile
	QList<MultiLevelJsonBase*> getSubTiles(){return subTiles;}

private slots:
	//! Called when the download for the JSON file terminated.
	void downloadFinished();
	//! Called when the JSON file is loaded.
	void jsonLoadFinished();

protected:
	//! Load the element from a valid QVariantMap.
	//! This method is called after the JSON files are downloaded and parsed into a QVariantMap.
	virtual void loadFromQVariantMap(const QVariantMap& map)=0;

	//! Return true if a deletion is currently scheduled.
	bool isDeletionScheduled() const {return timeWhenDeletionScheduled>0.;}

	//! The very short name for this image set to be used in loading bar.
	QString shortName;

	//! Base URL to prefix to relative URL
	QString baseUrl;

	//! The relative URL passed to the constructor
	QString constructorUrl;

	//! The list of all the created subtiles for this tile
	QList<MultiLevelJsonBase*> subTiles;

	//! Set to true if an error occurred with this tile and it should not be displayed
	bool errorOccured;

	//! Update the loading state and progress, emitting loadingStateChanged() and percentLoadedChanged().
	//! A load runs while numToBeLoaded > 0, and its progress is the percentage of the tiles in view already loaded.
	//! @param tot the number of tiles in view.
	//! @param numToBeLoaded how many of these tiles are not ready to be displayed yet.
	void updatePercent(int tot, int numToBeLoaded);

	//! Delete all the subtiles which were not displayed since more than lastDrawTrigger seconds
	void deleteUnusedSubTiles();

	//! true if the JSON descriptor file is currently downloading
	bool downloading;

	//! If a deletion was scheduled, cancel it.
	void cancelDeletion();

	//! Load the element information from a JSON file
	static QVariantMap loadFromJSON(QIODevice& input, bool qZcompressed=false, bool gzCompressed=false);

	//! Parse downloaded JSON content in a thread, then load the element from it in jsonLoadFinished().
	//! If the element is deleted first during an event loop, the thread finishes alone and deletes itself.
	//! @param beforeParse if set, called by the thread before it parses (tests use it to hold the thread).
	void startJsonLoad(const QByteArray& content, bool qZcompressed=false, bool gzCompressed=false,
			   std::function<void()> beforeParse = std::function<void()>());

	//! Download the JSON file, then parse it with startJsonLoad(). If the element is deleted during the
	//! download, the request is aborted.
	void startDownload(class QNetworkAccessManager& manager, const class QNetworkRequest& request);

private:
	//! Return the base URL prefixed to relative URL
	QString getBaseUrl() const {return baseUrl;}

	// Used to download remote JSON files if needed
	class QNetworkReply* httpReply;

	// The delay after which a scheduled deletion will occur
	double deletionDelay;

	class JsonLoadThread* loadThread;

	// Time at which deletion was first scheduled
	double timeWhenDeletionScheduled;

	bool loadingState;
	int lastPercent;

	//! The network manager to use for downloading JSON files
	static class QNetworkAccessManager* networkAccessManager;

	static QNetworkAccessManager& getNetworkAccessManager();
};

#endif // MULTILEVELJSONBASE_HPP

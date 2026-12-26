/*
 * Stellarium
 * Copyright (C) 2008 Guillaume Chereau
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

#ifndef SEARCHDIALOG_HPP
#define SEARCHDIALOG_HPP

#include <tuple>
#include <QObject>
#include <QStringListModel>
#include <QStandardItemModel>
#include <QFont>
#include <QMap>
#include <QHash>
#include <QSet>
#include <QDialog>
#include "StelDialog.hpp"
#include "StelObjectType.hpp"
#include "SimbadSearcher.hpp"
#include "VecMath.hpp"

// pre declaration of the ui class
class Ui_searchDialogForm;
class QSortFilterProxyModel;
class QStringListModel;

struct ObjectFound
{
	QString name;
	QString searchableType;   // returned by StelObject::getType()
	QString userVisibleType;  // returned by StelObject::getObjectTypeI18n()
	Vec3d position = {0,0,0}; // SIMBAD-only
	bool isSimbad = false;

	ObjectFound() = default;
	ObjectFound(const QString name, const QString& searchableType, const QString& userVisibleType)
		: name(name)
		, searchableType(searchableType)
		, userVisibleType(userVisibleType)
		, position(0,0,0)
		, isSimbad(false)
	{
	}
	ObjectFound(const QString name, const QString& searchableType, const QString& userVisibleType, const Vec3d& simbadPosition)
		: name(name)
		, searchableType(searchableType)
		, userVisibleType(userVisibleType)
		, position(simbadPosition)
		, isSimbad(true)
	{
	}
	// Comparators for set, map and similar containers
	bool operator==(const ObjectFound& rhs) const
	{
		return name == rhs.name &&
		       searchableType == rhs.searchableType &&
		       userVisibleType == rhs.userVisibleType &&
		       isSimbad == rhs.isSimbad &&
		       position == rhs.position;
	}
	bool operator<(const ObjectFound& rhs) const
	{
		return std::tie(name, searchableType, userVisibleType, isSimbad, position[0], position[1], position[2])
		                                                  <
		       std::tie(rhs.name, rhs.searchableType, rhs.userVisibleType, rhs.isSimbad, rhs.position[0], rhs.position[1], rhs.position[2]);
	}
};
Q_DECLARE_METATYPE(ObjectFound)

//! @class CompletionListModel
//! Display a list of results matching the search string, and allow to
//! tab through those selections.
class CompletionListModel : public QStringListModel
{
	Q_OBJECT

public:
	CompletionListModel(QObject* parent=Q_NULLPTR);
	CompletionListModel(const QStringList & strings, QObject* parent =Q_NULLPTR);
	~CompletionListModel() override;

	ObjectFound getSelected(void) const;
	void setValues(const QVector<ObjectFound>& values, const QVector<ObjectFound>& recents);
	bool isEmpty() const {return values.isEmpty();}
	void appendValues(const QVector<ObjectFound>&);
	void appendRecentValues(const QVector<ObjectFound>&);
	void clearValues();
	void setObjectMgr(class StelObjectMgr* mgr) { objectMgr = mgr; }

	QVector<ObjectFound> getValues(void) { return values; }
	QVector<ObjectFound> getRecentValues(void) { return recentValues; }
	int getSelectedIdx() { return selectedIdx; }

	// Bold recent objects and display module info as object type
	QVariant data(const QModelIndex &index, int role) const override;

public slots:
	void selectNext();
	void selectPrevious();
	void selectFirst();

private:
	void updateText();
	int selectedIdx;
	QVector<ObjectFound> values;
	QVector<ObjectFound> recentValues;
	class StelObjectMgr* objectMgr = nullptr; // For lazy module lookups
};

struct RecentObjectSearches
{
	int maxSize = 20;
	QVector<ObjectFound> recentList;
};

QT_FORWARD_DECLARE_CLASS(QListWidgetItem)

//! @class SearchDialog
//! The sky object search dialog.
class SearchDialog : public StelDialog
{
	Q_OBJECT
	Q_PROPERTY(bool useSimbad       READ simbadSearchEnabled WRITE enableSimbadSearch  NOTIFY simbadUseChanged)
	Q_PROPERTY(int  simbadDist      READ getSimbadQueryDist  WRITE setSimbadQueryDist  NOTIFY simbadQueryDistChanged)
	Q_PROPERTY(int  simbadCount     READ getSimbadQueryCount WRITE setSimbadQueryCount NOTIFY simbadQueryCountChanged)
	Q_PROPERTY(bool simbadGetIds    READ getSimbadGetsIds    WRITE setSimbadGetsIds    NOTIFY simbadGetsIdsChanged)
	Q_PROPERTY(bool simbadGetSpec   READ getSimbadGetsSpec   WRITE setSimbadGetsSpec   NOTIFY simbadGetsSpecChanged)
	Q_PROPERTY(bool simbadGetMorpho READ getSimbadGetsMorpho WRITE setSimbadGetsMorpho NOTIFY simbadGetsMorphoChanged)
	Q_PROPERTY(bool simbadGetTypes  READ getSimbadGetsTypes  WRITE setSimbadGetsTypes  NOTIFY simbadGetsTypesChanged)
	Q_PROPERTY(bool simbadGetDims   READ getSimbadGetsDims   WRITE setSimbadGetsDims   NOTIFY simbadGetsDimsChanged)

public:
	//! Available coordinate systems
	enum CoordinateSystem
	{
		equatorialJ2000,
		equatorial,
		horizontal,
		galactic,
		supergalactic,
		ecliptic,
		eclipticJ2000
	};
	Q_ENUM(CoordinateSystem)

	SearchDialog(QObject* parent);
	~SearchDialog() override;
	bool eventFilter(QObject *object, QEvent *event) override;

	////! URL of the default SIMBAD server (Strasbourg).
	static const char* DEF_SIMBAD_URL;

signals:
	void simbadUseChanged(bool use);
	void simbadQueryDistChanged(int dist);
	void simbadQueryCountChanged(int count);
	void simbadGetsIdsChanged(bool b);
	void simbadGetsSpecChanged(bool b);
	void simbadGetsDistChanged(bool b);
	void simbadGetsMorphoChanged(bool b);
	void simbadGetsTypesChanged(bool b);
	void simbadGetsDimsChanged(bool b);

public slots:
	void retranslate() override;
	//! On the first call with "true" populates the window contents. Also sets focus to entry line.
	void setVisible(bool v) override;
	//! This style only displays the text search field and the search button
	void setSimpleStyle();

	//! Set the current coordinate system
	void setCurrentCoordinateSystem(SearchDialog::CoordinateSystem cs)
	{
		currentCoordinateSystem = cs;
	}
	//! Set the current coordinate system from its key
	void setCurrentCoordinateSystemKey(QString key);
	//! Called when user wants to change recent search list size
	void setRecentSearchSize(int maxSize);

	void setCoordinateSystem(int csID);
	void populateCoordinateSystemsList();
	void populateCoordinateAxis(); // Called when axes data is changed
	void populateCoordinateData(); // Called when axes data and values are changed
	void populateRecentSearch();

public:
	//! Get the current coordinate system
	SearchDialog::CoordinateSystem getCurrentCoordinateSystem() const
	{
	    return currentCoordinateSystem;
	}
	//! Get the current coordinate system key
	QString getCurrentCoordinateSystemKey(void) const;
	//! Returns current max size of recent search list
	int  getRecentSearchSize () const { return recentObjectSearchesData.maxSize;}

protected:
	Ui_searchDialogForm* ui;
	//! Initialize the dialog widgets and connect the signals/slots
	void createDialogContent() override;

private slots:
	void greekLetterClicked();
	//! Query SIMBAD for data at the J2000.0 coordinates of the selected object.
	void lookupCoordinates();
	//! Signal handler
	void clearSimbadText(StelModule::StelModuleSelectAction);
	//! Called when the current simbad query status changes
	void onSimbadStatusChanged();
	//! Called when the user changed the input text
	void onSearchTextChanged(const QString& text);

	void gotoObject();
	void gotoObject(const ObjectFound& obj);
	// for going from list views
	void gotoObjectFromSearchResults(const QModelIndex &modelIndex);
	void gotoObjectFromObjectsList(const QModelIndex &modelIndex);

	void searchListClear();
	void refreshFocus(bool state);

	//! Called when the user edit the manual position controls
	void manualPositionChanged();

	//! Whether to use SIMBAD for searches or not.
	void enableSimbadSearch(bool enable);

	//! Whether to use autofill for start of words or not.
	void enableStartOfWordsAutofill(bool enable);

	//! Whether to use sorting by string length or not
	void enableSortingByLength(bool enable);

	//! Whether to use lock position when coordinates are used or not.
	void enableLockPosition(bool enable);

        //! Whether to use automatic closing dialog when search element is selected.
        void enableAutoClosing(bool enable);

	//! Whether to show FOV center marker when coordinates are used or not.
	void enableFOVCenterMarker(bool enable);

	//! Called when a SIMBAD server is selected in the list.
	void selectSimbadServer(int index);

	//! Called when new type of objects selected in list view tab
	void updateListView(int index);

	// retranslate/recreate tab
	void updateListTab();

	void showContextMenu(const QPoint &pt);

	void pasteAndGo();

	void changeTab(int index);

	void setSimbadQueryDist(int dist);
	void setSimbadQueryCount(int count);
	void setSimbadGetsIds(bool b);
	void setSimbadGetsSpec(bool b);
	void setSimbadGetsMorpho(bool b);
	void setSimbadGetsTypes(bool b);
	void setSimbadGetsDims(bool b);

	//! Update recent list's max size
	void recentSearchSizeEditingFinished();

	//! Clear recent list's data
	void recentSearchClearDataClicked();

	//! Setting coordinates of the center of screen in spinboxes (following axes of current coordinate system)
	void setCenterOfScreenCoordinates();

private:
	bool simbadSearchEnabled() const {return useSimbad;}
	int  getSimbadQueryDist () const { return simbadDist;}
	int  getSimbadQueryCount() const { return simbadCount;}
	bool getSimbadGetsIds   () const { return simbadGetIds;}
	bool getSimbadGetsSpec  () const { return simbadGetSpec;}
	bool getSimbadGetsMorpho() const { return simbadGetMorpho;}
	bool getSimbadGetsTypes () const { return simbadGetTypes;}
	bool getSimbadGetsDims  () const { return simbadGetDims;}

	class SimbadSearcher* simbadSearcher;
	class SimbadLookupReply* simbadReply;
	std::set<SimbadSearcher::Result> simbadResults; //! Simbad object name, type, and J2000.0 coordinates
	//! Type and ID of the objects found in the local catalogs for the current search text.
	//! SIMBAD results for the same objects are not listed again.
	QSet<QString> localMatchKeys;
	//! Stop the SIMBAD lookup in progress, if any, without reporting it.
	void cancelSimbadLookup();
	class StelObjectMgr* objectMgr;
	class QSettings* conf;
	QStringListModel* listModel;
	QSortFilterProxyModel *proxyModel;

	//! Text selection last seen in the search box. Remembered when the box loses
	//! focus (clicking a Greek letter button can clear the live selection), so
	//! that the clicked letter still replaces the selected text.
	int savedSelectionStart = -1;
	int savedSelectionLength = 0;

	bool useStartOfWords = false;
	bool useLengthSorting = false;
	bool useLockPosition = true;
	bool useSimbad = true;
	bool useFOVCenterMarker = true;
	bool fovCenterMarkerState;
	bool useAutoClosing = true;
	//! URL of the server used for SIMBAD queries.
	QString simbadServerUrl;

	//! Properties for SIMBAD position query
	int  simbadDist = 30;      //!< Distance from queried coordinates
	int  simbadCount = 3;     //!< At max, retrieve so many results
	bool simbadGetIds = true;    //!< get all IDs for object
	bool simbadGetSpec = false;   //!< get spectral data
	bool simbadGetMorpho = false; //!< get morphological description
	bool simbadGetTypes = false;  //!< get object types
	bool simbadGetDims = false;   //!< get dimensions

	void populateSimbadServerList();

	// The current coordinate system
	CoordinateSystem currentCoordinateSystem;

	// Properties for "recent object searches"
	CompletionListModel* searchListModel;
	RecentObjectSearches recentObjectSearchesData;
	QString recentObjectSearchesJsonPath;

	//! Add to list: called from gotoObject(const QString& nameI18n)
	void updateRecentSearchList(const ObjectFound& obj);

	//! Get data from previous session
	void loadRecentSearches();
	//! Save to file after each search
	void saveRecentSearches();
	//! Shrink list if needed
	void adjustRecentList(int maxSize);
	//! Display search per user preference
	QVector<ObjectFound> combineMatches(QVector<ObjectFound>& recentMatches, QVector<ObjectFound>& matches, const int maxItemCount) const;
	//! Update searches result display and reset selectedIdx = 0
	void resetSearchResultDisplay(const QVector<ObjectFound>& allMatches, const QVector<ObjectFound>& recentMatches);
	//! Decide if push button should be enabled
	void setPushButtonGotoSearch();
	//! Default maxNbItem when matching objects
	int defaultMaxSize = 20;
	//! Enable if recent list size is greater than 0
	void setRecentSearchClearDataPushButton();

public:
	static QString extSearchText;

	//! Find and return the list of at most maxNbItem objects auto-completing the passed object name.
	//! @param maxNbItem the maximum number of returned object names.
	//! @param useStartOfWords the autofill mode for returned objects names
	//! @return a list of matching object names by order of recent searches, or an empty list if nothing match
	QVector<ObjectFound> listMatchingRecentObjects(const QString& objPrefix, int maxNbItem=20, bool useStartOfWords=false) const;
};

#endif // _SEARCHDIALOG_HPP

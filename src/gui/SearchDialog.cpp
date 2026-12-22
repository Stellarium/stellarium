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

#include "Dialog.hpp"
#include "SearchDialog.hpp"
#include "ui_searchDialogGui.h"
#include "StelApp.hpp"
#include "StelCore.hpp"
#include "StelModuleMgr.hpp"
#include "StelMovementMgr.hpp"
#include "StelLocaleMgr.hpp"
#include "StelTranslator.hpp"
#include "Planet.hpp"
#include "SpecialMarkersMgr.hpp"
#include "CustomObjectMgr.hpp"
#include "SolarSystem.hpp"
#include "NomenclatureMgr.hpp"
#include "StelSkyCultureMgr.hpp"

#include "StelObjectMgr.hpp"
#include "StelGui.hpp"
#include "StelUtils.hpp"

#include "StelFileMgr.hpp"
#include "StelJsonParser.hpp"

#include <QDebug>
#include <QFrame>
#include <QLabel>
#include <QPushButton>
#include <QSettings>
#include <QString>
#include <QStringList>
#include <QtAlgorithms>
#include <QTextEdit>
#include <QLineEdit>
#include <QComboBox>
#include <QMenu>
#include <QMetaEnum>
#include <QClipboard>
#include <QSortFilterProxyModel>
#include <QStringListModel>
#include <QFileDialog>
#include <QDir>
#include <QSet>
#include <QDialog>
#include <QAbstractItemModel>

namespace
{
enum ModelRole
{
	ObjectNameRole = Qt::UserRole,
	SearchableTypeRole,
	UserVisibleTypeRole,
	ObjectRole,
};

// Identifies an object whatever name it was found by, e.g. "α CMa" and "HIP 32349"
QString objectKey(const StelObjectP& obj)
{
	return obj->getType() + '/' + obj->getID();
}
}

// Start of members for class CompletionListModel
CompletionListModel::CompletionListModel(QObject* parent):
	QStringListModel(parent),
	selectedIdx(0)
{
}

CompletionListModel::CompletionListModel(const QStringList &string, QObject* parent):
	QStringListModel(string, parent),
	selectedIdx(0)
{
}

CompletionListModel::~CompletionListModel()
{
}

void CompletionListModel::setValues(const QVector<ObjectFound>& v, const QVector<ObjectFound>& rv)
{
	values=v;
	recentValues=rv;
	updateText();
}

void CompletionListModel::appendRecentValues(const QVector<ObjectFound>& v)
{
	recentValues+=v;
}

void CompletionListModel::appendValues(const QVector<ObjectFound>& v)
{
	values+=v;
	updateText();
}

void CompletionListModel::clearValues()
{
	// Default: Show recent values
	values.clear();
	values = recentValues;
	selectedIdx=0;
	updateText();
}

ObjectFound CompletionListModel::getSelected() const
{
	if (values.isEmpty()) return {};
	return values.at(selectedIdx);
}

void CompletionListModel::selectNext()
{
	++selectedIdx;
	if (selectedIdx>=values.size())
		selectedIdx=0;
	updateText();
}

void CompletionListModel::selectPrevious()
{
	--selectedIdx;
	if (selectedIdx<0)
		selectedIdx = values.size()-1;
	updateText();
}

void CompletionListModel::selectFirst()
{
	selectedIdx=0;
	updateText();
}

void CompletionListModel::updateText()
{
	QStringList lst;
	for (const auto& v : std::as_const(values))
		lst << v.name;
	setStringList(lst);
}

QVariant CompletionListModel::data(const QModelIndex &index, int role) const
{
	if (!index.isValid())
	    return QVariant();

	const auto obj = values.value(index.row());

	switch(role)
	{
	case Qt::DisplayRole:
		if(obj.isSimbad)
		{
			if(obj.userVisibleType.isEmpty())
				return QString("%1 (SIMBAD)").arg(obj.name);
			else
				return QString("%1 (SIMBAD; %2)").arg(obj.name, qc_(obj.userVisibleType, "SIMBAD object type"));
		}
		else
		{
			return QString("%1 (%2)").arg(obj.name, obj.userVisibleType);
		}
	case ObjectNameRole:
		return obj.name;
	case UserVisibleTypeRole:
		return obj.userVisibleType;
	case SearchableTypeRole:
		return obj.searchableType;
	case ObjectRole:
		return QVariant::fromValue(obj);
	case Qt::FontRole:
	{
		// Bold recent objects
		auto font = QGuiApplication::font();
		const bool toBold = recentValues.contains(obj);
		font.setBold(toBold);
		return font;
	}
	case Qt::EditRole:
		// For EditRole, return the original name too
		return obj.name;
	}

	return QVariant();
}

// Start of members for class SearchDialog

const char* SearchDialog::DEF_SIMBAD_URL = "https://simbad.cds.unistra.fr/";
//SearchDialog::SearchDialogStaticData SearchDialog::staticData;
QString SearchDialog::extSearchText = "";

SearchDialog::SearchDialog(QObject* parent)
	: StelDialog("Search", parent)
	, simbadReply(nullptr)
	, listModel(nullptr)
	, proxyModel(nullptr)
{
	setObjectName("SearchDialog");
	ui = new Ui_searchDialogForm;
	simbadSearcher = new SimbadSearcher(this);
	objectMgr = GETSTELMODULE(StelObjectMgr);
	Q_ASSERT(objectMgr);

	StelApp::getInstance().getStelPropertyManager()->registerObject(this);
	conf = StelApp::getInstance().getSettings();
	enableSimbadSearch(conf->value("search/flag_search_online", useSimbad).toBool());
	useStartOfWords = conf->value("search/flag_start_words", useStartOfWords).toBool();
	useLengthSorting = conf->value("search/flag_sorting_length", useLengthSorting).toBool();
	useLockPosition = conf->value("search/flag_lock_position", useLockPosition).toBool();
	useFOVCenterMarker = conf->value("search/flag_fov_center_marker", useFOVCenterMarker).toBool();
	fovCenterMarkerState = GETSTELMODULE(SpecialMarkersMgr)->getFlagFOVCenterMarker();
	simbadServerUrl = conf->value("search/simbad_server_url", DEF_SIMBAD_URL).toString();
	useAutoClosing = conf->value("search/flag_auto_closing", useAutoClosing).toBool();
	setCurrentCoordinateSystemKey(conf->value("search/coordinate_system", "equatorialJ2000").toString());	

	setSimbadQueryDist( conf->value("search/simbad_query_dist",       simbadDist).toInt());
	setSimbadQueryCount(conf->value("search/simbad_query_count",      simbadCount).toInt());
	setSimbadGetsIds(   conf->value("search/simbad_query_IDs",        simbadGetIds).toBool());
	setSimbadGetsSpec(  conf->value("search/simbad_query_spec",       simbadGetSpec).toBool());
	setSimbadGetsMorpho(conf->value("search/simbad_query_morpho",     simbadGetMorpho).toBool());
	setSimbadGetsTypes( conf->value("search/simbad_query_types",      simbadGetTypes).toBool());
	setSimbadGetsDims(  conf->value("search/simbad_query_dimensions", simbadGetDims).toBool());

	// Init CompletionListModel
	searchListModel = new CompletionListModel();
	searchListModel->setObjectMgr(objectMgr);

	// Find recent object search data file
	recentObjectSearchesJsonPath = StelFileMgr::findFile("data", static_cast<StelFileMgr::Flags>(StelFileMgr::Directory | StelFileMgr::Writable)) + "/recentObjectSearches.json";
}

SearchDialog::~SearchDialog()
{
	delete ui;
	if (simbadReply)
	{
		simbadReply->deleteLater();
		simbadReply = nullptr;
	}
}

void SearchDialog::retranslate()
{
	if (dialog)
	{
		QString text(ui->lineEditSearchSkyObject->text());
		ui->retranslateUi(dialog);
		ui->lineEditSearchSkyObject->setText(text);
		populateSimbadServerList();
		populateCoordinateSystemsList();
		populateCoordinateAxis();
		populateRecentSearch();
		updateListTab();
	}
}

void SearchDialog::setCurrentCoordinateSystemKey(QString key)
{
	const QMetaEnum& en = SearchDialog::metaObject()->enumerator(SearchDialog::metaObject()->indexOfEnumerator("CoordinateSystem"));
	CoordinateSystem coordSystem = static_cast<CoordinateSystem>(en.keyToValue(key.toLatin1().data()));
	if (coordSystem<0)
	{
		qWarning() << "[Search Tool] Unknown coordinate system: " << key << "setting \"equatorialJ2000\" instead";
		coordSystem = equatorialJ2000;
	}
	setCurrentCoordinateSystem(coordSystem);
}

QString SearchDialog::getCurrentCoordinateSystemKey() const
{
	return metaObject()->enumerator(metaObject()->indexOfEnumerator("CoordinateSystem")).key(currentCoordinateSystem);
}

void SearchDialog::populateCoordinateSystemsList()
{
	Q_ASSERT(ui->coordinateSystemComboBox);

	QComboBox* csys = ui->coordinateSystemComboBox;

	//Save the current selection to be restored later
	csys->blockSignals(true);
	int index = csys->currentIndex();
	QVariant selectedSystemId = csys->itemData(index);
	csys->clear();
	//For each coordinate system, display the localized name and store the key as user
	//data. Unfortunately, there's no other way to do this than with a cycle.
	csys->addItem(qc_("Equatorial (J2000.0)", "coordinate system"), "equatorialJ2000");
	csys->addItem(qc_("Equatorial", "coordinate system"), "equatorial");
	csys->addItem(qc_("Horizontal", "coordinate system"), "horizontal");
	csys->addItem(qc_("Galactic", "coordinate system"), "galactic");
	csys->addItem(qc_("Supergalactic", "coordinate system"), "supergalactic");
	csys->addItem(qc_("Ecliptic", "coordinate system"), "ecliptic");
	csys->addItem(qc_("Ecliptic (J2000.0)", "coordinate system"), "eclipticJ2000");

	//Restore the selection
	index = csys->findData(selectedSystemId, Qt::UserRole, Qt::MatchCaseSensitive);
	csys->setCurrentIndex(index);
	csys->blockSignals(false);
}

void SearchDialog::populateCoordinateData()
{
	setCenterOfScreenCoordinates();
	populateCoordinateAxis();
}

void SearchDialog::populateCoordinateAxis()
{
	bool withDecimalDegree = StelApp::getInstance().getFlagUseDecDegreesCoords();
	bool usePolarDistance = StelApp::getInstance().getFlagPolarDistanceUsage();
	bool xnormal = true;
	QPair<double, double> minMaxLimits = usePolarDistance ? qMakePair(0., 180.) : qMakePair(-90., 90.);

	ui->AxisXSpinBox->setDecimals(2);
	ui->AxisYSpinBox->setDecimals(2);

	// Allow rotating through longitudinal coordinates, but stop at poles.
	ui->AxisXSpinBox->setMinimum(  0., true);
	ui->AxisXSpinBox->setMaximum(360., true);
	ui->AxisXSpinBox->setWrapping(true);
	ui->AxisYSpinBox->setMinimum(minMaxLimits.first, true);
	ui->AxisYSpinBox->setMaximum(minMaxLimits.second, true);
	ui->AxisYSpinBox->setWrapping(false);

	switch (getCurrentCoordinateSystem()) {		
		case equatorialJ2000:
		case equatorial:
		{
			ui->AxisXLabel->setText(q_("Right ascension"));
			ui->AxisXSpinBox->setDisplayFormat(AngleSpinBox::HMSLetters);
			ui->AxisXSpinBox->setPrefixType(AngleSpinBox::Normal);
			ui->AxisYLabel->setText(usePolarDistance ? q_("Polar distance") : q_("Declination"));
			ui->AxisYSpinBox->setDisplayFormat(AngleSpinBox::DMSSymbols);
			ui->AxisYSpinBox->setPrefixType(AngleSpinBox::NormalPlus);
			xnormal = true;
			break;
		}
		case horizontal:
		{
			ui->AxisXLabel->setText(q_("Azimuth"));
			ui->AxisXSpinBox->setDisplayFormat(AngleSpinBox::DMSSymbolsUnsigned);
			ui->AxisXSpinBox->setPrefixType(AngleSpinBox::NormalPlus);
			ui->AxisYLabel->setText(q_("Altitude"));
			ui->AxisYSpinBox->setDisplayFormat(AngleSpinBox::DMSSymbols);
			ui->AxisYSpinBox->setPrefixType(AngleSpinBox::NormalPlus);
			xnormal = false;
			break;
		}
		case ecliptic:
		case eclipticJ2000:
		case galactic:
		case supergalactic:
		{
			ui->AxisXLabel->setText(q_("Longitude"));
			ui->AxisXSpinBox->setDisplayFormat(AngleSpinBox::DMSSymbolsUnsigned);
			ui->AxisXSpinBox->setPrefixType(AngleSpinBox::NormalPlus);
			ui->AxisYLabel->setText(q_("Latitude"));
			ui->AxisYSpinBox->setDisplayFormat(AngleSpinBox::DMSSymbols);
			ui->AxisYSpinBox->setPrefixType(AngleSpinBox::NormalPlus);
			xnormal = false;
			break;
		}
	}

	if (withDecimalDegree)
	{
		ui->AxisXSpinBox->setDecimals(5);
		ui->AxisYSpinBox->setDecimals(5);
		ui->AxisXSpinBox->setDisplayFormat(AngleSpinBox::DecimalDeg);
		ui->AxisYSpinBox->setDisplayFormat(AngleSpinBox::DecimalDeg);
		ui->AxisXSpinBox->setPrefixType(AngleSpinBox::NormalPlus);
	}
	else
	{
		if (xnormal)
			ui->AxisXSpinBox->setPrefixType(AngleSpinBox::Normal);
	}
}

void SearchDialog::setCoordinateSystem(int csID)
{
	QString currentCoordinateSystemID = ui->coordinateSystemComboBox->itemData(csID).toString();
	setCurrentCoordinateSystemKey(currentCoordinateSystemID);
	populateCoordinateAxis();
	ui->AxisXSpinBox->setRadians(0.);
	ui->AxisYSpinBox->setRadians(0.);
	conf->setValue("search/coordinate_system", currentCoordinateSystemID);
	setCenterOfScreenCoordinates();
}

// Initialize the dialog widgets and connect the signals/slots
void SearchDialog::createDialogContent()
{
	ui->setupUi(dialog);
	connect(&StelApp::getInstance(), &StelApp::languageChanged, this, &SearchDialog::retranslate);
	connect(&StelApp::getInstance(), &StelApp::flagUseDecDegreesCoordsChanged, this, &SearchDialog::populateCoordinateAxis);
	connect(&StelApp::getInstance(), &StelApp::flagUsePolarDistanceChanged,   this, &SearchDialog::populateCoordinateData);
	connect(ui->titleBar, &TitleBar::closeClicked, this, &StelDialog::close);
	connect(ui->titleBar, &TitleBar::movedTo, this, &SearchDialog::handleMovedTo);
	connect(ui->lineEditSearchSkyObject, &QLineEdit::textChanged, this, &SearchDialog::onSearchTextChanged);
	connect(ui->lineEditSearchSkyObject, &QLineEdit::selectionChanged, this, [this]()
	{
		QLineEdit* edit = ui->lineEditSearchSkyObject;
		if (edit->hasSelectedText())
		{
			savedSelectionStart = edit->selectionStart();
			savedSelectionLength = edit->selectedText().size();
		}
		else if (edit->hasFocus())
		{
			savedSelectionStart = -1;
			savedSelectionLength = 0;
		}
	});
	connect(ui->simbadCooQueryButton, &QPushButton::clicked, this, &SearchDialog::lookupCoordinates);
	connect(GETSTELMODULE(StelObjectMgr), &StelObjectMgr::selectedObjectChanged, this, &SearchDialog::clearSimbadText);
	connect(ui->pushButtonGotoSearchSkyObject, &QPushButton::clicked, this, qOverload<>(&SearchDialog::gotoObject));
	onSearchTextChanged(ui->lineEditSearchSkyObject->text());
	connect(ui->lineEditSearchSkyObject, &QLineEdit::returnPressed, this, qOverload<>(&SearchDialog::gotoObject));
	connect(ui->lineEditSearchSkyObject, &QLineEdit::customContextMenuRequested, this, &SearchDialog::showContextMenu);

	ui->lineEditSearchSkyObject->installEventFilter(this);	

	// Kinetic scrolling
	kineticScrollingList << ui->objectsListView;
	StelGui* gui= dynamic_cast<StelGui*>(StelApp::getInstance().getGui());
	if (gui)
	{
		enableKineticScrolling(gui->getFlagUseKineticScrolling());
		connect(gui, &StelGui::flagUseKineticScrollingChanged, this, &SearchDialog::enableKineticScrolling);
	}

	populateCoordinateSystemsList();
	populateCoordinateAxis();
	int idx = ui->coordinateSystemComboBox->findData(getCurrentCoordinateSystemKey(), Qt::UserRole, Qt::MatchCaseSensitive);
	if (idx==-1) // Use equatorialJ2000 as default
		idx = ui->coordinateSystemComboBox->findData(QVariant("equatorialJ2000"), Qt::UserRole, Qt::MatchCaseSensitive);
	ui->coordinateSystemComboBox->setCurrentIndex(idx);
	connect(ui->coordinateSystemComboBox, qOverload<int>(&QComboBox::currentIndexChanged), this, &SearchDialog::setCoordinateSystem);
	connect(ui->AxisXSpinBox, &AngleSpinBox::valueChanged, this, &SearchDialog::manualPositionChanged);
	connect(ui->AxisYSpinBox, &AngleSpinBox::valueChanged, this, &SearchDialog::manualPositionChanged);
	connect(ui->goPushButton, &QToolButton::clicked, this, &SearchDialog::manualPositionChanged);
	// following the current direction of FOV
	connect(GETSTELMODULE(StelMovementMgr), &StelMovementMgr::currentDirectionChanged, this, &SearchDialog::setCenterOfScreenCoordinates);
	setCenterOfScreenCoordinates();
	
	connect(ui->alphaPushButton,   &QPushButton::clicked, this, &SearchDialog::greekLetterClicked);
	connect(ui->betaPushButton,    &QPushButton::clicked, this, &SearchDialog::greekLetterClicked);
	connect(ui->gammaPushButton,   &QPushButton::clicked, this, &SearchDialog::greekLetterClicked);
	connect(ui->deltaPushButton,   &QPushButton::clicked, this, &SearchDialog::greekLetterClicked);
	connect(ui->epsilonPushButton, &QPushButton::clicked, this, &SearchDialog::greekLetterClicked);
	connect(ui->zetaPushButton,    &QPushButton::clicked, this, &SearchDialog::greekLetterClicked);
	connect(ui->etaPushButton,     &QPushButton::clicked, this, &SearchDialog::greekLetterClicked);
	connect(ui->thetaPushButton,   &QPushButton::clicked, this, &SearchDialog::greekLetterClicked);
	connect(ui->iotaPushButton,    &QPushButton::clicked, this, &SearchDialog::greekLetterClicked);
	connect(ui->kappaPushButton,   &QPushButton::clicked, this, &SearchDialog::greekLetterClicked);
	connect(ui->lambdaPushButton,  &QPushButton::clicked, this, &SearchDialog::greekLetterClicked);
	connect(ui->muPushButton,      &QPushButton::clicked, this, &SearchDialog::greekLetterClicked);
	connect(ui->nuPushButton,      &QPushButton::clicked, this, &SearchDialog::greekLetterClicked);
	connect(ui->xiPushButton,      &QPushButton::clicked, this, &SearchDialog::greekLetterClicked);
	connect(ui->omicronPushButton, &QPushButton::clicked, this, &SearchDialog::greekLetterClicked);
	connect(ui->piPushButton,      &QPushButton::clicked, this, &SearchDialog::greekLetterClicked);
	connect(ui->rhoPushButton,     &QPushButton::clicked, this, &SearchDialog::greekLetterClicked);
	connect(ui->sigmaPushButton,   &QPushButton::clicked, this, &SearchDialog::greekLetterClicked);
	connect(ui->tauPushButton,     &QPushButton::clicked, this, &SearchDialog::greekLetterClicked);
	connect(ui->upsilonPushButton, &QPushButton::clicked, this, &SearchDialog::greekLetterClicked);
	connect(ui->phiPushButton,     &QPushButton::clicked, this, &SearchDialog::greekLetterClicked);
	connect(ui->chiPushButton,     &QPushButton::clicked, this, &SearchDialog::greekLetterClicked);
	connect(ui->psiPushButton,     &QPushButton::clicked, this, &SearchDialog::greekLetterClicked);
	connect(ui->omegaPushButton,   &QPushButton::clicked, this, &SearchDialog::greekLetterClicked);

        connectBoolProperty(ui->simbadGroupBox,        "SearchDialog.useSimbad");
	connectIntProperty(ui->searchRadiusSpinBox,    "SearchDialog.simbadDist");
	connectIntProperty(ui->resultsSpinBox,         "SearchDialog.simbadCount");
	connectBoolProperty(ui->allIDsCheckBox,        "SearchDialog.simbadGetIds");
	connectBoolProperty(ui->spectralClassCheckBox, "SearchDialog.simbadGetSpec");
	connectBoolProperty(ui->morphoCheckBox,        "SearchDialog.simbadGetMorpho");
	connectBoolProperty(ui->typesCheckBox,         "SearchDialog.simbadGetTypes");
	connectBoolProperty(ui->dimsCheckBox,          "SearchDialog.simbadGetDims");

	populateSimbadServerList();
	idx = ui->serverListComboBox->findData(simbadServerUrl, Qt::UserRole, Qt::MatchCaseSensitive);
	if (idx==-1) // Use University of Strasbourg as default
		idx = ui->serverListComboBox->findData(QVariant(DEF_SIMBAD_URL), Qt::UserRole, Qt::MatchCaseSensitive);
	ui->serverListComboBox->setCurrentIndex(idx);
	connect(ui->serverListComboBox, qOverload<int>(&QComboBox::currentIndexChanged), this, &SearchDialog::selectSimbadServer);

	connect(ui->checkBoxUseStartOfWords, &QCheckBox::clicked, this, &SearchDialog::enableStartOfWordsAutofill);
	ui->checkBoxUseStartOfWords->setChecked(useStartOfWords);
	connect(ui->checkBoxUseSortingByLength, &QCheckBox::clicked, this, &SearchDialog::enableSortingByLength);
	ui->checkBoxUseSortingByLength->setChecked(useLengthSorting);

	connect(ui->checkBoxFOVCenterMarker, &QCheckBox::clicked, this, &SearchDialog::enableFOVCenterMarker);
	ui->checkBoxFOVCenterMarker->setChecked(useFOVCenterMarker);

	connect(ui->checkBoxLockPosition, &QCheckBox::clicked, this, &SearchDialog::enableLockPosition);
	ui->checkBoxLockPosition->setChecked(useLockPosition);

        connect(ui->checkBoxAutoClosing, &QCheckBox::clicked, this, &SearchDialog::enableAutoClosing);
        ui->checkBoxAutoClosing->setChecked(useAutoClosing);

	// list views initialization
	listModel = new QStringListModel(this);
	proxyModel = new QSortFilterProxyModel(ui->objectsListView);
	proxyModel->setSourceModel(listModel);
	proxyModel->sort(0, Qt::AscendingOrder);
	proxyModel->setFilterCaseSensitivity(Qt::CaseInsensitive);
	ui->objectsListView->setModel(proxyModel);

	connect(ui->objectTypeComboBox, qOverload<int>(&QComboBox::activated), this, &SearchDialog::updateListView);
	connect(ui->searchInListLineEdit, &QLineEdit::textChanged, proxyModel, &QSortFilterProxyModel::setFilterWildcard);
	connect(ui->searchInEnglishCheckBox, &QCheckBox::toggled, this, &SearchDialog::updateListTab);
	QAction *clearAction = ui->searchInListLineEdit->addAction(QIcon(":/graphicGui/uieBackspaceInputButton.png"), QLineEdit::ActionPosition::TrailingPosition);
	connect(clearAction, &QAction::triggered, this, &SearchDialog::searchListClear);
	updateListTab();

	connect(ui->tabWidget, &QTabWidget::currentChanged, this, &SearchDialog::changeTab);
	connect(this, &SearchDialog::visibleChanged, this, &SearchDialog::refreshFocus);
	connect(StelApp::getInstance().getCore(), &StelCore::updateSearchLists, this, &SearchDialog::updateListTab);
	connect(GETSTELMODULE(NomenclatureMgr), &NomenclatureMgr::flagShowNomenclatureChanged, this, &SearchDialog::updateListTab);
	connect(&StelApp::getInstance().getSkyCultureMgr(), &StelSkyCultureMgr::currentSkyCultureIDChanged, this, &SearchDialog::updateListTab);

	// Get data from previous session
	loadRecentSearches();

	// Create list model view
	ui->searchListView->setModel(searchListModel);

	// Auto display recent searches
	const auto recentMatches = listMatchingRecentObjects("", recentObjectSearchesData.maxSize, useStartOfWords);
	resetSearchResultDisplay(recentMatches, recentMatches);
	setPushButtonGotoSearch();

	// Update max size of "recent object searches"
	connect(ui->recentSearchSizeSpinBox, &QSpinBox::editingFinished, this, &SearchDialog::recentSearchSizeEditingFinished);
	// Clear data from recent search object
	connect(ui->recentSearchClearDataPushButton, &QToolButton::clicked, this, &SearchDialog::recentSearchClearDataClicked);
	populateRecentSearch();
}

void SearchDialog::populateRecentSearch()
{
	// Tooltip for recentSearchSizeSpinBox
	QString toolTipComment = QString("%1: %2 | %3: %4 - %5 %6")
			.arg(qc_("Default", "search tool"))
			.arg(defaultMaxSize)
			.arg(qc_("Range", "search tool"))
			.arg(ui->recentSearchSizeSpinBox->minimum())
			.arg(ui->recentSearchSizeSpinBox->maximum())
			.arg(qc_("searches", "search tool"));
	ui->recentSearchSizeSpinBox->setToolTip(toolTipComment);
	setRecentSearchClearDataPushButton();
}

void SearchDialog::refreshFocus(bool state)
{
	if (state)
		ui->lineEditSearchSkyObject->setFocus();
}

void SearchDialog::changeTab(int index)
{
	if (index==0) // Search Tab
		ui->lineEditSearchSkyObject->setFocus();

	if (index==2) // Position
	{
		setCenterOfScreenCoordinates();
		if (useFOVCenterMarker)
			GETSTELMODULE(SpecialMarkersMgr)->setFlagFOVCenterMarker(true);
	}
	else
		GETSTELMODULE(SpecialMarkersMgr)->setFlagFOVCenterMarker(fovCenterMarkerState);

	if (index==3) // Lists
	{
		updateListTab();
		ui->searchInListLineEdit->setFocus();
	}
}

void SearchDialog::enableSimbadSearch(bool enable)
{
	useSimbad = enable;
	conf->setValue("search/flag_search_online", useSimbad);
	if (dialog && ui->simbadStatusLabel) ui->simbadStatusLabel->clear();
	if (dialog && ui->simbadCooStatusLabel) ui->simbadCooStatusLabel->clear();	
	if (dialog && ui->simbadTab) ui->simbadTab->setEnabled(enable);
	emit simbadUseChanged(enable);
}

void SearchDialog::setSimbadQueryDist(int dist)
{
	simbadDist=dist;
	conf->setValue("search/simbad_query_dist", simbadDist);
	emit simbadQueryDistChanged(dist);
}

void SearchDialog::setSimbadQueryCount(int count)
{
	simbadCount=count;
	conf->setValue("search/simbad_query_count", simbadCount);
	emit simbadQueryCountChanged(count);
}
void SearchDialog::setSimbadGetsIds(bool b)
{
	simbadGetIds=b;
	conf->setValue("search/simbad_query_IDs", b);
	emit simbadGetsIdsChanged(b);
}

void SearchDialog::setSimbadGetsSpec(bool b)
{
	simbadGetSpec=b;
	conf->setValue("search/simbad_query_spec", b);
	emit simbadGetsSpecChanged(b);
}

void SearchDialog::setSimbadGetsMorpho(bool b)
{
	simbadGetMorpho=b;
	conf->setValue("search/simbad_query_morpho", b);
	emit simbadGetsMorphoChanged(b);
}

void SearchDialog::setSimbadGetsTypes(bool b)
{
	simbadGetTypes=b;
	conf->setValue("search/simbad_query_types", b);
	emit simbadGetsTypesChanged(b);
}

void SearchDialog::setSimbadGetsDims(bool b)
{
	simbadGetDims=b;
	conf->setValue("search/simbad_query_dimensions", b);
	emit simbadGetsDimsChanged(b);
}

void SearchDialog::recentSearchSizeEditingFinished()
{
	// Update max size in dialog and user data
	int maxSize = ui->recentSearchSizeSpinBox->value();
	setRecentSearchSize(maxSize);
	// maxSize = recentObjectSearchesData.maxSize; // Might not be the same. BUT USELESS call, dead store!

	// Save maxSize to user's data
	saveRecentSearches();

	// Update search result on "Object" tab
	onSearchTextChanged(ui->lineEditSearchSkyObject->text());
}

void SearchDialog::recentSearchClearDataClicked()
{
	// Clear recent list from current run
	recentObjectSearchesData.recentList.clear();

	// Save empty list to user's data file
	saveRecentSearches();

	// Remove all SIMBAD's objects and save empty list to user's data file
	GETSTELMODULE(CustomObjectMgr)->removePersistentObjects();

	// Update search result on "Object" tab
	onSearchTextChanged(ui->lineEditSearchSkyObject->text());
}

void SearchDialog::setRecentSearchClearDataPushButton()
{
	// Enable clear button if recent list is not empty
	bool toEnable = !recentObjectSearchesData.recentList.isEmpty();
	ui->recentSearchClearDataPushButton->setEnabled(toEnable);
	// Tool tip depends on recent list size
	QString toolTipText = toEnable ? q_("Clear search history: delete all search objects data") : q_("Clear search history: no data to delete");
	ui->recentSearchClearDataPushButton->setToolTip(toolTipText);
}

void SearchDialog::enableStartOfWordsAutofill(bool enable)
{
	useStartOfWords = enable;
	conf->setValue("search/flag_start_words", useStartOfWords);

	// Update search result on "Object" tab
	onSearchTextChanged(ui->lineEditSearchSkyObject->text());
}

void SearchDialog::enableSortingByLength(bool enable)
{
	useLengthSorting = enable;
	conf->setValue("search/flag_sorting_length", useLengthSorting);

	// Update search result on "Object" tab
	onSearchTextChanged(ui->lineEditSearchSkyObject->text());
}

void SearchDialog::enableLockPosition(bool enable)
{
	useLockPosition = enable;
	conf->setValue("search/flag_lock_position", useLockPosition);
}

void SearchDialog::enableAutoClosing(bool enable)
{
        useAutoClosing = enable;
        conf->setValue("search/flag_auto_closing", useAutoClosing);
}

void SearchDialog::enableFOVCenterMarker(bool enable)
{
	useFOVCenterMarker = enable;
	fovCenterMarkerState = GETSTELMODULE(SpecialMarkersMgr)->getFlagFOVCenterMarker();
	conf->setValue("search/flag_fov_center_marker", useFOVCenterMarker);
}

void SearchDialog::setSimpleStyle()
{
	ui->AxisXSpinBox->setVisible(false);
	ui->AxisXSpinBox->setVisible(false);
	ui->simbadStatusLabel->setVisible(false);
	ui->simbadCooStatusLabel->setVisible(false);
	ui->AxisXLabel->setVisible(false);
	ui->AxisYLabel->setVisible(false);
	ui->coordinateSystemLabel->setVisible(false);
	ui->coordinateSystemComboBox->setVisible(false);
}

void SearchDialog::setCenterOfScreenCoordinates()
{
	StelCore *core = StelApp::getInstance().getCore();
	bool usePolarDistance = StelApp::getInstance().getFlagPolarDistanceUsage();
        const auto projector = core->getProjection(StelCore::FrameJ2000, StelCore::RefractionMode::RefractionOff);
	Vector2<qreal> cpos = projector->getViewportCenter();
	Vec3d centerPos;
	projector->unProject(cpos[0], cpos[1], centerPos);
	double spinLong =0., spinLat = 0.;

	// Getting coordinates (in radians) of position of the center of the screen
	switch (getCurrentCoordinateSystem())
	{
		case equatorialJ2000:
		{
			StelUtils::rectToSphe(&spinLong, &spinLat, centerPos);
			if (usePolarDistance)
				spinLat = M_PI_2 - spinLat;
			break;
		}
		case equatorial:
		{
			StelUtils::rectToSphe(&spinLong, &spinLat, core->j2000ToEquinoxEqu(centerPos, StelCore::RefractionOff));
			if (usePolarDistance)
				spinLat = M_PI_2 - spinLat;
			break;
		}
		case galactic:
			StelUtils::rectToSphe(&spinLong, &spinLat, core->j2000ToGalactic(centerPos));
			break;
		case supergalactic:
			StelUtils::rectToSphe(&spinLong, &spinLat, core->j2000ToSupergalactic(centerPos));
			break;
		case horizontal:
		{
			StelUtils::rectToSphe(&spinLong, &spinLat, core->j2000ToAltAz(centerPos, StelCore::RefractionAuto));
			spinLong = 3.*M_PI - spinLong; // N is zero, E is 90 degrees
			if (StelApp::getInstance().getFlagSouthAzimuthUsage())
				spinLong+=M_PI;
			spinLong=StelUtils::fmodpos(spinLong, 2.*M_PI);
			break;
		}
		case eclipticJ2000:
		{
			double lambda, beta;
			StelUtils::rectToSphe(&spinLong, &spinLat, centerPos);
			StelUtils::equToEcl(spinLong, spinLat, GETSTELMODULE(SolarSystem)->getEarth()->getRotObliquity(2451545.0), &lambda, &beta);
			if (lambda<0) lambda+=2.0*M_PI;
			spinLong = lambda;
			spinLat = beta;
			break;
		}
		case ecliptic:
		{
			double lambda, beta;
			StelUtils::rectToSphe(&spinLong, &spinLat, core->j2000ToEquinoxEqu(centerPos, StelCore::RefractionOff));
			StelUtils::equToEcl(spinLong, spinLat, GETSTELMODULE(SolarSystem)->getEarth()->getRotObliquity(core->getJDE()), &lambda, &beta);
			if (lambda<0) lambda+=2.0*M_PI;
			spinLong = lambda;
			spinLat = beta;
			break;
		}
	}

	// Block spinbox signals locally, just until end of method.
	const QSignalBlocker blockX(ui->AxisXSpinBox);
	const QSignalBlocker blockY(ui->AxisYSpinBox);

	// set coordinates in spinboxes
	ui->AxisXSpinBox->setRadians(spinLong);
	ui->AxisYSpinBox->setRadians(spinLat);
}

void SearchDialog::manualPositionChanged()
{
	searchListModel->clearValues();
	StelCore* core = StelApp::getInstance().getCore();
	bool usePolarDistance = StelApp::getInstance().getFlagPolarDistanceUsage();
	StelMovementMgr* mvmgr = GETSTELMODULE(StelMovementMgr);	
	Vec3d pos;	
	double spinLong=ui->AxisXSpinBox->valueRadians();
	double spinLat=ui->AxisYSpinBox->valueRadians();

	// Since 0.15: proper handling of aimUp vector. This does not depend on the searched coordinate system, but on the MovementManager's C.S.
	// However, if those are identical, we have a problem when we want to look right into the pole. (e.g. zenith), which requires a special up vector.
	// aimUp depends on MovementMgr::MountMode mvmgr->mountMode!
	mvmgr->setViewUpVector(Vec3d(0., 0., 1.));
	Vec3d aimUp = mvmgr->getViewUpVectorJ2000();
	StelMovementMgr::MountMode mountMode=mvmgr->getMountMode();

	switch (getCurrentCoordinateSystem())
	{
		case equatorialJ2000:
		{
			if (usePolarDistance)
				spinLat = M_PI_2 - spinLat;
			StelUtils::spheToRect(spinLong, spinLat, pos);
			if ( (mountMode==StelMovementMgr::MountEquinoxEquatorial) && (fabs(spinLat)> (0.9*M_PI_2)) )
			{
				// make up vector more stable.
				// Strictly mount should be in a new J2000 mode, but this here also stabilizes searching J2000 coordinates.
				mvmgr->setViewUpVector(Vec3d(-cos(spinLong), -sin(spinLong), 0.) * (spinLat>0. ? 1. : -1. ));
				aimUp=mvmgr->getViewUpVectorJ2000();
			}
			break;
		}
		case equatorial:
		{
			if (usePolarDistance)
				spinLat = M_PI_2 - spinLat;
			StelUtils::spheToRect(spinLong, spinLat, pos);
			pos = core->equinoxEquToJ2000(pos, StelCore::RefractionOff);

			if ( (mountMode==StelMovementMgr::MountEquinoxEquatorial) && (fabs(spinLat)> (0.9*M_PI_2)) )
			{
				// make up vector more stable.
				mvmgr->setViewUpVector(Vec3d(-cos(spinLong), -sin(spinLong), 0.) * (spinLat>0. ? 1. : -1. ));
				aimUp=mvmgr->getViewUpVectorJ2000();
			}
			break;
		}
		case horizontal:
		{
			double cx;
			cx = 3.*M_PI - spinLong; // N is zero, E is 90 degrees
			if (StelApp::getInstance().getFlagSouthAzimuthUsage())
				cx -= M_PI;
			StelUtils::spheToRect(cx, spinLat, pos);
			pos = core->altAzToJ2000(pos, StelCore::RefractionOff);
			core->setTimeRate(0.);

			if ( (mountMode==StelMovementMgr::MountAltAzimuthal) && (fabs(spinLat)> (0.9*M_PI_2)) )
			{
				// make up vector more stable.
				mvmgr->setViewUpVector(Vec3d(-cos(cx), -sin(cx), 0.) * (spinLat>0. ? 1. : -1. ));
				aimUp=mvmgr->getViewUpVectorJ2000();
			}
			break;
		}
		case galactic:
		{
			StelUtils::spheToRect(spinLong, spinLat, pos);
			pos = core->galacticToJ2000(pos);
			if ( (mountMode==StelMovementMgr::MountGalactic) && (fabs(spinLat)> (0.9*M_PI_2)) )
			{
				// make up vector more stable.
				mvmgr->setViewUpVector(Vec3d(-cos(spinLong), -sin(spinLong), 0.) * (spinLat>0. ? 1. : -1. ));
				aimUp=mvmgr->getViewUpVectorJ2000();
			}
			break;
		}
		case supergalactic:
		{
			StelUtils::spheToRect(spinLong, spinLat, pos);
			pos = core->supergalacticToJ2000(pos);
			if ( (mountMode==StelMovementMgr::MountSupergalactic) && (fabs(spinLat)> (0.9*M_PI_2)) )
			{
				// make up vector more stable.
				mvmgr->setViewUpVector(Vec3d(-cos(spinLong), -sin(spinLong), 0.) * (spinLat>0. ? 1. : -1. ));
				aimUp=mvmgr->getViewUpVectorJ2000();
			}
			break;
		}
		case eclipticJ2000:
		{
			double ra, dec;
			StelUtils::eclToEqu(spinLong, spinLat, GETSTELMODULE(SolarSystem)->getEarth()->getRotObliquity(2451545.0), &ra, &dec);
			StelUtils::spheToRect(ra, dec, pos);
			break;
		}
		case ecliptic:
		{
			double ra, dec;
			StelUtils::eclToEqu(spinLong, spinLat, GETSTELMODULE(SolarSystem)->getEarth()->getRotObliquity(core->getJDE()), &ra, &dec);
			StelUtils::spheToRect(ra, dec, pos);
			pos = core->equinoxEquToJ2000(pos, StelCore::RefractionOff);
			break;
		}
	}
	mvmgr->setFlagTracking(false);
	mvmgr->moveToJ2000(pos, aimUp, mvmgr->getAutoMoveDuration());
	mvmgr->setFlagLockEquPos(useLockPosition);
}

void SearchDialog::onSearchTextChanged(const QString& text)
{
	savedSelectionStart = -1;
	savedSelectionLength = 0;
	clearSimbadText(StelModule::ReplaceSelection);
	// This block needs to go before the trimmedText.isEmpty() or the SIMBAD result does not
	// get properly cleared.
	cancelSimbadLookup();
	simbadResults.clear();
	localMatchKeys.clear();

	// Use to adjust matches to be within range of maxNbItem
	int maxNbItem;
	QString trimmedText = text.trimmed();
	if (trimmedText.isEmpty())
	{
		searchListModel->clearValues();

		maxNbItem = recentObjectSearchesData.maxSize;
		// Auto display recent searches
		const auto recentMatches = listMatchingRecentObjects(trimmedText, maxNbItem, useStartOfWords);
		resetSearchResultDisplay(recentMatches, recentMatches);

		ui->simbadStatusLabel->setText("");
		ui->simbadCooStatusLabel->setText("");
		setPushButtonGotoSearch();
	}
	else
	{
		if (useSimbad)
		{
			simbadReply = simbadSearcher->lookup(simbadServerUrl, trimmedText, 4);
			onSimbadStatusChanged();
			connect(simbadReply, &SimbadLookupReply::statusChanged, this, &SearchDialog::onSimbadStatusChanged);
		}

		// Get possible objects
		QVector<QPair<QString,StelObjectP>> matchesWithPointers;
		QVector<ObjectFound> matches;
		QVector<ObjectFound> recentMatches;

		QString greekText = StelUtils::substituteGreek(trimmedText);
		QString latinText = StelUtils::substituteGreekReverse(trimmedText);

		// Collect normalized query variants so built-in designations are found
		// regardless of common spelling differences:
		//  - underscores instead of spaces ("rho_Lup" -> "rho Lup")
		//  - Latin/abbreviated Bayer-letter names ("alf Lup" -> "α Lup", "rho Lup" -> "ρ Lup")
		//  - zero-padded indices ("alf01 And" -> "α1 And", "b04 Hya" -> "b4 Hya")
		//  - the original text and its Greek<->Latin transliteration
		QStringList queryVariants;
		auto addVariant = [&queryVariants](const QString& v)
		{
			if (!v.isEmpty() && !queryVariants.contains(v))
				queryVariants.append(v);
		};
		addVariant(trimmedText);
		if (trimmedText.contains('_'))
			addVariant(QString(trimmedText).replace('_', ' '));
		addVariant(greekText);
		addVariant(latinText);

		// Some catalogs zero-pad the star index ("alf01 And", "b04 Hya") while the
		// built-in designations store it unpadded ("α1 And", "b4 Hya").
		QString unpaddedText = QString(trimmedText).replace('_', ' ');
		unpaddedText = StelUtils::unpadDesignationIndex(unpaddedText);
		addVariant(unpaddedText);
		addVariant(StelUtils::substituteGreek(unpaddedText));
		addVariant(StelUtils::substituteGreekReverse(unpaddedText));

		const int maxResultsPerVariant = 50;
		for (const QString& q : std::as_const(queryVariants))
		{
			recentMatches += listMatchingRecentObjects(q, maxResultsPerVariant, useStartOfWords);
			matchesWithPointers += objectMgr->listMatchingObjects(q, maxResultsPerVariant, useStartOfWords);
		}

		// Check in case either number changes since they were
		// hard coded
		maxNbItem = maxResultsPerVariant;

		for (const auto& [name,obj] : std::as_const(matchesWithPointers))
		{
			matches.append({name, obj->getType(), obj->getObjectTypeI18n()});
			localMatchKeys.insert(objectKey(obj));
		}

		// Clean up matches
		const auto allMatches = combineMatches(recentMatches, matches, maxNbItem);

		// Updates values - module info will be fetched on-demand
		resetSearchResultDisplay(allMatches, recentMatches);

		// Update push button enabled state
		setPushButtonGotoSearch();
	}

	// Goto object when clicking in list
	connect(ui->searchListView, &QListView::clicked, this,
	        qOverload<const QModelIndex&>(&SearchDialog::gotoObjectFromSearchResults),
	        Qt::UniqueConnection);
	connect(ui->searchListView, &QListView::activated, this,
	        qOverload<const QModelIndex&>(&SearchDialog::gotoObjectFromSearchResults),
	        Qt::UniqueConnection);
}

void SearchDialog::updateRecentSearchList(const ObjectFound& obj)
{
	if(obj.name.isEmpty())
		return;

	// Prepend & remove duplicates
	recentObjectSearchesData.recentList.prepend(obj);
	StelUtils::removeDuplicates(recentObjectSearchesData.recentList);

	adjustRecentList(recentObjectSearchesData.maxSize);

	// Auto display recent searches
	const auto recentMatches = listMatchingRecentObjects("", recentObjectSearchesData.maxSize, useStartOfWords);
	resetSearchResultDisplay(recentMatches, recentMatches);
}

void SearchDialog::adjustRecentList(int maxSize)
{	
	// Check if max size was updated recently
	maxSize = (maxSize >= 0) ? maxSize : recentObjectSearchesData.maxSize;
	recentObjectSearchesData.maxSize = maxSize;

	// Max amount of saved values "allowed"
	int spinBoxMaxSize = ui->recentSearchSizeSpinBox->maximum();

	// Only removing old searches if the list grows larger than the largest
	// "allowed" size (to retain data in case the user switches from
	// high to low size)
	if( recentObjectSearchesData.recentList.size() > spinBoxMaxSize)
		recentObjectSearchesData.recentList = recentObjectSearchesData.recentList.mid(0, spinBoxMaxSize);
}

QVector<ObjectFound> SearchDialog::combineMatches(QVector<ObjectFound>& recentMatches, QVector<ObjectFound>& matches, const int maxItemCount) const
{
	// remove possible duplicates from completion list
	StelUtils::removeDuplicates(matches);

	// FIXME: why do we do this before the next (unstable) sorting?
	std::sort(matches.begin(), matches.end(), [](auto& a, auto& b){ return a.name.compare(b.name, Qt::CaseInsensitive) < 0; });

	// objects with short names should be searched first
	// examples: Moon, Hydra (moon); Jupiter, Ghost of Jupiter
	std::sort(matches.begin(), matches.end(), [](auto& a, auto& b){ return a.name.length() < b.name.length(); });

	// Adjust recent matches to preferred max size
	recentMatches = recentMatches.mid(0, recentObjectSearchesData.maxSize);

	QVector<ObjectFound> allMatches;
	// Combine list: ordered by recent searches then relevance
	allMatches << recentMatches << matches;

	StelUtils::removeDuplicates(allMatches);

	if(allMatches.size() > maxItemCount)
		allMatches.resize(maxItemCount);

	return allMatches;
}


void SearchDialog::resetSearchResultDisplay(const QVector<ObjectFound>& allMatches, const QVector<ObjectFound>& recentMatches)
{
	// Updates values
	searchListModel->appendValues(allMatches);
	searchListModel->appendRecentValues(recentMatches);

	// Update display
	searchListModel->setValues(allMatches, recentMatches);
	searchListModel->selectFirst();

	// Update highlight to top
	ui->searchListView->scrollToTop();
	int row = searchListModel->getSelectedIdx();
	ui->searchListView->setCurrentIndex(searchListModel->index(row));

	// Enable clear data button
	setRecentSearchClearDataPushButton();
}

void SearchDialog::setPushButtonGotoSearch()
{
	// Empty search and empty recently search object list
	if (searchListModel->isEmpty() && (recentObjectSearchesData.recentList.size() == 0))
		ui->pushButtonGotoSearchSkyObject->setEnabled(false); // Do not enable search button
	else
		ui->pushButtonGotoSearchSkyObject->setEnabled(true); // Do enable search  button
}

void SearchDialog::loadRecentSearches()
{
	QVariantMap map;
	QFile jsonFile(recentObjectSearchesJsonPath);
	if(!jsonFile.open(QIODevice::ReadOnly))
	{
		qWarning() << "[Search] Can not open data file for recent searches"
			   << QDir::toNativeSeparators(recentObjectSearchesJsonPath);

		// Use default value for recent search size
		setRecentSearchSize(ui->recentSearchSizeSpinBox->value());
	}
	else
	{
		try
		{
			int readMaxSize;

			map = StelJsonParser::parse(jsonFile.readAll()).toMap();
			jsonFile.close();

			QVariantMap recentSearchData = map.value("recentObjectSearches").toMap();

			// Get user's maxSize data (if possible)
			readMaxSize = recentSearchData.value("maxSize").toInt();
			 // Non-negative size only
			recentObjectSearchesData.maxSize = (readMaxSize >= 0) ? readMaxSize : recentObjectSearchesData.maxSize;

			// Update dialog size to match user's preference
			ui->recentSearchSizeSpinBox->setValue(recentObjectSearchesData.maxSize);

			// Get user's recentList data (if possible)
			for (const auto& entry : recentSearchData.value("recentList").toList())
			{
				const auto map = entry.toMap();
				// We only support the map, the legacy name-only entry is ignored
				if(map.isEmpty()) continue;

				const auto name = map["name"].toString();
				const auto searchableType = map["searchableType"].toString();
				const auto userVisibleType = map["userVisibleType"].toString();
				const auto isSimbad = map["isSIMBAD"].toBool();
				if (name.isEmpty())
				{
					qWarning().nospace() << "Bad recent search entry: name=" << name
					                     << ", searchableType=" << searchableType
					                     << ", userVisibleType=" << userVisibleType
					                     << ", isSIMBAD=" << isSimbad;
					continue;
				}
				if (isSimbad)
				{
					const auto pos = map["position"].toList();
					bool good = true;
					if(pos.size() == 3)
					{
						bool okX = false, okY = false, okZ = false;
						const auto x = pos[0].toDouble(&okX);
						const auto y = pos[1].toDouble(&okY);
						const auto z = pos[2].toDouble(&okZ);
						good = okX && okY && okZ;
						if (good)
						{
							recentObjectSearchesData.recentList.append({name, searchableType, userVisibleType, Vec3d(x,y,z)});
						}
					}
					else
					{
						good = false;
					}

					if (!good)
					{
						qWarning().nospace() << "Bad recent search entry: name=" << name
						                     << ", searchableType=" << searchableType
						                     << ", userVisibleType=" << userVisibleType
						                     << ", isSIMBAD=" << isSimbad
						                     << ", pos=" << pos;
						continue;
					}
				}
				else
				{
					recentObjectSearchesData.recentList.append({name, searchableType, userVisibleType});
				}
			}
		}
		catch (std::runtime_error &e)
		{
			qWarning() << "[Search] File format is Wrong! Error:"
				   << e.what();
			return;
		}
	}
}

void SearchDialog::saveRecentSearches()
{
	if(recentObjectSearchesJsonPath.isEmpty())
	{
		qWarning() << "[Search] Error in saving recent object searches";
		return;
	}

	QFile jsonFile(recentObjectSearchesJsonPath);
	if(!jsonFile.open(QFile::WriteOnly | QFile::Text))
	{
		qWarning() << "[Search] Recent search could not be save. A file can not be open for writing:"
			   << QDir::toNativeSeparators(recentObjectSearchesJsonPath);
		return;
	}

	QVariantMap rslDataList;
	rslDataList.insert("maxSize", recentObjectSearchesData.maxSize);
	QVariantList recentList;
	for(const auto& entry : std::as_const(recentObjectSearchesData.recentList))
	{
		QVariantMap map;
		map["name"] = entry.name;
		map["searchableType"] = entry.searchableType;
		map["userVisibleType"] = entry.userVisibleType;
		map["isSIMBAD"] = entry.isSimbad;
		if(entry.isSimbad)
		{
			QVariantList xyz;
			xyz << entry.position[0] << entry.position[1] << entry.position[2];
			map["position"] = QVariant::fromValue(xyz);
		}
		recentList.append(map);
	}
	rslDataList.insert("recentList", recentList);

	QVariantMap rsList;
	rsList.insert("recentObjectSearches", rslDataList);

	// Convert the tree to JSON
	StelJsonParser::write(rsList, &jsonFile);
	jsonFile.flush();
	jsonFile.close();
}

QVector<ObjectFound> SearchDialog::listMatchingRecentObjects(const QString& objPrefix, int maxNbItem, bool useStartOfWords) const
{
	QVector<ObjectFound> result;

	if(maxNbItem <= 0)
		return result;

	// For all recent objects:
	for (int i = 0; i < recentObjectSearchesData.recentList.size(); i++)
	{
		bool toAppend = useStartOfWords ? recentObjectSearchesData.recentList[i].name.startsWith(objPrefix, Qt::CaseInsensitive)
		                                : recentObjectSearchesData.recentList[i].name.contains(objPrefix, Qt::CaseInsensitive);

		if(toAppend)
			result.append(recentObjectSearchesData.recentList[i]);

		if (result.size() >= maxNbItem)
			break;
	}

	if (useLengthSorting)
	{
		std::sort(result.begin(), result.end(), [](auto& a, auto& b){ return a.name.length() < b.name.length(); });
	}

	return result;
}


void SearchDialog::lookupCoordinates()
{
	if (!useSimbad)
		return;

	StelCore * core=StelApp::getInstance().getCore();
	const QList<StelObjectP>& sel=GETSTELMODULE(StelObjectMgr)->getSelectedObject();
	if (sel.length()==0)
		return;

	Vec3d coords=sel.at(0)->getJ2000EquatorialPos(core);

	// Would otherwise be left running, with its answer taken for the answer of this lookup
	cancelSimbadLookup();
	ui->simbadStatusLabel->clear();
	simbadReply = simbadSearcher->lookupCoords(simbadServerUrl, coords, getSimbadQueryCount(), 500,
						   getSimbadQueryDist(), getSimbadGetsIds(), getSimbadGetsTypes(),
						   getSimbadGetsSpec(), getSimbadGetsMorpho(), getSimbadGetsDims());
	onSimbadStatusChanged();
	connect(simbadReply, &SimbadLookupReply::statusChanged, this, &SearchDialog::onSimbadStatusChanged);
}

void SearchDialog::clearSimbadText(StelModule::StelModuleSelectAction)
{
	ui->simbadCooResultsTextBrowser->clear();
}

void SearchDialog::cancelSimbadLookup()
{
	if (simbadReply)
	{
		disconnect(simbadReply, &SimbadLookupReply::statusChanged, this, &SearchDialog::onSimbadStatusChanged);
		delete simbadReply;
		simbadReply=nullptr;
	}
}

// Called when the current simbad query status changes
void SearchDialog::onSimbadStatusChanged()
{
	Q_ASSERT(simbadReply);
	int index = ui->tabWidget->currentIndex();
	QString info;
	if (simbadReply->getCurrentStatus()==SimbadLookupReply::SimbadLookupErrorOccured)
	{
		info = QString("%1: %2").arg(q_("Simbad Lookup Error"), simbadReply->getErrorString());
		index==1 ? ui->simbadCooStatusLabel->setText(info) : ui->simbadStatusLabel->setText(info);
		setPushButtonGotoSearch();
		ui->simbadCooResultsTextBrowser->clear();
	}
	else
	{
		info = QString("%1: %2").arg(q_("Simbad Lookup"), simbadReply->getCurrentStatusString());
		index==1 ? ui->simbadCooStatusLabel->setText(info) : ui->simbadStatusLabel->setText(info);
		// Query not over, don't disable button
		ui->pushButtonGotoSearchSkyObject->setEnabled(true);
	}

	if (simbadReply->getCurrentStatus()==SimbadLookupReply::SimbadLookupFinished)
	{
		simbadResults = simbadReply->getResults();
		
		const auto listed = searchListModel->getValues();
		QVector<ObjectFound> objs;
		
		for (const auto& obj : simbadResults)
		{
			const ObjectFound simbadObj(obj.name, "", obj.type, obj.position);
			// E.g. among the recent searches
			if (listed.contains(simbadObj))
				continue;
			// Found in the local catalogs as well, and listed under its local name
			const StelObjectP localObj = objectMgr->searchByName(obj.name);
			if (localObj && localMatchKeys.contains(objectKey(localObj)))
				continue;
			objs.append(simbadObj);
		}
		
		searchListModel->appendValues(objs);
		// Update push button enabled state
		setPushButtonGotoSearch();
	}

	if (simbadReply->getCurrentStatus()==SimbadLookupReply::SimbadCoordinateLookupFinished)
	{
		QString ret = simbadReply->getResult();
		ui->simbadCooResultsTextBrowser->setText(ret);
	}

	if (simbadReply->getCurrentStatus()!=SimbadLookupReply::SimbadLookupQuerying)
	{
		disconnect(simbadReply, &SimbadLookupReply::statusChanged, this, &SearchDialog::onSimbadStatusChanged);
		// We are in a signal of the reply, possibly emitted from its timeout timer
		simbadReply->deleteLater();
		simbadReply=nullptr;

		// Update push button enabled state
		setPushButtonGotoSearch();
	}
}

void SearchDialog::greekLetterClicked()
{
	QPushButton *sender = qobject_cast<QPushButton *>(this->sender());
	QLineEdit* sso = ui->lineEditSearchSkyObject;
	if (sender)
	{
		// Insert at the cursor position; if text is selected, only replace the
		// selection. Read the Shift state at click time so it cannot get stuck.
		const bool upper = QApplication::keyboardModifiers() & Qt::ShiftModifier;
		const QString text = upper ? sender->text().toUpper() : sender->text();
		// Clicking the button may move focus and clear the live selection (the
		// cursor then stays at the end of the selected text and insert() would
		// append there). Restore the range remembered on FocusOut in that case.
		if (!sso->hasSelectedText() && savedSelectionLength > 0 &&
		    savedSelectionStart >= 0 &&
		    savedSelectionStart + savedSelectionLength <= sso->text().size())
		{
			sso->setSelection(savedSelectionStart, savedSelectionLength);
		}
		sso->insert(text);
		savedSelectionStart = -1;
		savedSelectionLength = 0;
	}
	sso->setFocus();
}

void SearchDialog::gotoObjectFromObjectsList(const QModelIndex &modelIndex)
{
	QString objType, objClass = ui->objectTypeComboBox->currentData(Qt::UserRole).toString();
	if (objClass.contains(":"))
	{
		#if (QT_VERSION>=QT_VERSION_CHECK(5, 14, 0))
		QStringList list = objClass.split(":", Qt::SkipEmptyParts);
		#else
		QStringList list = objClass.split(":", QString::SkipEmptyParts);
		#endif
		objType = list.at(0);
	}
	else
		objType = objClass;

	objType.replace("Mgr","");
	objType.replace("SolarSystem","Planet");
	objType.replace("Nomenclature","NomenclatureItem");
	// plug-ins
	objType.replace("Supernovae","Supernova");
	objType.replace("Satellites","Satellite");
	objType.replace("Novae","Nova");
	objType.replace("Exoplanets","Exoplanet");
	objType.replace("Pulsars","Pulsar");
	objType.replace("Quasars","Quasar");
	objType.replace("MeteorShowers","MeteorShower");

	const auto name = modelIndex.model()->data(modelIndex, Qt::DisplayRole).toString();
	gotoObject(ObjectFound{name, objType, ""});
}

void SearchDialog::gotoObject()
{
	const auto obj = searchListModel->getSelected();
	gotoObject(obj);
}

void SearchDialog::gotoObject(const ObjectFound& obj)
{
	if (obj.name.isEmpty())
		return;

	bool recentsUpdated = false;
	StelMovementMgr* mvmgr = GETSTELMODULE(StelMovementMgr);
	if (obj.isSimbad)
	{
		updateRecentSearchList(obj);
		saveRecentSearches();
		recentsUpdated = true;

		if (objectMgr->findAndSelect(obj.name))
		{
			const QList<StelObjectP> newSelected = objectMgr->getSelectedObject();
			if (!newSelected.empty())
			{
                                if (useAutoClosing)
                                        close();
				ui->lineEditSearchSkyObject->setText(""); // https://wiki.qt.io/Technical_FAQ#Why_does_the_memory_keep_increasing_when_repeatedly_pasting_text_and_calling_clear.28.29_in_a_QLineEdit.3F

				// Can't point to home planet
				if (newSelected[0]->getEnglishName()!=StelApp::getInstance().getCore()->getCurrentLocation().planetName)
				{
					mvmgr->moveToObject(newSelected[0], mvmgr->getAutoMoveDuration());
					mvmgr->setFlagTracking(true);
				}
				else
					GETSTELMODULE(StelObjectMgr)->unSelect();
			}
		}
		else
		{
                        if (useAutoClosing)
                                close();
			GETSTELMODULE(CustomObjectMgr)->addPersistentObject(obj.name, obj.position, QString("SIMBAD; %1").arg(qc_(obj.userVisibleType, "SIMBAD object type")));
			ui->lineEditSearchSkyObject->clear();
			searchListModel->clearValues();
			if (objectMgr->findAndSelect(obj.name))
			{
				const QList<StelObjectP> newSelected = objectMgr->getSelectedObject();
				// Can't point to home planet
				if (newSelected[0]->getEnglishName()!=StelApp::getInstance().getCore()->getCurrentLocation().planetName)
				{
					mvmgr->moveToObject(newSelected[0], mvmgr->getAutoMoveDuration());
					mvmgr->setFlagTracking(true);
				}
				else
					GETSTELMODULE(StelObjectMgr)->unSelect();
			}
		}
	}
	else if (objectMgr->findAndSelectI18n(obj.name, obj.searchableType) || objectMgr->findAndSelect(obj.name, obj.searchableType))
	{
		const QList<StelObjectP> newSelected = objectMgr->getSelectedObject();
		if (!newSelected.empty())
		{
                        if (useAutoClosing)
                                close();
			ui->lineEditSearchSkyObject->setText(""); // https://wiki.qt.io/Technical_FAQ#Why_does_the_memory_keep_increasing_when_repeatedly_pasting_text_and_calling_clear.28.29_in_a_QLineEdit.3F
			
			// Can't point to home planet
			if (newSelected[0]->getEnglishName()!=StelApp::getInstance().getCore()->getCurrentLocation().planetName)
			{
				mvmgr->moveToObject(newSelected[0], mvmgr->getAutoMoveDuration());
				mvmgr->setFlagTracking(true);
			}
			else
				GETSTELMODULE(StelObjectMgr)->unSelect();

			if (obj.userVisibleType.isEmpty())
			{
				auto updatedObj = obj;
				updatedObj.userVisibleType = newSelected[0]->getObjectTypeI18n();
				updateRecentSearchList(updatedObj);
				saveRecentSearches();
				recentsUpdated = true;
			}
		}
	}

	if (!recentsUpdated)
	{
		updateRecentSearchList(obj);
		saveRecentSearches();
		recentsUpdated = true;
	}
}

void SearchDialog::gotoObjectFromSearchResults(const QModelIndex &modelIndex)
{
	const auto model = modelIndex.model();
	const auto obj = model->data(modelIndex, ObjectRole).value<ObjectFound>();
	gotoObject(obj);
}

void SearchDialog::searchListClear()
{
	ui->searchInListLineEdit->setText(""); // https://wiki.qt.io/Technical_FAQ#Why_does_the_memory_keep_increasing_when_repeatedly_pasting_text_and_calling_clear.28.29_in_a_QLineEdit.3F
}

bool SearchDialog::eventFilter(QObject*, QEvent *event)
{
	QLineEdit* searchEdit = ui->lineEditSearchSkyObject;
	if (event->type() == QEvent::FocusOut && searchEdit && searchEdit->hasSelectedText())
	{
		// Remember the selected range before Qt clears the selection on focus loss.
		savedSelectionStart = searchEdit->selectionStart();
		savedSelectionLength = searchEdit->selectedText().size();
	}
	else if (event->type() == QEvent::FocusIn)
	{
		// Returning to the box manually starts with a clean slate.
		savedSelectionStart = -1;
		savedSelectionLength = 0;
	}
	if (event->type() == QEvent::KeyRelease)
	{
		QKeyEvent *keyEvent = static_cast<QKeyEvent *>(event);

		if (keyEvent->key() == Qt::Key_Tab || keyEvent->key() == Qt::Key_Down)
		{
			searchListModel->selectNext();
			int row = searchListModel->getSelectedIdx();
			ui->searchListView->scrollTo(searchListModel->index(row));
			ui->searchListView->setCurrentIndex(searchListModel->index(row));
			event->accept();
			return true;
		}
		if (keyEvent->key() == Qt::Key_Up)
		{
			searchListModel->selectPrevious();
			int row = searchListModel->getSelectedIdx();
			ui->searchListView->scrollTo(searchListModel->index(row));
			ui->searchListView->setCurrentIndex(searchListModel->index(row));
			event->accept();
			return true;
		}
	}
	if (event->type() == QEvent::Show)
	{
		if (!extSearchText.isEmpty())
		{
			ui->lineEditSearchSkyObject->setText(extSearchText);
			ui->lineEditSearchSkyObject->selectAll();
			extSearchText.clear();
		}
	}
	return false;
}

void SearchDialog::populateSimbadServerList()
{
	Q_ASSERT(ui->serverListComboBox);

	QComboBox* servers = ui->serverListComboBox;
	//Save the current selection to be restored later
	servers->blockSignals(true);
	int index = servers->currentIndex();
	QVariant selectedUrl = servers->itemData(index);
	servers->clear();
	//For each server, display the localized description and store the URL as user data.
	servers->addItem(q_("Strasbourg Astronomical Data Center (France)"), DEF_SIMBAD_URL);
	servers->addItem(q_("Harvard-Smithsonian Center for Astrophysics (USA)"), "https://simbad.cfa.harvard.edu/");
	servers->addItem(q_("The Institute for Data Intensive Astronomy (South Africa)"), "https://simbad.idia.ac.za/");

	//Restore the selection
	index = servers->findData(selectedUrl, Qt::UserRole, Qt::MatchCaseSensitive);
	servers->setCurrentIndex(index);
	servers->model()->sort(0);
	servers->blockSignals(false);
}

void SearchDialog::setRecentSearchSize(int maxSize)
{
	adjustRecentList(maxSize);
	saveRecentSearches();
	conf->setValue("search/recentSearchSize", recentObjectSearchesData.maxSize);
}

void SearchDialog::selectSimbadServer(int index)
{
	index < 0 ? simbadServerUrl = DEF_SIMBAD_URL : simbadServerUrl = ui->serverListComboBox->itemData(index).toString();
	conf->setValue("search/simbad_server_url", simbadServerUrl);
}

void SearchDialog::updateListView(int index)
{
	QString moduleId = ui->objectTypeComboBox->itemData(index).toString();
	bool englishNames = ui->searchInEnglishCheckBox->isChecked();
	ui->searchInListLineEdit->setText(""); // https://wiki.qt.io/Technical_FAQ#Why_does_the_memory_keep_increasing_when_repeatedly_pasting_text_and_calling_clear.28.29_in_a_QLineEdit.3F
	ui->objectsListView->blockSignals(true);
	ui->objectsListView->reset();
	QStringList moduleObjs;
	for (const auto& [name,obj] : objectMgr->listAllModuleObjects(moduleId, englishNames))
		moduleObjs << name;
	listModel->setStringList(moduleObjs);
	proxyModel->setSourceModel(listModel);
	proxyModel->sort(0, Qt::AscendingOrder);
	ui->objectsListView->blockSignals(false);
	//bugfix: prevent multiple connections, which seems to have happened before
	connect(ui->objectsListView, &QListView::clicked, this,
	        qOverload<const QModelIndex&>(&SearchDialog::gotoObjectFromObjectsList), Qt::UniqueConnection);
}

void SearchDialog::updateListTab()
{
	QVariant selectedObjectId;
	QVariant defaultObjectId = QVariant("ConstellationMgr"); // Let's enable "Constellations" by default!
	QComboBox* objects = ui->objectTypeComboBox;
	int index = objects->currentIndex();
	selectedObjectId = (index < 0) ? defaultObjectId : objects->itemData(index, Qt::UserRole);

	if (StelApp::getInstance().getLocaleMgr().getAppLanguage().startsWith("en"))
		ui->searchInEnglishCheckBox->hide(); // hide "names in English" checkbox
	else
		ui->searchInEnglishCheckBox->show();
	objects->blockSignals(true);
	objects->clear();
	QMap<QString, QString> modulesMap = objectMgr->objectModulesMap();
	for (auto it = modulesMap.begin(); it != modulesMap.end(); ++it)
	{
		// List of objects is not empty, let's add name of module or section!
		if (!objectMgr->listAllModuleObjects(it.key(), ui->searchInEnglishCheckBox->isChecked()).isEmpty())
			objects->addItem(q_(it.value()), QVariant(it.key()));
		else if (it.key()==selectedObjectId) // empty list is selected...
			selectedObjectId = defaultObjectId; // ...switch to default list
	}
	index = objects->findData(selectedObjectId, Qt::UserRole, Qt::MatchCaseSensitive);
	objects->setCurrentIndex(index);
	objects->model()->sort(0, Qt::AscendingOrder);
	objects->blockSignals(false);
	updateListView(objects->currentIndex());
}

void SearchDialog::showContextMenu(const QPoint &pt)
{
	QMenu *menu = ui->lineEditSearchSkyObject->createStandardContextMenu();
	menu->addSeparator();
	QString clipText;
	QClipboard *clipboard = QApplication::clipboard();
	if (clipboard)
		clipText = clipboard->text();
	if (!clipText.isEmpty())
	{
		if (clipText.length()>12)
			clipText = clipText.right(9) + "...";
		clipText = "\t(" + clipText + ")";
	}

	menu->addAction(q_("Paste and Search") + clipText, this, &SearchDialog::pasteAndGo);
	menu->exec(ui->lineEditSearchSkyObject->mapToGlobal(pt));
	delete menu;
}

void SearchDialog::pasteAndGo()
{
	// https://wiki.qt.io/Technical_FAQ#Why_does_the_memory_keep_increasing_when_repeatedly_pasting_text_and_calling_clear.28.29_in_a_QLineEdit.3F
	ui->lineEditSearchSkyObject->setText(""); // clear current text
	ui->lineEditSearchSkyObject->paste(); // paste text from clipboard
	gotoObject(); // go to first found object
}

void SearchDialog::setVisible(bool v)
{
	StelDialog::setVisible(v);

	// if from a previous search action, the first tab is shown but input line is not in focus,
	// force focus on input line.
	if (v && (ui->tabWidget->currentIndex()==0))
	{
		ui->lineEditSearchSkyObject->setFocus(Qt::PopupFocusReason);
	}
}

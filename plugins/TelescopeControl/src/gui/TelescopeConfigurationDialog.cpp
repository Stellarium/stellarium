/*
 * Stellarium TelescopeControl Plug-in
 *
 * Copyright (C) 2009-2011 Bogdan Marinov (this file)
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

#include "TelescopeConfigurationDialog.hpp"
#include "Dialog.hpp"
#include "StelApp.hpp"
#include "StelMainView.hpp"
#include "StelModuleMgr.hpp"
#include "StelTranslator.hpp"
#include "TelescopeControl.hpp"
#include "ui_telescopeConfigurationDialog.h"

#if defined(Q_OS_WIN)
	#include "../common/ASCOMSupport.hpp"
#endif

#include <QCompleter>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFrame>
#include <QMessageBox>
#include <QTimer>
#include <QRegularExpression>
#include <QtSerialPort/QSerialPortInfo>

TelescopeConfigurationDialog::TelescopeConfigurationDialog()
	: StelDialog("TelescopeControlConfiguration"), configuredSlot(0)
{
	ui = new Ui_telescopeConfigurationDialog();

	telescopeManager = GETSTELMODULE(TelescopeControl);

	telescopeNameValidator = new QRegularExpressionValidator(QRegularExpression("[^:\"]+"), this); // Test the update for JSON
	hostNameValidator =
	  new QRegularExpressionValidator(QRegularExpression("[a-zA-Z0-9\\-\\.]+"), this); // TODO: Write a proper host/IP regexp?
	circleListValidator = new QRegularExpressionValidator(QRegularExpression("[0-9,\\.\\s]+"), this);
#ifdef Q_OS_WIN
	serialPortValidator = new QRegularExpressionValidator(QRegularExpression("COM[0-9]+"), this);
#else
	serialPortValidator = new QRegularExpressionValidator(QRegularExpression("/.*"), this);
#endif
}

TelescopeConfigurationDialog::~TelescopeConfigurationDialog()
{
	delete ui;
	delete telescopeNameValidator;
	delete hostNameValidator;
	delete circleListValidator;
	delete serialPortValidator;
}

QStringList* TelescopeConfigurationDialog::listSerialPorts()
{
	// list real serial ports
	QStringList* plist = new QStringList();
	for (const auto& serialPortInfo : QSerialPortInfo::availablePorts())
	{
#ifdef Q_OS_WIN
		plist->append(serialPortInfo.portName()); // Use COM1 in the GUI instead \\.\COM1 naming
#else
		plist->append(serialPortInfo.systemLocation());
#endif
		qCDebug(Telescopes) << "Port name:" << serialPortInfo.portName()
		                    << "; vendor identifier:" << serialPortInfo.vendorIdentifier()
		                    << "; product identifier:" << serialPortInfo.productIdentifier();
	}

// on linux find some virtual ports
#ifdef Q_OS_LINUX
	QStringList filters;
	filters << "ttyNET*"
			<< "ttynet*"
			<< "Telescope*";
	// look in /dev/*
	QDir dev("/dev");
	dev.setFilter(QDir::System);
	dev.setSorting(QDir::Reversed);
	dev.setNameFilters(filters);
	QFileInfoList list = dev.entryInfoList();
	for (int i = 0; i < list.size(); i++)
	{
		QFileInfo fileInfo = list.at(i);
		plist->append(fileInfo.absoluteFilePath());
	}
	// look in /tmp/* for non-root virtual ports (append ttyS8 and ttyUSB*)
	filters << "ttyS*"
			<< "ttyUSB*";
	QDir tmp("/tmp");
	tmp.setFilter(QDir::System);
	tmp.setSorting(QDir::Reversed);
	tmp.setNameFilters(filters);
	list = tmp.entryInfoList();
	for (int i = 0; i < list.size(); i++)
	{
		QFileInfo fileInfo = list.at(i);
		plist->append(fileInfo.absoluteFilePath());
	}
#endif

	return plist;
}

void TelescopeConfigurationDialog::retranslate()
{
	if (dialog)
	{
		ui->retranslateUi(dialog);
		populateToolTips();
		if (ui->radioButtonTelescopeAlpaca->isChecked())
			ui->radioButtonJ2000->setText(q_("J2000")); // see toggleTypeAlpaca()
	}
}

// Initialize the dialog widgets and connect the signals/slots
void TelescopeConfigurationDialog::createDialogContent()
{
	ui->setupUi(dialog);

	// ASCOM Telescope client widget needs to be dynamically added in order to make use of preprocessors to exclude for non-windows
	#if defined(Q_OS_WIN)
	ascomWidget = new TelescopeClientASCOMWidget(ui->scrollAreaWidgetContents);
	ui->ASCOMLayout->addWidget(ascomWidget);

	if (!ASCOMSupport::isASCOMSupported())
	{
		ui->radioButtonTelescopeASCOM->hide();
	}
	#endif

	alpacaWidget = new TelescopeClientAlpacaWidget(ui->scrollAreaWidgetContents);
	ui->AlpacaLayout->addWidget(alpacaWidget);

	#ifdef ENABLE_INDI
	indiWidget = new TelescopeClientINDIWidget(ui->scrollAreaWidgetContents);
	ui->INDILayout->addWidget(indiWidget);
	#else
	ui->radioButtonTelescopeINDI->hide();
	#endif

	// Inherited connect
	connect(&StelApp::getInstance(), &StelApp::languageChanged, this, &TelescopeConfigurationDialog::retranslate);
	connect(ui->titleBar, &TitleBar::closeClicked, this, &TelescopeConfigurationDialog::buttonDiscardPressed);
	connect(ui->titleBar, &TitleBar::movedTo, this, &TelescopeConfigurationDialog::handleMovedTo);
	connect(dialog, &QDialog::rejected, this, &TelescopeConfigurationDialog::buttonDiscardPressed);

	// Connect: sender, signal, receiver, member
	connect(ui->radioButtonTelescopeLocal, &QRadioButton::toggled, this, &TelescopeConfigurationDialog::toggleTypeLocal);
	connect(ui->radioButtonTelescopeConnection, &QRadioButton::toggled, this, &TelescopeConfigurationDialog::toggleTypeConnection);
	connect(ui->radioButtonTelescopeVirtual, &QRadioButton::toggled, this, &TelescopeConfigurationDialog::toggleTypeVirtual);
	connect(ui->radioButtonTelescopeRTS2, &QRadioButton::toggled, this, &TelescopeConfigurationDialog::toggleTypeRTS2);
	connect(ui->radioButtonTelescopeAlpaca, &QRadioButton::toggled, this, &TelescopeConfigurationDialog::toggleTypeAlpaca);
	#ifdef ENABLE_INDI
	connect(ui->radioButtonTelescopeINDI, &QRadioButton::toggled, this, &TelescopeConfigurationDialog::toggleTypeINDI);
	#endif
	#ifdef Q_OS_WIN
		connect(ui->radioButtonTelescopeASCOM, &QRadioButton::toggled, this, &TelescopeConfigurationDialog::toggleTypeASCOM);
	#else
		ui->radioButtonTelescopeASCOM->hide();
	#endif

	connect(ui->pushButtonSave, &QPushButton::clicked, this, &TelescopeConfigurationDialog::buttonSavePressed);
	connect(ui->pushButtonDiscard, &QPushButton::clicked, this, &TelescopeConfigurationDialog::buttonDiscardPressed);

	connect(ui->comboBoxDeviceModel, qOverload<int>(&QComboBox::currentIndexChanged), this, &TelescopeConfigurationDialog::deviceModelSelected);

	connect(ui->radioButtonNetworkConnection, &QRadioButton::toggled, this, &TelescopeConfigurationDialog::toggleDeviceConnectionMedium);

	// Setting validators
	ui->lineEditTelescopeName->setValidator(telescopeNameValidator);
	ui->lineEditHostName->setValidator(hostNameValidator);
	ui->lineEditDeviceHost->setValidator(hostNameValidator);
	ui->lineEditCircleList->setValidator(circleListValidator);
	ui->comboSerialPort->setValidator(serialPortValidator);

	populateToolTips();
}

void TelescopeConfigurationDialog::populateToolTips()
{
	ui->doubleSpinBoxTelescopeDelay->setToolTip(
	  QString("<p>%1</p>")
		.arg(q_("The approximate time it takes for the signals from the telescope to reach Stellarium. "
				"Increase this value if the reticle is skipping.")));
	ui->doubleSpinBoxRTS2Refresh->setToolTip(
	  QString("<p>%1</p>")
		.arg(q_("Refresh rate of the RTS2 telescope. Delay before sending next telescope status request. The "
				"default value of 0.5 second works fine with most setups.")));
}

// Set the configuration panel in a predictable state
void TelescopeConfigurationDialog::initConfigurationDialog()
{
	ui->groupBoxConnectionSettings->hide();
	ui->groupBoxDeviceSettings->hide();
	ui->groupBoxRTS2Settings->hide();
	alpacaWidget->hide();
	#ifdef ENABLE_INDI
	indiWidget->hide();
	#endif
	#if defined(Q_OS_WIN)
	ascomWidget->hide();
	#endif

	// Reusing code used in both methods that call this one
	deviceModelNames = telescopeManager->getDeviceModels().keys();

	// Name
	ui->lineEditTelescopeName->clear();

	// Equinox ("Auto" exists only for Alpaca, see toggleTypeAlpaca())
	ui->radioButtonEquinoxAuto->hide();
	ui->radioButtonJ2000->setChecked(true);

	// Connect at startup
	ui->checkBoxConnectAtStartup->setChecked(false);

	// Serial port
	QStringList* plist = listSerialPorts();
	ui->comboSerialPort->clear();
	ui->comboSerialPort->addItems(*plist);
#if (QT_VERSION>=QT_VERSION_CHECK(5,14,0))
	emit ui->comboSerialPort->textActivated(plist->value(0));
#else
	ui->comboSerialPort->activated(plist->value(0));
#endif
	ui->comboSerialPort->setEditText(plist->value(0));
	delete (plist);

	// Populating the list of available devices
	ui->comboBoxDeviceModel->clear();
	if (!deviceModelNames.isEmpty())
	{
		deviceModelNames.sort();
		ui->comboBoxDeviceModel->addItems(deviceModelNames);
	}
	ui->comboBoxDeviceModel->setCurrentIndex(0);

	// FOV circles
	ui->checkBoxCircles->setChecked(false);
	ui->lineEditCircleList->clear();

	// It is very unlikely that this situation will happen any more due to the
	// embedded telescope servers.
	if (deviceModelNames.isEmpty())
	{
		ui->radioButtonTelescopeLocal->setEnabled(false);
		ui->radioButtonTelescopeConnection->setChecked(true);
		toggleTypeConnection(true); // Not called if the button is already checked
	}
	else
	{
		ui->radioButtonTelescopeLocal->setEnabled(true);
		ui->radioButtonTelescopeLocal->setChecked(true);
		toggleTypeLocal(true); // Not called if the button is already checked
	}
}

void TelescopeConfigurationDialog::initNewTelescopeConfiguration(int slot)
{
	configuredSlot = slot;
	initConfigurationDialog();
	ui->titleBar->setTitle(q_("Add New Telescope"));
	ui->lineEditTelescopeName->setText(QString("New Telescope %1").arg(QString::number(configuredSlot)));

	ui->doubleSpinBoxTelescopeDelay->setValue(SECONDS_FROM_MICROSECONDS(TelescopeControl::DEFAULT_DELAY));
}

void TelescopeConfigurationDialog::initExistingTelescopeConfiguration(int slot)
{
	configuredSlot = slot;
	initConfigurationDialog();
	ui->titleBar->setTitle(q_("Configure Telescope"));

	// Read the telescope properties
	QString name;
	TelescopeControl::ConnectionType connectionType;
	QString equinox;
	QString host;
	int portTCP;
	int delay;
	bool connectAtStartup;
	QList<double> circles;
	QString deviceModelName;
	QString serialPortName;
	QString rts2Url;
	QString rts2Username;
	QString rts2Password;
	int rts2Refresh;
	QString ascomDeviceId;
	bool ascomUseDeviceEqCoordType;
	int alpacaDeviceNumber;

	if (!telescopeManager->getTelescopeAtSlot(slot, connectionType, name, equinox, host, portTCP, delay,
		  connectAtStartup, circles, deviceModelName, serialPortName, rts2Url, rts2Username, rts2Password,
		  rts2Refresh, ascomDeviceId, ascomUseDeviceEqCoordType, alpacaDeviceNumber))
	{
		// TODO: Add better debug
		qCWarning(Telescopes) << "Cannot get telescope for slot" << slot;
		return;
	}
	ui->lineEditTelescopeName->setText(name);

	if (connectionType == TelescopeControl::ConnectionInternal && !deviceModelName.isEmpty())
	{
		ui->radioButtonTelescopeLocal->setChecked(true);
		ui->lineEditHostName->setText("localhost"); // TODO: Remove magic word!

		// Make the current device model selected in the list
		int index = ui->comboBoxDeviceModel->findText(deviceModelName);
		if (index < 0)
		{
			qCWarning(Telescopes) << "TelescopeConfigurationDialog: Current device model is not in the list?";
			emit changesDiscarded();
			return;
		}
		else
			ui->comboBoxDeviceModel->setCurrentIndex(index);

		// A directly-connected device uses either a serial port or a network
		// (TCP/IP) connection. An empty serial port with a host name stored
		// means the device protocol is spoken over TCP.
		if (serialPortName.isEmpty() && !host.isEmpty())
		{
			ui->radioButtonNetworkConnection->setChecked(true);
			ui->lineEditDeviceHost->setText(host);
			ui->spinBoxDevicePort->setValue(portTCP);
		}
		else
		{
			ui->radioButtonSerialConnection->setChecked(true);
			// Initialize the serial port value
#if (QT_VERSION>=QT_VERSION_CHECK(5,14,0))
			emit ui->comboSerialPort->textActivated(serialPortName);
#else
			ui->comboSerialPort->activated(serialPortName);
#endif
			ui->comboSerialPort->setEditText(serialPortName);
		}
		updateDeviceConnectionMediumState();
	}
	else if (connectionType == TelescopeControl::ConnectionRemote)
	{
		ui->radioButtonTelescopeConnection->setChecked(true); // Calls toggleTypeConnection(true)
		ui->lineEditHostName->setText(host);
	}
	else if (connectionType == TelescopeControl::ConnectionLocal)
	{
		ui->radioButtonTelescopeConnection->setChecked(true);
		ui->lineEditHostName->setText("localhost");
	}
	else if (connectionType == TelescopeControl::ConnectionVirtual)
	{
		ui->radioButtonTelescopeVirtual->setChecked(true);
	}
	else if (connectionType == TelescopeControl::ConnectionRTS2)
	{
		ui->radioButtonTelescopeRTS2->setChecked(true);
		ui->lineEditRTS2Url->setText(rts2Url);
		ui->lineEditRTS2Username->setText(rts2Username);
		ui->lineEditRTS2Password->setText(rts2Password);
		ui->doubleSpinBoxRTS2Refresh->setValue(SECONDS_FROM_MICROSECONDS(rts2Refresh));
	}
	else if (connectionType == TelescopeControl::ConnectionAlpaca)
	{
		ui->radioButtonTelescopeAlpaca->setChecked(true);
		alpacaWidget->setHost(host);
		alpacaWidget->setPort(portTCP);
		alpacaWidget->setDeviceNumber(alpacaDeviceNumber);
	}
	#ifdef ENABLE_INDI
	else if (connectionType == TelescopeControl::ConnectionINDI)
	{
		ui->radioButtonTelescopeINDI->setChecked(true);
		indiWidget->setHost(host);
		indiWidget->setPort(portTCP);
		indiWidget->setSelectedDevice(deviceModelName);
	}
	#endif
	#if defined(Q_OS_WIN)
	else if (connectionType == TelescopeControl::ConnectionASCOM)
	{
		ui->radioButtonTelescopeASCOM->setChecked(true);
		ascomWidget->setSelectedDevice(ascomDeviceId);
		ascomWidget->setUseDeviceEqCoordType(ascomUseDeviceEqCoordType);
	}
	#endif

	// Equinox
	if (connectionType == TelescopeControl::ConnectionAlpaca && ascomUseDeviceEqCoordType)
		ui->radioButtonEquinoxAuto->setChecked(true);
	else if (equinox == "JNow")
		ui->radioButtonJNow->setChecked(true);
	else
		ui->radioButtonJ2000->setChecked(true);

	// Circles
	if (!circles.isEmpty())
	{
		ui->checkBoxCircles->setChecked(true);

		QStringList circleList;
		for (int i = 0; i < circles.size(); i++)
			circleList.append(QString::number(circles[i]));
		ui->lineEditCircleList->setText(circleList.join(", "));
	}

	// TCP port
	ui->spinBoxTCPPort->setValue(portTCP);

	// Delay
	ui->doubleSpinBoxTelescopeDelay->setValue(SECONDS_FROM_MICROSECONDS(delay)); // Microseconds to seconds

	// Connect at startup
	ui->checkBoxConnectAtStartup->setChecked(connectAtStartup);
}

void TelescopeConfigurationDialog::toggleTypeLocal(bool isChecked)
{
	if (isChecked)
	{
		// Re-initialize values that may have been changed
		ui->comboBoxDeviceModel->setCurrentIndex(0);
		QStringList* plist = listSerialPorts();
#if (QT_VERSION>=QT_VERSION_CHECK(5,14,0))
		emit ui->comboSerialPort->textActivated(plist->value(0));
#else
		ui->comboSerialPort->activated(plist->value(0));
#endif
		ui->comboSerialPort->setEditText(plist->value(0));
		delete (plist);
		ui->lineEditHostName->setText("localhost");
		ui->spinBoxTCPPort->setValue(DEFAULT_TCP_PORT_FOR_SLOT(configuredSlot));

		// Default a directly-connected device to the serial port medium
		ui->radioButtonSerialConnection->setChecked(true);
		updateDeviceConnectionMediumState();

		ui->groupBoxDeviceSettings->show();

		ui->scrollArea->ensureWidgetVisible(ui->groupBoxTelescopeProperties);
	}
	else
	{
		ui->groupBoxDeviceSettings->hide();
	}
}

bool TelescopeConfigurationDialog::currentDeviceModelSupportsNetwork() const
{
	const QString deviceModelName = ui->comboBoxDeviceModel->currentText();
	const QString server = telescopeManager->getDeviceModels().value(deviceModelName).server;
	return server == QLatin1String("TelescopeServerLx200") ||
	       server == QLatin1String("TelescopeServerNexStar");
}

void TelescopeConfigurationDialog::updateDeviceConnectionMediumState()
{
	const bool networkSupported = currentDeviceModelSupportsNetwork();
	ui->radioButtonNetworkConnection->setEnabled(networkSupported);
	// If the selected device model cannot be reached over the network, fall
	// back to the serial port medium.
	if (!networkSupported && ui->radioButtonNetworkConnection->isChecked())
		ui->radioButtonSerialConnection->setChecked(true);

	const bool network = networkSupported && ui->radioButtonNetworkConnection->isChecked();

	ui->labelSerialPort->setVisible(!network);
	ui->comboSerialPort->setVisible(!network);
	ui->labelDeviceHost->setVisible(network);
	ui->lineEditDeviceHost->setVisible(network);
	ui->labelDevicePort->setVisible(network);
	ui->spinBoxDevicePort->setVisible(network);
}

void TelescopeConfigurationDialog::toggleDeviceConnectionMedium(bool networkChecked)
{
	Q_UNUSED(networkChecked)
	updateDeviceConnectionMediumState();
}

void TelescopeConfigurationDialog::toggleTypeConnection(bool isChecked)
{
	if (isChecked)
	{
		// Re-initialize values that may have been changed
		ui->lineEditHostName->setText("localhost");
		ui->spinBoxTCPPort->setValue(DEFAULT_TCP_PORT_FOR_SLOT(configuredSlot));

		ui->groupBoxConnectionSettings->show();

		ui->scrollArea->ensureWidgetVisible(ui->groupBoxTelescopeProperties);
	}
	else
	{
		ui->groupBoxConnectionSettings->hide();
	}
}

void TelescopeConfigurationDialog::toggleTypeVirtual(bool isChecked)
{
	Q_UNUSED(isChecked)
	ui->scrollArea->ensureWidgetVisible(ui->groupBoxTelescopeProperties);
}

void TelescopeConfigurationDialog::toggleTypeRTS2(bool isChecked)
{
	if (isChecked)
	{
		// Re-initialize values that may have been changed
		ui->lineEditRTS2Url->setText("localhost:8889");

		ui->groupBoxRTS2Settings->show();

		ui->scrollArea->ensureWidgetVisible(ui->groupBoxRTS2Settings);
	}
	else
	{
		ui->groupBoxRTS2Settings->hide();
	}
}

void TelescopeConfigurationDialog::toggleTypeAlpaca(bool enabled)
{
	alpacaWidget->setVisible(enabled);
	// Alpaca devices report their coordinate system, so "Auto" is offered (and the default) only for them.
	// Loading a saved telescope sets the equinox after this, so its stored choice still wins.
	ui->radioButtonEquinoxAuto->setVisible(enabled);
	// "(default)" next to J2000 would be wrong for Alpaca, where Auto is the default.
	ui->radioButtonJ2000->setText(enabled ? q_("J2000") : q_("J2000 (default)"));
	if (enabled)
		ui->radioButtonEquinoxAuto->setChecked(true);
	else if (ui->radioButtonEquinoxAuto->isChecked())
		ui->radioButtonJ2000->setChecked(true);
	if (enabled)
		ui->scrollArea->ensureWidgetVisible(alpacaWidget);
}

#ifdef ENABLE_INDI
void TelescopeConfigurationDialog::toggleTypeINDI(bool enabled)
{
	indiWidget->setVisible(enabled);
}
#endif

#if defined(Q_OS_WIN)
void TelescopeConfigurationDialog::toggleTypeASCOM(bool enabled)
{
	ascomWidget->setVisible(enabled);	
}
#endif

void TelescopeConfigurationDialog::buttonSavePressed()
{
	// Main telescope properties
	QString name = ui->lineEditTelescopeName->text().trimmed();

	if (name.isEmpty()) return;

	QString host = ui->lineEditHostName->text();

	if (host.isEmpty()) // Remove validation of hostname
		return;

	int delay = qRound(MICROSECONDS_FROM_SECONDS(ui->doubleSpinBoxTelescopeDelay->value()));
	int portTCP = ui->spinBoxTCPPort->value();
	bool connectAtStartup = ui->checkBoxConnectAtStartup->isChecked();

	// Circles
	// TODO: This will change if there is a validator for that field
	QList<double> circles;
	QString rawCircles = ui->lineEditCircleList->text().trimmed();
	QStringList circleStrings;
	if (ui->checkBoxCircles->isChecked() && !(rawCircles.isEmpty()))
	{
		#if (QT_VERSION>=QT_VERSION_CHECK(5, 14, 0))
		circleStrings = rawCircles.simplified().remove(' ').split(',', Qt::SkipEmptyParts);
		#else
		circleStrings = rawCircles.simplified().remove(' ').split(',', QString::SkipEmptyParts);
		#endif
		circleStrings.removeDuplicates();
		circleStrings.sort();

		for (int i = 0; i < circleStrings.size(); i++)
		{
			if (i >= TelescopeControl::MAX_CIRCLE_COUNT) break;
			double circle = circleStrings.at(i).toDouble();
			if (circle > 0.0) circles.append(circle);
		}
	}

	QString equinox("J2000");
	if (ui->radioButtonJNow->isChecked()) equinox = "JNow";

	// Type and server properties
	// TODO: When adding, check for success!
	TelescopeControl::ConnectionType type = TelescopeControl::ConnectionNA;
	if (ui->radioButtonTelescopeLocal->isChecked())
	{
		type = TelescopeControl::ConnectionInternal;
		if (ui->radioButtonNetworkConnection->isChecked() && currentDeviceModelSupportsNetwork())
		{
			// Directly connected over TCP/IP (serial device protocol over the network)
			QString deviceHost = ui->lineEditDeviceHost->text().trimmed();
			if (deviceHost.isEmpty())
				return;
			int devicePort = ui->spinBoxDevicePort->value();
			// Pass an empty serial port so the slot is stored/started as a
			// network connection.
			telescopeManager->addTelescopeAtSlot(configuredSlot, type, name, equinox, deviceHost, devicePort, delay,
			  connectAtStartup, circles, ui->comboBoxDeviceModel->currentText(), QString());
		}
		else
		{
			// Read the serial port
			QString serialPortName = ui->comboSerialPort->currentText();
			telescopeManager->addTelescopeAtSlot(configuredSlot, type, name, equinox, host, portTCP, delay,
			  connectAtStartup, circles, ui->comboBoxDeviceModel->currentText(), serialPortName);
		}
	}
	else if (ui->radioButtonTelescopeConnection->isChecked())
	{
		if (host == "localhost")
			type = TelescopeControl::ConnectionLocal;
		else
			type = TelescopeControl::ConnectionRemote;
		telescopeManager->addTelescopeAtSlot(
		  configuredSlot, type, name, equinox, host, portTCP, delay, connectAtStartup, circles);
	}
	else if (ui->radioButtonTelescopeVirtual->isChecked())
	{
		type = TelescopeControl::ConnectionVirtual;
		telescopeManager->addTelescopeAtSlot(
		  configuredSlot, type, name, equinox, QString(), portTCP, delay, connectAtStartup, circles);
	}
	else if (ui->radioButtonTelescopeRTS2->isChecked())
	{
		type = TelescopeControl::ConnectionRTS2;
		telescopeManager->addTelescopeAtSlot(configuredSlot, type, name, equinox, host, portTCP, delay,
		  connectAtStartup, circles, QString(), QString(), ui->lineEditRTS2Url->text(),
		  ui->lineEditRTS2Username->text(), ui->lineEditRTS2Password->text(),
		  qRound(MICROSECONDS_FROM_SECONDS(ui->doubleSpinBoxRTS2Refresh->value())));
	}
	else if (ui->radioButtonTelescopeAlpaca->isChecked())
	{
		type = TelescopeControl::ConnectionAlpaca;
		if (alpacaWidget->host().isEmpty())
			return;
		if (!telescopeManager->addTelescopeAtSlot(configuredSlot, type, name, equinox, alpacaWidget->host(), alpacaWidget->port(),
		  delay, connectAtStartup, circles, QString(), QString(), QString(), QString(), QString(), -1, QString(),
		  ui->radioButtonEquinoxAuto->isChecked(), alpacaWidget->deviceNumber()))
		{
			QMessageBox::warning(&StelMainView::getInstance(), q_("Telescope Control"),
			                     q_("Could not save the telescope \"%1\": check the host, port and device number.").arg(name));
			return;
		}
	}
	#ifdef ENABLE_INDI
	else if (ui->radioButtonTelescopeINDI->isChecked())
	{
		type = TelescopeControl::ConnectionINDI;
		telescopeManager->addTelescopeAtSlot(configuredSlot, type, name, equinox, indiWidget->host(), indiWidget->port(), delay, connectAtStartup, circles, indiWidget->selectedDevice());
	}
	#endif
	#if defined(Q_OS_WIN)
	else if (ui->radioButtonTelescopeASCOM->isChecked())
	{
		type = TelescopeControl::ConnectionASCOM;
		telescopeManager->addTelescopeAtSlot(configuredSlot, type, name, equinox, host, portTCP, delay,
		  connectAtStartup, circles, QString(), QString(), QString(), QString(), QString(), -1,
		  ascomWidget->selectedDevice(), ascomWidget->useDeviceEqCoordType());
	}
	#endif

	emit changesSaved(name, type);
}

void TelescopeConfigurationDialog::buttonDiscardPressed()
{
	emit changesDiscarded();
}

void TelescopeConfigurationDialog::deviceModelSelected(int modelIndex)
{
	const QString& deviceModelName=ui->comboBoxDeviceModel->itemText(modelIndex);
	ui->labelDeviceModelDescription->setText(
	  q_(telescopeManager->getDeviceModels().value(deviceModelName).description));
	ui->doubleSpinBoxTelescopeDelay->setValue(
	  SECONDS_FROM_MICROSECONDS(telescopeManager->getDeviceModels().value(deviceModelName).defaultDelay));

	// The serial/network choice depends on the selected device model
	updateDeviceConnectionMediumState();
}

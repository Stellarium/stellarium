/*
 * Stellarium Telescope Control plug-in: ASCOM Alpaca settings widget
 * Copyright (C) 2026 r0msmith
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

#include "TelescopeClientAlpacaWidget.hpp"

#include <QButtonGroup>
#include <QComboBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QSpinBox>
#include <QVBoxLayout>

#include "StelApp.hpp"
#include "StelTranslator.hpp"

TelescopeClientAlpacaWidget::TelescopeClientAlpacaWidget(QWidget* parent)
	: QWidget(parent)
	, mGroup(new QGroupBox(this))
	, mHostLabel(new QLabel(mGroup))
	, mHost(new QLineEdit(mGroup))
	, mPortLabel(new QLabel(mGroup))
	, mPort(new QSpinBox(mGroup))
	, mDeviceLabel(new QLabel(mGroup))
	, mDevice(new QSpinBox(mGroup))
	, mDiscoverButton(new QPushButton(mGroup))
	, mDiscovered(new QComboBox(mGroup))
	, mEqSourceLabel(new QLabel(mGroup))
	, mEqFromDevice(new QRadioButton(mGroup))
	, mEqFromStellarium(new QRadioButton(mGroup))
	, mDiscovery(new AlpacaDiscovery(this))
{
	mHost->setText(QStringLiteral("localhost"));
	mPort->setRange(1, 65535);
	mPort->setValue(DEFAULT_PORT);
	mDevice->setRange(0, 9999);
	mDiscovered->setEnabled(false);
	mEqFromDevice->setChecked(true);
	auto* eqGroup = new QButtonGroup(this);
	eqGroup->addButton(mEqFromDevice);
	eqGroup->addButton(mEqFromStellarium);

	auto* discoverRow = new QHBoxLayout;
	discoverRow->addWidget(mDiscoverButton);
	discoverRow->addWidget(mDiscovered, 1);

	auto* form = new QFormLayout;
	form->addRow(mHostLabel, mHost);
	form->addRow(mPortLabel, mPort);
	form->addRow(mDeviceLabel, mDevice);

	auto* groupLayout = new QVBoxLayout(mGroup);
	groupLayout->addLayout(discoverRow);
	groupLayout->addLayout(form);
	groupLayout->addWidget(mEqSourceLabel);
	groupLayout->addWidget(mEqFromDevice);
	groupLayout->addWidget(mEqFromStellarium);

	auto* layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->addWidget(mGroup);

	connect(mDiscoverButton, &QPushButton::clicked, this, &TelescopeClientAlpacaWidget::discover);
	connect(mDiscovery, &AlpacaDiscovery::finished, this, &TelescopeClientAlpacaWidget::discoveryFinished);
	connect(mDiscovered, qOverload<int>(&QComboBox::activated), this, &TelescopeClientAlpacaWidget::discoveredSelected);
	connect(&StelApp::getInstance(), &StelApp::languageChanged, this, &TelescopeClientAlpacaWidget::retranslate);
	retranslate();
}

void TelescopeClientAlpacaWidget::retranslate()
{
	mGroup->setTitle(q_("ASCOM Alpaca Settings"));
	mHostLabel->setText(q_("Host:"));
	mPortLabel->setText(q_("Port:"));
	mDeviceLabel->setText(q_("Device number:"));
	mDiscoverButton->setText(q_("Discover"));
	mDiscoverButton->setToolTip(q_("Search the local network for Alpaca telescopes. Discovery does not cross subnets; enter remote servers manually."));
	mEqSourceLabel->setText(q_("Source for coordinate system:"));
	mEqFromDevice->setText(q_("Let Alpaca device decide"));
	mEqFromDevice->setToolTip(q_("Use the device's EquatorialSystem property. Most mounts report this correctly."));
	mEqFromStellarium->setText(q_("Use Stellarium settings"));
	mEqFromStellarium->setToolTip(q_("Use the coordinate system that is configured in the general telescope properties for this telescope."));
}

void TelescopeClientAlpacaWidget::discover()
{
	mDiscoverButton->setEnabled(false);
	mDiscovered->clear();
	mDiscovered->addItem(q_("Searching..."));
	mDiscovered->setEnabled(false);
	mDiscovery->discover();
}

void TelescopeClientAlpacaWidget::discoveryFinished(const QList<AlpacaDiscovery::Telescope>& telescopes)
{
	mTelescopes = telescopes;
	mDiscovered->clear();
	mDiscoverButton->setEnabled(true);
	if (telescopes.isEmpty())
	{
		mDiscovered->addItem(q_("No Alpaca telescopes found"));
		return;
	}
	for (const auto& t : telescopes)
		mDiscovered->addItem(QStringLiteral("%1 (%2:%3, #%4)").arg(t.name, t.host).arg(t.port).arg(t.deviceNumber));
	mDiscovered->setEnabled(true);
	discoveredSelected(0);
}

void TelescopeClientAlpacaWidget::discoveredSelected(int index)
{
	if (index < 0 || index >= mTelescopes.size())
		return;
	const auto& t = mTelescopes.at(index);
	setHost(t.host);
	setPort(t.port);
	setDeviceNumber(t.deviceNumber);
}

QString TelescopeClientAlpacaWidget::host() const { return mHost->text().trimmed(); }
void TelescopeClientAlpacaWidget::setHost(const QString& host) { mHost->setText(host); }
int TelescopeClientAlpacaWidget::port() const { return mPort->value(); }
void TelescopeClientAlpacaWidget::setPort(int port) { mPort->setValue(port > 0 ? port : DEFAULT_PORT); }
int TelescopeClientAlpacaWidget::deviceNumber() const { return mDevice->value(); }
void TelescopeClientAlpacaWidget::setDeviceNumber(int device) { mDevice->setValue(device); }
bool TelescopeClientAlpacaWidget::useDeviceEqCoordType() const { return mEqFromDevice->isChecked(); }
void TelescopeClientAlpacaWidget::setUseDeviceEqCoordType(bool useDevice)
{
	mEqFromDevice->setChecked(useDevice);
	mEqFromStellarium->setChecked(!useDevice);
}

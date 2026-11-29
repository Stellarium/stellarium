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

#ifndef TELESCOPECLIENTALPACAWIDGET_HPP
#define TELESCOPECLIENTALPACAWIDGET_HPP

#include <QWidget>
#include "AlpacaDiscovery.hpp"

class QComboBox;
class QGroupBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QRadioButton;
class QSpinBox;

class TelescopeClientAlpacaWidget : public QWidget
{
	Q_OBJECT

public:
	explicit TelescopeClientAlpacaWidget(QWidget* parent = nullptr);

	QString host() const;
	void setHost(const QString& host);
	int port() const;
	void setPort(int port);
	int deviceNumber() const;
	void setDeviceNumber(int device);
	bool useDeviceEqCoordType() const;
	void setUseDeviceEqCoordType(bool useDevice);

	static constexpr int DEFAULT_PORT = 11111; //!< Alpaca reference default

private slots:
	void retranslate();
	void discover();
	void discoveryFinished(const QList<AlpacaDiscovery::Telescope>& telescopes);
	void discoveredSelected(int index);

private:
	QGroupBox* mGroup;
	QLabel* mHostLabel;
	QLineEdit* mHost;
	QLabel* mPortLabel;
	QSpinBox* mPort;
	QLabel* mDeviceLabel;
	QSpinBox* mDevice;
	QPushButton* mDiscoverButton;
	QComboBox* mDiscovered;
	QLabel* mEqSourceLabel;
	QRadioButton* mEqFromDevice;
	QRadioButton* mEqFromStellarium;
	AlpacaDiscovery* mDiscovery;
	QList<AlpacaDiscovery::Telescope> mTelescopes;
};

#endif // TELESCOPECLIENTALPACAWIDGET_HPP

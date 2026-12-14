/*
 * Stellarium Telescope Control plug-in: ASCOM Alpaca tests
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

#ifndef TESTTELESCOPECONTROL_ALPACA_HPP
#define TESTTELESCOPECONTROL_ALPACA_HPP

#include <QObject>

class AlpacaDevice;
class FakeAlpacaServer;

//! Tests for the ASCOM Alpaca client, run against an in-process fake Alpaca server (FakeAlpacaServer.hpp).
class TestTelescopeControl_Alpaca : public QObject
{
	Q_OBJECT

private:
	static AlpacaDevice* makeDevice(FakeAlpacaServer& server, QObject* parent = nullptr);

private slots:
	// Connecting and polling
	void startReadsCapabilitiesAndPollsDeviceState();
	void doesNotSpamConnectedAndNeverDisconnects();
	void connectsDisconnectedDeviceOnce();
	void fallsBackToPropertiesWithoutDeviceState();
	void neverOverlapsPollsOnASlowLink();

	// Commands
	void slewEnablesTrackingThenSlews();
	void parkedMountRefusesSlew();
	void syncAndAbort();
	void abortCancelsAGotoStillInItsChecks();
	void abortIsRepeatedAfterASlewAlreadySent();
	void reportsCommandErrorsFromTheMount();
	void pollFailuresAreNotReportedAsCommandErrors();

	// Outages and reconnecting
	void reconnectsAfterHubRestart();
	void doesNotOverlapReconnectAttempts();
	void keepsRetryingWhileHubIsUnreachable();
	void retriesWhenHubIsUnreachableAtStartup();
	void reprobesDeviceStateOnReconnect();
	void reconnectsWhenServerAnswersWhileDisconnected();
	void doesNotRetryWhileHealthy();
	void goesOfflineWhenServerDisappears();
	void goesOfflineWhenServerStopsAnswering();

	// Telescope client
	void markerShowsThePolledPosition();
	void syncAndAbortAvailableBeforeCapabilitiesArrive();

	// Parameters and coordinates
	void parsesParams();
	void acceptsAnyClientPort();
	void choosesCoordinateSystem();
	void precessesToFixedEpochs();
};

#endif // TESTTELESCOPECONTROL_ALPACA_HPP

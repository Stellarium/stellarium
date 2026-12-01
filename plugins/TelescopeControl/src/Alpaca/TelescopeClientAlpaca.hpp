/*
 * Stellarium Telescope Control plug-in: ASCOM Alpaca telescope client
 * Copyright (C) 2026 r0msmith
 * Structure follows the ASCOM client by Gion Kunz and the Alpaca port
 * skeleton by Georg Zotti (Stellarium PR #4148).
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

#ifndef TELESCOPECLIENTALPACA_HPP
#define TELESCOPECLIENTALPACA_HPP

#include "TelescopeClient.hpp"
#include "TelescopeControl.hpp"
#include "AlpacaDevice.hpp"

//! Telescope client for ASCOM Alpaca devices (all platforms).
//! params format: host:port:deviceNumber:useDeviceEqCoordType
//! e.g. "192.168.1.50:6800:0:true"
class TelescopeClientAlpaca : public TelescopeClient
{
	Q_OBJECT

public:
	TelescopeClientAlpaca(const QString& name = "Alpaca", const QString& params = QString(),
	                      TelescopeControl::Equinox eq = TelescopeControl::EquinoxJ2000, int slot = 0);
	~TelescopeClientAlpaca() override;

	Vec3d getJ2000EquatorialPos(const StelCore* core) const override;
	void telescopeGoto(const Vec3d& j2000Pos, StelObjectP selectObject) override;
	void telescopeSync(const Vec3d& j2000Pos, StelObjectP selectObject) override;
	bool isTelescopeSyncSupported() const override { return true; }
	void telescopeAbortSlew() override;
	bool isAbortSlewSupported() const override { return true; }
	//! Cheap: answers from the last poll. Called every frame, so it must never touch the network.
	bool isConnected() const override;
	bool hasKnownPosition() const override;

	//! The equatorial frame of the device's coordinates.
	enum class Frame { J2000, JNow, B1950, J2050 };
	static Frame deviceFrame(AlpacaDevice::EquatorialCoordinateType coordinateType, bool useDeviceEqCoordType,
	                         TelescopeControl::Equinox equinox);
	//! Precess J2000 to the mean equator and equinox of B1950 or J2050, and back.
	static Vec3d j2000ToFixedEpoch(const Vec3d& j2000Pos, Frame frame);
	static Vec3d fixedEpochToJ2000(const Vec3d& pos, Frame frame);
	//! Any TCP port: the client only connects out, so unlike a local telescope server it may use ports below 1024.
	static bool isValidPort(int port) { return port > 0 && port <= 65535; }
	//! Parse "host:port:device:useDeviceEqCoordType". Returns false if malformed.
	static bool parseParams(const QString& params, QString& host, int& port, int& device, bool& useDeviceEqCoordType);

private:
	bool prepareCommunication() override { return true; }
	void performCommunication() override;
	void onStateUpdated();
	void onSlewRefusedParked();
	void onCommandFailed(const QString& command, const QString& message);
	Frame frame() const;
	void j2000ToDevice(const Vec3d& j2000Pos, double& ra, double& dec) const;

	AlpacaDevice* mDevice = nullptr;
	TelescopeControl::Equinox mEquinox;
	bool mUseDeviceEqCoordType = true;
	Vec3d mPosition; //!< J2000, from the last poll; shown as is, without smoothing
};

#endif // TELESCOPECLIENTALPACA_HPP

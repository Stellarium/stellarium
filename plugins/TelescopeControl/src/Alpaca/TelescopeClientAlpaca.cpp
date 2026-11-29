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

#include "TelescopeClientAlpaca.hpp"
#include "common/TelescopeLogging.hpp"

#include <QMessageBox>
#include <QRegularExpression>
#include <cmath>

#include "StelApp.hpp"
#include "StelCore.hpp"
#include "StelMainView.hpp"
#include "StelTranslator.hpp"
#include "StelUtils.hpp"
#include "precession.h"

TelescopeClientAlpaca::TelescopeClientAlpaca(const QString& name, const QString& params,
                                             TelescopeControl::Equinox eq, int slot)
	: TelescopeClient(name, slot)
	, mEquinox(eq)
	, mInterpolatedPosition(1, 0, 0)
	, mCurrentTargetPosition(1, 0, 0)
{
	QString host;
	int port = 0;
	int device = 0;
	if (!parseParams(params, host, port, device, mUseDeviceEqCoordType))
	{
		qCWarning(Telescopes) << getLogPrefix() << "TelescopeClientAlpaca: invalid parameters" << params;
		return;
	}
	qCInfo(Telescopes) << getLogPrefix() << "TelescopeClientAlpaca" << name << "->" << host << port << "device" << device;

	mDevice = new AlpacaDevice(host, port, device, this);
	connect(mDevice, &AlpacaDevice::stateUpdated, this, &TelescopeClientAlpaca::onStateUpdated);
	connect(mDevice, &AlpacaDevice::slewRefusedParked, this, &TelescopeClientAlpaca::onSlewRefusedParked);
	connect(mDevice, &AlpacaDevice::commandFailed, this, &TelescopeClientAlpaca::onCommandFailed);
	mDevice->start();
}

TelescopeClientAlpaca::~TelescopeClientAlpaca()
{
	// AlpacaDevice never sets Connected=false: other clients may share the mount.
}

bool TelescopeClientAlpaca::parseParams(const QString& params, QString& host, int& port, int& device, bool& useDeviceEqCoordType)
{
	// The host may itself contain colons (IPv6), so anchor on the last three fields.
	static const QRegularExpression rx("^(.+):(\\d{1,5}):(\\d{1,4}):(true|false)$");
	const QRegularExpressionMatch m = rx.match(params.trimmed());
	if (!m.hasMatch())
		return false;
	host = m.captured(1).trimmed();
	if (host.startsWith('[') && host.endsWith(']'))
		host = host.mid(1, host.size() - 2);
	port = m.captured(2).toInt();
	device = m.captured(3).toInt();
	useDeviceEqCoordType = m.captured(4) == QLatin1String("true");
	return !host.isEmpty() && port > 0 && port <= 65535;
}

TelescopeClientAlpaca::Frame TelescopeClientAlpaca::deviceFrame(AlpacaDevice::EquatorialCoordinateType coordinateType,
                                                                 bool useDeviceEqCoordType, TelescopeControl::Equinox equinox)
{
	if (!useDeviceEqCoordType)
		return equinox == TelescopeControl::EquinoxJNow ? Frame::JNow : Frame::J2000;
	switch (coordinateType)
	{
		case AlpacaDevice::EquatorialCoordinateType::J2000: return Frame::J2000;
		case AlpacaDevice::EquatorialCoordinateType::B1950: return Frame::B1950;
		case AlpacaDevice::EquatorialCoordinateType::J2050: return Frame::J2050;
		default: return Frame::JNow; // Topocentric, and Other like the ASCOM client
	}
}

namespace
{
//! J2000 to the mean equator and equinox of jde, built like StelCore's matJ2000ToJ1875.
Mat4d matJ2000ToMeanEquinox(double jde)
{
	double eps, chi, omega, psi;
	getPrecessionAnglesVondrak(jde, &eps, &chi, &omega, &psi);
	const Mat4d m = Mat4d::xrotation(84381.406 / 3600. * M_PI / 180.) * Mat4d::zrotation(-psi)
	                * Mat4d::xrotation(-omega) * Mat4d::zrotation(chi);
	return m.transpose();
}

const Mat4d& fixedEpochMatrix(TelescopeClientAlpaca::Frame frame)
{
	static const Mat4d b1950 = matJ2000ToMeanEquinox(StelUtils::getJDFromBesselianEpoch(1950.0));
	static const Mat4d j2050 = matJ2000ToMeanEquinox(StelUtils::getJDFromJulianEpoch(2050.0));
	return frame == TelescopeClientAlpaca::Frame::B1950 ? b1950 : j2050;
}
}

Vec3d TelescopeClientAlpaca::j2000ToFixedEpoch(const Vec3d& j2000Pos, Frame frame)
{
	return fixedEpochMatrix(frame) * j2000Pos;
}

Vec3d TelescopeClientAlpaca::fixedEpochToJ2000(const Vec3d& pos, Frame frame)
{
	return fixedEpochMatrix(frame).transpose() * pos;
}

TelescopeClientAlpaca::Frame TelescopeClientAlpaca::frame() const
{
	return mDevice ? deviceFrame(mDevice->equatorialSystem(), mUseDeviceEqCoordType, mEquinox) : Frame::J2000;
}

void TelescopeClientAlpaca::onStateUpdated()
{
	const AlpacaDevice::State s = mDevice->state();
	Vec3d position;
	StelUtils::spheToRect(s.ra * M_PI / 12.0, s.dec * M_PI / 180.0, position);
	const Frame f = frame();
	if (f == Frame::JNow)
	{
		const StelCore* core = StelApp::getInstance().getCore();
		// If the device corrects for refraction itself, Stellarium must not do it again
		position = core->equinoxEquToJ2000(position, mDevice->doesRefraction() ? StelCore::RefractionOff : StelCore::RefractionOn);
	}
	else if (f == Frame::B1950 || f == Frame::J2050)
		position = fixedEpochToJ2000(position, f);
	mCurrentTargetPosition = position;
}

void TelescopeClientAlpaca::performCommunication()
{
	// No I/O here: this runs every frame. Just ease the reticle towards the last polled position.
	mInterpolatedPosition = mInterpolatedPosition * 10 + mCurrentTargetPosition;
	const double lq = mInterpolatedPosition.normSquared();
	if (lq > 0.0)
		mInterpolatedPosition *= (1.0 / std::sqrt(lq));
	else
		mInterpolatedPosition = mCurrentTargetPosition;
}

Vec3d TelescopeClientAlpaca::getJ2000EquatorialPos(const StelCore*) const
{
	return mInterpolatedPosition;
}

void TelescopeClientAlpaca::j2000ToDevice(const Vec3d& j2000Pos, double& ra, double& dec) const
{
	Vec3d position = j2000Pos;
	const Frame f = frame();
	if (f == Frame::JNow)
	{
		const StelCore* core = StelApp::getInstance().getCore();
		position = core->j2000ToEquinoxEqu(j2000Pos, mDevice->doesRefraction() ? StelCore::RefractionOff : StelCore::RefractionOn);
	}
	else if (f == Frame::B1950 || f == Frame::J2050)
		position = j2000ToFixedEpoch(j2000Pos, f);
	double raRad = std::atan2(position[1], position[0]);
	if (raRad < 0)
		raRad += 2.0 * M_PI;
	ra = raRad * 12.0 / M_PI;
	dec = std::atan2(position[2], std::sqrt(position[0] * position[0] + position[1] * position[1])) * 180.0 / M_PI;
}

void TelescopeClientAlpaca::telescopeGoto(const Vec3d& j2000Pos, StelObjectP selectObject)
{
	Q_UNUSED(selectObject)
	if (!isConnected())
		return;
	double ra, dec;
	j2000ToDevice(j2000Pos, ra, dec);
	mDevice->slewToCoordinates(ra, dec);
}

void TelescopeClientAlpaca::telescopeSync(const Vec3d& j2000Pos, StelObjectP selectObject)
{
	Q_UNUSED(selectObject)
	if (!isConnected())
	{
		qCWarning(Telescopes) << "Alpaca: sync ignored, the telescope is not connected";
		return;
	}
	double ra, dec;
	j2000ToDevice(j2000Pos, ra, dec);
	mDevice->syncToCoordinates(ra, dec);
}

// isTelescopeSyncSupported() is always true: the Slew dialog asks only once, when the client
// is created, before the device's CanSync has arrived. A device without sync support refuses
// it with a visible message (see AlpacaDevice::syncToCoordinates).

void TelescopeClientAlpaca::telescopeAbortSlew()
{
	if (isConnected())
		mDevice->abortSlew();
}

void TelescopeClientAlpaca::onSlewRefusedParked()
{
	QMessageBox::warning(&StelMainView::getInstance(), "Stellarium",
	  q_("Can't slew a telescope which is parked. Unpark before performing any goto command."));
}

void TelescopeClientAlpaca::onCommandFailed(const QString& command, const QString& message)
{
	// Show what the mount said, e.g. an AM5 refusing a sync across the meridian.
	QMessageBox::warning(&StelMainView::getInstance(), "Stellarium",
	  q_("The telescope \"%1\" refused the %2 command:\n%3").arg(getEnglishName(), command, message));
}

bool TelescopeClientAlpaca::isConnected() const
{
	return mDevice && mDevice->isOnline();
}

bool TelescopeClientAlpaca::hasKnownPosition() const
{
	return mDevice && mDevice->hasState();
}

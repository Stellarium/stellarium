/*
 * Stellarium Telescope Control plug-in: ASCOM Alpaca telescope device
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

#include "AlpacaDevice.hpp"
#include "common/TelescopeLogging.hpp"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRandomGenerator>
#include <QSharedPointer>

namespace
{
const QString API_PATH = QStringLiteral("/api/v1/telescope/%1/%2");

QString boolString(bool value) { return value ? QStringLiteral("True") : QStringLiteral("False"); }

//! Ends a request that gets no complete answer within timeoutMs (with OperationCanceledError).
//! A plain timer rather than QNetworkRequest::setTransferTimeout(), which needs Qt 5.15.
void abortOnTimeout(QNetworkReply* reply, int timeoutMs)
{
	QTimer::singleShot(timeoutMs, reply, &QNetworkReply::abort);
}

}

AlpacaDevice::AlpacaDevice(const QString& host, int port, int deviceNumber, QObject* parent)
	: QObject(parent)
	, mNam(new QNetworkAccessManager(this))
	, mHost(host)
	, mPort(port)
	, mDeviceNumber(deviceNumber)
	, mClientId(QRandomGenerator::global()->bounded(1u, 65536u))
{
	mPollTimer.setSingleShot(false);
	connect(&mPollTimer, &QTimer::timeout, this, &AlpacaDevice::poll);
	mReconnectTimer.setInterval(DEFAULT_RECONNECT_INTERVAL_MS);
	connect(&mReconnectTimer, &QTimer::timeout, this, [this]() {
		if (mConnecting)
			return; // the previous attempt is still running (slow link); don't pile up a second one
		qCDebug(Telescopes) << "Alpaca: reconnecting to" << mHost << mPort << mDeviceNumber;
		connectSequence();
	});
}

AlpacaDevice::~AlpacaDevice()
{
	// Deliberately no "Connected=False": the connection is shared with other clients.
	mPollTimer.stop();
	mReconnectTimer.stop();
}

QUrl AlpacaDevice::memberUrl(const QString& member) const
{
	QUrl url;
	url.setScheme(QStringLiteral("http"));
	url.setHost(mHost);
	url.setPort(mPort);
	url.setPath(API_PATH.arg(mDeviceNumber).arg(member));
	return url;
}

void AlpacaDevice::addClientParams(QUrlQuery& query)
{
	query.addQueryItem(QStringLiteral("ClientID"), QString::number(mClientId));
	query.addQueryItem(QStringLiteral("ClientTransactionID"), QString::number(++mTransactionId));
}

void AlpacaDevice::get(const QString& member, Callback onSuccess, ErrorCallback onError)
{
	QUrl url = memberUrl(member);
	QUrlQuery query;
	addClientParams(query);
	url.setQuery(query);
	QNetworkRequest request(url);
	request.setRawHeader("Accept", "application/json");
	QNetworkReply* reply = mNam->get(request);
	abortOnTimeout(reply, mRequestTimeoutMs);
	connect(reply, &QNetworkReply::finished, this, [this, reply, member, onSuccess, onError]() { handleReply(reply, member, onSuccess, onError); });
}

void AlpacaDevice::put(const QString& member, const QUrlQuery& params, Callback onSuccess, ErrorCallback onError)
{
	QUrlQuery body(params);
	addClientParams(body);
	QNetworkRequest request(memberUrl(member));
	request.setRawHeader("Accept", "application/json");
	request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/x-www-form-urlencoded"));
	QNetworkReply* reply = mNam->put(request, body.toString(QUrl::FullyEncoded).toUtf8());
	abortOnTimeout(reply, mRequestTimeoutMs);
	connect(reply, &QNetworkReply::finished, this, [this, reply, member, onSuccess, onError]() { handleReply(reply, member, onSuccess, onError); });
}

void AlpacaDevice::handleReply(QNetworkReply* reply, const QString& member, Callback onSuccess, ErrorCallback onError)
{
	reply->deleteLater();
	QString error;
	QJsonValue value;
	if (reply->error() != QNetworkReply::NoError)
	{
		// Alpaca drivers report "not implemented" etc. with HTTP 400 and a plain-text body
		const QByteArray body = reply->isOpen() ? reply->readAll().left(200) : QByteArray(); // closed if aborted
		error = QStringLiteral("%1: %2").arg(member, body.isEmpty() ? reply->errorString() : QString::fromUtf8(body));
	}
	else
	{
		QJsonParseError parseError;
		const QJsonDocument doc = QJsonDocument::fromJson(reply->readAll(), &parseError);
		const QJsonObject obj = doc.object();
		if (parseError.error != QJsonParseError::NoError || !doc.isObject())
			error = QStringLiteral("%1: invalid JSON response").arg(member);
		else if (obj.value(QStringLiteral("ErrorNumber")).toInt() != 0)
			error = QStringLiteral("%1: Alpaca error 0x%2: %3")
			          .arg(member)
			          .arg(obj.value(QStringLiteral("ErrorNumber")).toInt(), 0, 16)
			          .arg(obj.value(QStringLiteral("ErrorMessage")).toString());
		else
			value = obj.value(QStringLiteral("Value"));
	}

	if (error.isEmpty())
	{
		if (onSuccess)
			onSuccess(value);
	}
	else if (onError)
		onError(error);
	else
		reportError(error);
}

void AlpacaDevice::reportError(const QString& message)
{
	mConnecting = false; // a failed connect sequence ends here; the retry timer tries again
	if (!mReconnectTimer.isActive())
		mReconnectTimer.start(); // also when the very first connect fails (hub not up yet)
	qCWarning(Telescopes) << "Alpaca" << mHost << mPort << mDeviceNumber << message;
	emit errorOccurred(message);
}

void AlpacaDevice::setOnline(bool online)
{
	if (online == mOnline)
		return;
	mOnline = online;
	emit onlineChanged(online);
}

void AlpacaDevice::start(int pollIntervalMs)
{
	mPollTimer.setInterval(pollIntervalMs);
	connectSequence();
}

void AlpacaDevice::connectSequence()
{
	mConnecting = true;
	get(QStringLiteral("connected"), [this](const QJsonValue& v) {
		if (v.toBool())
			readCapabilities();
		else
		{
			qCInfo(Telescopes) << "Alpaca: device not connected, connecting";
			QUrlQuery q;
			q.addQueryItem(QStringLiteral("Connected"), boolString(true));
			put(QStringLiteral("connected"), q, [this](const QJsonValue&) { readCapabilities(); });
		}
	});
}

void AlpacaDevice::readCapabilities()
{
	struct Pending { int count = 0; bool failed = false; };
	auto pending = QSharedPointer<Pending>::create();

	auto done = [this, pending]() {
		if (--pending->count > 0 || pending->failed)
			return;
		probeDeviceState();
	};
	auto required = [this, pending](const QString& member, std::function<void(const QJsonValue&)> apply) {
		++pending->count;
		get(member, [apply, pending, this](const QJsonValue& v) {
			apply(v);
			if (--pending->count == 0 && !pending->failed) probeDeviceState();
		}, [this, pending](const QString& msg) {
			if (!pending->failed) { pending->failed = true; reportError(msg); }
		});
	};
	// Optional capabilities: a driver that does not implement them gets the safe default.
	auto optional = [this, pending, done](const QString& member, std::function<void(const QJsonValue&)> apply) {
		++pending->count;
		get(member, [apply, done](const QJsonValue& v) { apply(v); done(); },
		    [done](const QString&) { done(); });
	};

	required(QStringLiteral("name"), [this](const QJsonValue& v) { mName = v.toString(); });
	required(QStringLiteral("canslewasync"), [this](const QJsonValue& v) { mCanSlewAsync = v.toBool(); });
	optional(QStringLiteral("equatorialsystem"), [this](const QJsonValue& v) {
		mEquatorialSystem = static_cast<EquatorialCoordinateType>(v.toInt(int(EquatorialCoordinateType::Topocentric)));
	});
	optional(QStringLiteral("doesrefraction"), [this](const QJsonValue& v) { mDoesRefraction = v.toBool(); });
	optional(QStringLiteral("cansync"), [this](const QJsonValue& v) { mCanSync = v.toBool(); });
	optional(QStringLiteral("cansettracking"), [this](const QJsonValue& v) { mCanSetTracking = v.toBool(); });
}

void AlpacaDevice::probeDeviceState()
{
	auto begin = [this]() {
		qCInfo(Telescopes).noquote() << QStringLiteral("Alpaca: connected to \"%1\" at %2:%3/%4 (EquatorialSystem=%5, DeviceState=%6)")
		                                  .arg(mName, mHost).arg(mPort).arg(mDeviceNumber)
		                                  .arg(int(mEquatorialSystem)).arg(mUseDeviceState ? "yes" : "no");
		mStarted = true;
		mConnecting = false;
		mNeedsReconnect = false;
		mReconnectTimer.stop();
		emit ready();
		poll();
		mPollTimer.start();
	};
	// Decide again on every connect: the server may have changed since the last one.
	mUseDeviceState = false;
	get(QStringLiteral("interfaceversion"), [this, begin](const QJsonValue& v) {
		if (v.toInt() < 4) { begin(); return; }
		get(QStringLiteral("devicestate"), [this, begin](const QJsonValue& state) {
			mUseDeviceState = state.isArray();
			begin();
		}, [begin](const QString&) { begin(); });
	}, [begin](const QString&) { begin(); });
}

void AlpacaDevice::poll()
{
	if (!mStarted || mPollInFlight)
		return;
	mPollInFlight = true;

	if (mUseDeviceState)
	{
		get(QStringLiteral("devicestate"), [this](const QJsonValue& v) {
			bool haveRa = false, haveDec = false;
			State s = mState;
			for (const QJsonValue& item : v.toArray())
			{
				const QJsonObject o = item.toObject();
				const QString name = o.value(QStringLiteral("Name")).toString().toLower();
				const QJsonValue value = o.value(QStringLiteral("Value"));
				if (name == QLatin1String("rightascension")) { s.ra = value.toDouble(); haveRa = true; }
				else if (name == QLatin1String("declination")) { s.dec = value.toDouble(); haveDec = true; }
				else if (name == QLatin1String("slewing")) s.slewing = value.toBool();
				else if (name == QLatin1String("tracking")) s.tracking = value.toBool();
				else if (name == QLatin1String("atpark")) s.atPark = value.toBool();
			}
			if (haveRa && haveDec)
			{
				mState = s;
				mHasState = true;
			}
			pollFinished(haveRa && haveDec);
		}, [this](const QString& msg) {
			qCDebug(Telescopes) << "Alpaca poll failed:" << msg;
			pollFinished(false);
		});
		return;
	}

	// Fallback for ITelescopeV3 and older: three reads, finished when all have answered.
	struct Pending { int count = 3; bool failed = false; State s; };
	auto pending = QSharedPointer<Pending>::create();
	pending->s = mState;
	auto finish = [this, pending]() {
		if (--pending->count > 0)
			return;
		if (!pending->failed)
		{
			mState = pending->s;
			mHasState = true;
		}
		pollFinished(!pending->failed);
	};
	auto fail = [pending, finish](const QString& msg) {
		qCDebug(Telescopes) << "Alpaca poll failed:" << msg;
		pending->failed = true;
		finish();
	};
	get(QStringLiteral("rightascension"), [pending, finish](const QJsonValue& v) { pending->s.ra = v.toDouble(); finish(); }, fail);
	get(QStringLiteral("declination"), [pending, finish](const QJsonValue& v) { pending->s.dec = v.toDouble(); finish(); }, fail);
	get(QStringLiteral("atpark"), [pending, finish](const QJsonValue& v) { pending->s.atPark = v.toBool(); finish(); },
	    [finish](const QString&) { finish(); }); // AtPark is optional
}

void AlpacaDevice::pollFinished(bool ok)
{
	mPollInFlight = false;
	if (!ok)
	{
		// After any outage the device may have been restarted and left disconnected,
		// so a later successful poll is not enough: the connect sequence must run again.
		mNeedsReconnect = true;
		setOnline(false);
		if (!mReconnectTimer.isActive())
			mReconnectTimer.start();
		return;
	}
	if (mNeedsReconnect)
	{
		// The device answers again. Some servers (e.g. ASCOM OmniSim) answer polls while
		// Connected=false, so reconnect now instead of trusting the poll.
		if (!mConnecting)
			connectSequence();
		return;
	}
	setOnline(true);
	emit stateUpdated();
}

void AlpacaDevice::failCommand(const QString& command, const QString& message)
{
	qCWarning(Telescopes) << "Alpaca" << mHost << mPort << mDeviceNumber << command << "failed:" << message;
	emit commandFailed(command, message);
}

void AlpacaDevice::slewToCoordinates(double ra, double dec)
{
	const QString cmd = QStringLiteral("Goto");
	if (!mStarted)
		return;
	if (!mCanSlewAsync)
	{
		failCommand(cmd, QStringLiteral("the device does not support SlewToCoordinatesAsync"));
		return;
	}
	// A newer GoTo or an Abort bumps the generation; the checks below then stop without slewing.
	const quint64 generation = ++mSlewGeneration;
	auto current = [this, generation]() { return generation == mSlewGeneration; };
	auto fail = [this, cmd, current](const QString& msg) { if (current()) failCommand(cmd, msg); };
	// Ask the device rather than trusting the last poll: parking may have just happened.
	get(QStringLiteral("atpark"), [this, ra, dec, cmd, fail, current, generation](const QJsonValue& parked) {
		if (!current())
			return;
		if (parked.toBool())
		{
			emit slewRefusedParked();
			return;
		}
		get(QStringLiteral("tracking"), [this, ra, dec, cmd, fail, current, generation](const QJsonValue& tracking) {
			if (!current())
				return;
			if (tracking.toBool())
				doSlew(ra, dec, generation);
			else if (mCanSetTracking)
			{
				// Alpaca requires tracking for coordinate slews (InvalidOperation otherwise)
				QUrlQuery q;
				q.addQueryItem(QStringLiteral("Tracking"), boolString(true));
				put(QStringLiteral("tracking"), q, [this, ra, dec, current, generation](const QJsonValue&) {
					if (current())
						doSlew(ra, dec, generation);
				}, fail);
			}
			else
				failCommand(cmd, QStringLiteral("tracking is off and the device cannot enable it"));
		}, fail);
	}, fail);
}

void AlpacaDevice::doSlew(double ra, double dec, quint64 generation)
{
	QUrlQuery q;
	q.addQueryItem(QStringLiteral("RightAscension"), QString::number(ra, 'f', 8));
	q.addQueryItem(QStringLiteral("Declination"), QString::number(dec, 'f', 8));
	qCInfo(Telescopes) << "Alpaca: sending SlewToCoordinatesAsync RA" << ra << "h Dec" << dec << "deg";
	++mSlewsInFlight;
	auto answered = [this]() {
		// An Abort sent while this slew was in flight may have reached the device first.
		if (--mSlewsInFlight == 0 && mAbortAfterSlew)
		{
			mAbortAfterSlew = false;
			qCInfo(Telescopes) << "Alpaca: repeating AbortSlew after the pending slew";
			sendAbort();
		}
	};
	put(QStringLiteral("slewtocoordinatesasync"), q, [answered](const QJsonValue&) { answered(); },
	    [this, answered, generation](const QString& msg) {
		    if (generation == mSlewGeneration)
			    failCommand(QStringLiteral("Goto"), msg);
		    answered();
	    });
}

void AlpacaDevice::syncToCoordinates(double ra, double dec)
{
	const QString cmd = QStringLiteral("Sync");
	if (!mStarted)
		return;
	if (!mCanSync)
	{
		failCommand(cmd, QStringLiteral("the device does not support SyncToCoordinates"));
		return;
	}
	QUrlQuery q;
	q.addQueryItem(QStringLiteral("RightAscension"), QString::number(ra, 'f', 8));
	q.addQueryItem(QStringLiteral("Declination"), QString::number(dec, 'f', 8));
	qCInfo(Telescopes) << "Alpaca: sending SyncToCoordinates RA" << ra << "h Dec" << dec << "deg";
	put(QStringLiteral("synctocoordinates"), q, [](const QJsonValue&) { qCInfo(Telescopes) << "Alpaca: sync accepted"; },
	    [this, cmd](const QString& msg) { failCommand(cmd, msg); });
}

void AlpacaDevice::abortSlew()
{
	if (!mStarted)
		return;
	++mSlewGeneration; // a GoTo still in its AtPark/Tracking checks stops there
	if (mSlewsInFlight > 0)
		mAbortAfterSlew = true;
	qCInfo(Telescopes) << "Alpaca: sending AbortSlew";
	sendAbort();
}

void AlpacaDevice::sendAbort()
{
	put(QStringLiteral("abortslew"), QUrlQuery(), [](const QJsonValue&) {},
	    [this](const QString& msg) { failCommand(QStringLiteral("Abort"), msg); });
}

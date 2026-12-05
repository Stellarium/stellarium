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

#ifndef ALPACADEVICE_HPP
#define ALPACADEVICE_HPP

#include <QObject>
#include <QJsonValue>
#include <QString>
#include <QTimer>
#include <QUrlQuery>
#include <functional>

class QNetworkAccessManager;
class QNetworkReply;

//! Asynchronous client for one ASCOM Alpaca ITelescope device.
//!
//! All network I/O is non-blocking: nothing here is ever called from the
//! render loop. A timer polls the device; a new poll is not sent while the
//! previous one is still in flight, so a slow Wi-Fi link or a busy
//! Raspberry Pi cannot pile up requests.
//!
//! ITelescopeV4 devices are polled with a single DeviceState request;
//! older devices fall back to reading RightAscension, Declination and AtPark.
//!
//! The device's Connected state is shared by every Alpaca client (N.I.N.A.,
//! PHD2, ...). This class connects the device if needed but never sets
//! Connected=false, so closing Stellarium does not disconnect other software.
class AlpacaDevice : public QObject
{
	Q_OBJECT

public:
	//! Alpaca EquatorialSystem values.
	enum class EquatorialCoordinateType
	{
		Other = 0,
		Topocentric = 1, //!< JNow
		J2000 = 2,
		J2050 = 3,
		B1950 = 4
	};
	Q_ENUM(EquatorialCoordinateType)

	struct State
	{
		double ra = 0.;   //!< hours, in the device's coordinate system
		double dec = 0.;  //!< degrees
		bool slewing = false;
		bool tracking = false;
		bool atPark = false;
	};

	AlpacaDevice(const QString& host, int port, int deviceNumber, QObject* parent = nullptr);
	~AlpacaDevice() override;

	//! Start: connect the device if necessary, read its capabilities, then
	//! begin polling. Emits ready() or errorOccurred().
	void start(int pollIntervalMs = 1000);

	//! Like the RTS2 client: when polling fails (device dropped, hub restarted or
	//! unreachable), retry the connect sequence at this interval until it is back.
	static constexpr int DEFAULT_RECONNECT_INTERVAL_MS = 15000;
	void setReconnectInterval(int ms) { mReconnectTimer.setInterval(ms); }
	//! How long a request may go unanswered before it fails (default 5 s).
	void setRequestTimeout(int ms) { mRequestTimeoutMs = ms; }

	//! True once start() succeeded and the last poll got an answer.
	bool isOnline() const { return mOnline; }
	bool hasState() const { return mHasState; }
	State state() const { return mState; }

	QString name() const { return mName; }
	EquatorialCoordinateType equatorialSystem() const { return mEquatorialSystem; }
	bool doesRefraction() const { return mDoesRefraction; }
	bool canSync() const { return mCanSync; }
	bool usesDeviceState() const { return mUseDeviceState; }

	//! Slew to coordinates in the device's coordinate system (hours, degrees).
	//! Refuses if parked; enables tracking first if needed.
	void slewToCoordinates(double ra, double dec);
	void syncToCoordinates(double ra, double dec);
	void abortSlew();

	QString host() const { return mHost; }
	int port() const { return mPort; }
	int deviceNumber() const { return mDeviceNumber; }

signals:
	void ready();
	void stateUpdated();
	void onlineChanged(bool online);
	void errorOccurred(const QString& message);
	//! Emitted when a goto is refused because the mount is parked.
	void slewRefusedParked();
	//! A user command ("Goto", "Sync", "Abort") was refused or failed. Not emitted for polling.
	void commandFailed(const QString& command, const QString& message);

private:
	using Callback = std::function<void(const QJsonValue& value)>;
	using ErrorCallback = std::function<void(const QString& message)>;

	void get(const QString& member, Callback onSuccess, ErrorCallback onError = nullptr);
	void put(const QString& member, const QUrlQuery& params, Callback onSuccess, ErrorCallback onError = nullptr);
	void handleReply(QNetworkReply* reply, const QString& member, Callback onSuccess, ErrorCallback onError);
	QUrl memberUrl(const QString& member) const;
	void addClientParams(QUrlQuery& query);

	void connectSequence();
	void readCapabilities();
	void probeDeviceState();
	void poll();
	void pollFinished(bool ok);
	void setOnline(bool online);
	void reportError(const QString& message);
	void doSlew(double ra, double dec, quint64 generation);
	void sendAbort();
	void failCommand(const QString& command, const QString& message);

	QNetworkAccessManager* mNam;
	QTimer mPollTimer;
	QTimer mReconnectTimer;
	QString mHost;
	int mPort;
	int mDeviceNumber;
	quint32 mClientId;
	quint32 mTransactionId = 0;

	bool mStarted = false;
	bool mOnline = false;
	bool mHasState = false;
	bool mPollInFlight = false;
	bool mConnecting = false;     //!< connect sequence in progress
	bool mNeedsReconnect = false; //!< a poll failed since the last successful connect sequence
	bool mUseDeviceState = false;
	int mRequestTimeoutMs = 5000;
	quint64 mSlewGeneration = 0; //!< bumped by every GoTo and Abort; stale GoTo callbacks compare and stop
	int mSlewsInFlight = 0;      //!< slew PUTs sent but not answered yet
	bool mAbortAfterSlew = false; //!< repeat Abort once the in-flight slews are answered
	State mState;

	QString mName;
	EquatorialCoordinateType mEquatorialSystem = EquatorialCoordinateType::Topocentric;
	bool mDoesRefraction = false;
	bool mCanSlewAsync = false;
	bool mCanSync = false;
	bool mCanSetTracking = false;
};

#endif // ALPACADEVICE_HPP

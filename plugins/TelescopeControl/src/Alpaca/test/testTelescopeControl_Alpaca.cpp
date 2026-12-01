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

#include <QSignalSpy>
#include <QtTest>

#include "AlpacaDevice.hpp"
#include "FakeAlpacaServer.hpp"
#include "TelescopeClientAlpaca.hpp"
#include "StelUtils.hpp"

//! Upper bound for waiting on a connect, poll or command; QTRY/wait return as soon as it happens.
//! Generous because CI runners can be slow (Haiku took over 3 s for a first connect).
constexpr int WAIT_MS = 10000;

class TestTelescopeControl_Alpaca : public QObject
{
	Q_OBJECT

private:
	static AlpacaDevice* makeDevice(FakeAlpacaServer& server, QObject* parent = nullptr)
	{
		return new AlpacaDevice(QStringLiteral("127.0.0.1"), server.serverPort(), 0, parent);
	}

private slots:
	void startReadsCapabilitiesAndPollsDeviceState()
	{
		FakeAlpacaServer server;
		QScopedPointer<AlpacaDevice> dev(makeDevice(server));
		QSignalSpy ready(dev.data(), &AlpacaDevice::ready);
		QSignalSpy updated(dev.data(), &AlpacaDevice::stateUpdated);
		dev->start(50);
		QVERIFY(updated.wait(WAIT_MS));
		QCOMPARE(ready.count(), 1);
		QCOMPARE(dev->name(), QStringLiteral("Fake AM5"));
		QCOMPARE(dev->equatorialSystem(), AlpacaDevice::EquatorialCoordinateType::Topocentric);
		QVERIFY(dev->usesDeviceState());
		QVERIFY(dev->canSync());
		QVERIFY(dev->isOnline());
		QVERIFY(dev->hasState());
		QCOMPARE(dev->state().ra, 5.5);
		QCOMPARE(dev->state().dec, -5.25);
	}

	void doesNotSpamConnectedAndNeverDisconnects()
	{
		FakeAlpacaServer server;
		{
			QScopedPointer<AlpacaDevice> dev(makeDevice(server));
			QSignalSpy updated(dev.data(), &AlpacaDevice::stateUpdated);
			dev->start(20);
			QTRY_VERIFY_WITH_TIMEOUT(updated.count() >= 5, 5000);
		} // destroyed here
		QCoreApplication::processEvents();
		QCOMPARE(server.count("GET", "connected"), 1);
		QCOMPARE(server.count("PUT", "connected"), 0);
		QVERIFY(server.count("GET", "devicestate") >= 5);
		QCOMPARE(server.count("GET", "rightascension"), 0);
		QVERIFY(server.props.value("connected").toBool());
	}

	void connectsDisconnectedDeviceOnce()
	{
		FakeAlpacaServer server;
		server.props["connected"] = false;
		QScopedPointer<AlpacaDevice> dev(makeDevice(server));
		QSignalSpy ready(dev.data(), &AlpacaDevice::ready);
		dev->start(50);
		QVERIFY(ready.wait(WAIT_MS));
		QCOMPARE(server.count("PUT", "connected"), 1);
		QVERIFY(server.props.value("connected").toBool());
	}

	void fallsBackToPropertiesWithoutDeviceState()
	{
		FakeAlpacaServer server;
		server.props["interfaceversion"] = 3;
		QScopedPointer<AlpacaDevice> dev(makeDevice(server));
		QSignalSpy updated(dev.data(), &AlpacaDevice::stateUpdated);
		dev->start(50);
		QVERIFY(updated.wait(WAIT_MS));
		QVERIFY(!dev->usesDeviceState());
		QCOMPARE(server.count("GET", "devicestate"), 0);
		QVERIFY(server.count("GET", "rightascension") >= 1);
		QCOMPARE(dev->state().ra, 5.5);
	}

	void neverOverlapsPollsOnASlowLink()
	{
		FakeAlpacaServer server;
		QScopedPointer<AlpacaDevice> dev(makeDevice(server));
		QSignalSpy ready(dev.data(), &AlpacaDevice::ready);
		dev->start(10); // poll every 10 ms ...
		QVERIFY(ready.wait(WAIT_MS));
		server.responseDelayMs = 300; // ... but each answer takes 300 ms
		const int before = server.count("GET", "devicestate");
		QTest::qWait(1000);
		// at most one request in flight at a time: ~4 polls, not ~100
		QVERIFY2(server.count("GET", "devicestate") - before <= 5,
		         qPrintable(QString::number(server.count("GET", "devicestate") - before)));
	}

	void slewEnablesTrackingThenSlews()
	{
		FakeAlpacaServer server;
		QScopedPointer<AlpacaDevice> dev(makeDevice(server));
		QSignalSpy ready(dev.data(), &AlpacaDevice::ready);
		dev->start(100);
		QVERIFY(ready.wait(WAIT_MS));
		dev->slewToCoordinates(10.684, 41.269);
		QTRY_COMPARE_WITH_TIMEOUT(server.slews.size(), 1, WAIT_MS);
		QVERIFY(qAbs(server.slews.first().first - 10.684) < 1e-6);
		QVERIFY(qAbs(server.slews.first().second - 41.269) < 1e-6);
		QVERIFY(server.props.value("tracking").toBool());
		QCOMPARE(server.count("PUT", "tracking"), 1);
	}

	void parkedMountRefusesSlew()
	{
		FakeAlpacaServer server;
		server.props["atpark"] = true;
		QScopedPointer<AlpacaDevice> dev(makeDevice(server));
		QSignalSpy ready(dev.data(), &AlpacaDevice::ready);
		QSignalSpy refused(dev.data(), &AlpacaDevice::slewRefusedParked);
		dev->start(100);
		QVERIFY(ready.wait(WAIT_MS));
		dev->slewToCoordinates(1.0, 1.0);
		QVERIFY(refused.wait(WAIT_MS));
		QVERIFY(server.slews.isEmpty());
		QCOMPARE(server.count("PUT", "tracking"), 0);
	}

	void syncAndAbort()
	{
		FakeAlpacaServer server;
		QScopedPointer<AlpacaDevice> dev(makeDevice(server));
		QSignalSpy ready(dev.data(), &AlpacaDevice::ready);
		dev->start(100);
		QVERIFY(ready.wait(WAIT_MS));
		dev->syncToCoordinates(3.0, 30.0);
		dev->abortSlew();
		QTRY_COMPARE_WITH_TIMEOUT(server.syncs.size(), 1, WAIT_MS);
		QTRY_COMPARE_WITH_TIMEOUT(server.aborts, 1, WAIT_MS);
	}

	void abortCancelsAGotoStillInItsChecks()
	{
		// GoTo checks AtPark and Tracking before slewing; an Abort during those checks must win.
		FakeAlpacaServer server;
		QScopedPointer<AlpacaDevice> dev(makeDevice(server));
		QSignalSpy ready(dev.data(), &AlpacaDevice::ready);
		QSignalSpy commandFailed(dev.data(), &AlpacaDevice::commandFailed);
		dev->start(100);
		QVERIFY(ready.wait(WAIT_MS));
		server.responseDelayMs = 200;
		dev->slewToCoordinates(10.684, 41.269);
		QTRY_VERIFY_WITH_TIMEOUT(server.count("GET", "atpark") >= 1, WAIT_MS);
		dev->abortSlew();
		QTRY_COMPARE_WITH_TIMEOUT(server.aborts, 1, WAIT_MS);
		QTest::qWait(1500); // the old checks have long finished by now
		QVERIFY(server.slews.isEmpty());
		QCOMPARE(server.count("PUT", "tracking"), 0);
		QCOMPARE(commandFailed.count(), 0);
	}

	void abortIsRepeatedAfterASlewAlreadySent()
	{
		// The slew PUT and the Abort PUT can travel on different connections, so the Abort might
		// arrive first. The client repeats the Abort once the slew has been answered.
		FakeAlpacaServer server;
		server.props["tracking"] = true;
		QScopedPointer<AlpacaDevice> dev(makeDevice(server));
		QSignalSpy ready(dev.data(), &AlpacaDevice::ready);
		dev->start(100);
		QVERIFY(ready.wait(WAIT_MS));
		server.responseDelayMs = 300;
		dev->slewToCoordinates(10.684, 41.269);
		QTRY_COMPARE_WITH_TIMEOUT(server.slews.size(), 1, WAIT_MS); // received, reply still pending
		dev->abortSlew();
		QTRY_COMPARE_WITH_TIMEOUT(server.aborts, 2, WAIT_MS);
		QString lastPut;
		for (const auto& r : server.requests)
			if (r.method == QLatin1String("PUT"))
				lastPut = r.member;
		QCOMPARE(lastPut, QStringLiteral("abortslew"));
	}

	void reportsCommandErrorsFromTheMount()
	{
		// Real AM5: "SMMC failed with mount error e9 (sync coordinates are on opposite sides of meridian)"
		FakeAlpacaServer server;
		server.failMember = QStringLiteral("synctocoordinates");
		QScopedPointer<AlpacaDevice> dev(makeDevice(server));
		QSignalSpy ready(dev.data(), &AlpacaDevice::ready);
		QSignalSpy commandFailed(dev.data(), &AlpacaDevice::commandFailed);
		dev->start(100);
		QVERIFY(ready.wait(WAIT_MS));
		dev->syncToCoordinates(3.0, 30.0);
		QVERIFY(commandFailed.wait(WAIT_MS));
		QCOMPARE(commandFailed.first().at(0).toString(), QStringLiteral("Sync"));
		QVERIFY(commandFailed.first().at(1).toString().contains(QStringLiteral("opposite sides of meridian")));
	}

	void pollFailuresAreNotReportedAsCommandErrors()
	{
		auto* server = new FakeAlpacaServer;
		QScopedPointer<AlpacaDevice> dev(makeDevice(*server));
		QSignalSpy updated(dev.data(), &AlpacaDevice::stateUpdated);
		QSignalSpy commandFailed(dev.data(), &AlpacaDevice::commandFailed);
		dev->start(50);
		QVERIFY(updated.wait(WAIT_MS));
		delete server;
		QTRY_VERIFY_WITH_TIMEOUT(!dev->isOnline(), 8000);
		QCOMPARE(commandFailed.count(), 0); // no pop-up storm when the link drops
	}

	void reconnectsAfterHubRestart()
	{
		// Seen in the field: after `systemctl restart alpacabridge` the mount comes back Connected=false.
		FakeAlpacaServer server;
		QScopedPointer<AlpacaDevice> dev(makeDevice(server));
		dev->setReconnectInterval(200);
		QSignalSpy updated(dev.data(), &AlpacaDevice::stateUpdated);
		dev->start(50);
		QVERIFY(updated.wait(WAIT_MS));
		QCOMPARE(server.count("PUT", "connected"), 0);

		server.props["connected"] = false; // hub restarted
		QTRY_VERIFY_WITH_TIMEOUT(!dev->isOnline(), WAIT_MS);
		QTRY_VERIFY_WITH_TIMEOUT(dev->isOnline(), WAIT_MS); // reconnected by itself
		QCOMPARE(server.count("PUT", "connected"), 1);
		QVERIFY(server.props.value("connected").toBool());
		updated.clear();
		QVERIFY(updated.wait(WAIT_MS)); // polling resumed
	}

	void keepsRetryingWhileHubIsUnreachable()
	{
		FakeAlpacaServer server;
		QScopedPointer<AlpacaDevice> dev(makeDevice(server));
		dev->setReconnectInterval(150);
		QSignalSpy updated(dev.data(), &AlpacaDevice::stateUpdated);
		QSignalSpy commandFailed(dev.data(), &AlpacaDevice::commandFailed);
		dev->start(50);
		QVERIFY(updated.wait(WAIT_MS));
		const int connectedChecksBefore = server.count("GET", "connected");

		server.unreachable = true;
		QTRY_VERIFY_WITH_TIMEOUT(!dev->isOnline(), WAIT_MS);
		QTest::qWait(700);
		// several reconnect attempts, each starting with a Connected check
		QVERIFY(server.count("GET", "connected") - connectedChecksBefore >= 2);

		server.unreachable = false;
		QTRY_VERIFY_WITH_TIMEOUT(dev->isOnline(), WAIT_MS);
		QCOMPARE(commandFailed.count(), 0); // retries never pop up dialogs
	}

	void retriesWhenHubIsUnreachableAtStartup()
	{
		// Stellarium started before the hub (or before the network is up): the first connect fails.
		FakeAlpacaServer server;
		server.unreachable = true;
		QScopedPointer<AlpacaDevice> dev(makeDevice(server));
		dev->setReconnectInterval(150);
		QSignalSpy commandFailed(dev.data(), &AlpacaDevice::commandFailed);
		dev->start(50);
		QTRY_VERIFY_WITH_TIMEOUT(server.count("GET", "connected") >= 3, WAIT_MS);
		QVERIFY(!dev->isOnline());

		server.unreachable = false;
		QTRY_VERIFY_WITH_TIMEOUT(dev->isOnline(), WAIT_MS);
		QCOMPARE(commandFailed.count(), 0);
	}

	void reprobesDeviceStateOnReconnect()
	{
		// The server comes back from an outage as an older interface without DeviceState
		// (e.g. a driver downgrade): the client must fall back to the individual properties.
		FakeAlpacaServer server;
		QScopedPointer<AlpacaDevice> dev(makeDevice(server));
		dev->setReconnectInterval(150);
		QSignalSpy updated(dev.data(), &AlpacaDevice::stateUpdated);
		dev->start(50);
		QVERIFY(updated.wait(WAIT_MS));
		QVERIFY(server.count("GET", "devicestate") >= 1);

		server.unreachable = true;
		QTRY_VERIFY_WITH_TIMEOUT(!dev->isOnline(), WAIT_MS);
		server.props["interfaceversion"] = 3;
		server.deviceState = false;
		server.props["rightascension"] = 7.25;
		server.unreachable = false;
		QTRY_VERIFY_WITH_TIMEOUT(dev->isOnline(), WAIT_MS);
		QTRY_COMPARE_WITH_TIMEOUT(dev->state().ra, 7.25, WAIT_MS);
	}

	void reconnectsWhenServerAnswersWhileDisconnected()
	{
		// Seen with ASCOM OmniSim: after a restart it answers DeviceState and RightAscension
		// with Connected=false. The first successful poll must not be trusted after an outage.
		FakeAlpacaServer server;
		server.answersWhileDisconnected = true;
		QScopedPointer<AlpacaDevice> dev(makeDevice(server));
		dev->setReconnectInterval(60000); // must not depend on the retry timer
		QSignalSpy updated(dev.data(), &AlpacaDevice::stateUpdated);
		dev->start(50);
		QVERIFY(updated.wait(WAIT_MS));

		server.unreachable = true; // server goes down ...
		QTRY_VERIFY_WITH_TIMEOUT(!dev->isOnline(), WAIT_MS);
		server.props["connected"] = false; // ... and comes back fresh
		server.unreachable = false;
		QTRY_COMPARE_WITH_TIMEOUT(server.count("PUT", "connected"), 1, WAIT_MS);
		QVERIFY(server.props.value("connected").toBool());
		QTRY_VERIFY_WITH_TIMEOUT(dev->isOnline(), WAIT_MS);
	}

	void doesNotRetryWhileHealthy()
	{
		FakeAlpacaServer server;
		QScopedPointer<AlpacaDevice> dev(makeDevice(server));
		dev->setReconnectInterval(50);
		QSignalSpy updated(dev.data(), &AlpacaDevice::stateUpdated);
		dev->start(30);
		QTRY_VERIFY_WITH_TIMEOUT(updated.count() >= 10, 5000);
		QCOMPARE(server.count("GET", "connected"), 1); // only the startup check
	}

	void goesOfflineWhenServerDisappears()
	{
		auto* server = new FakeAlpacaServer;
		QScopedPointer<AlpacaDevice> dev(makeDevice(*server));
		QSignalSpy updated(dev.data(), &AlpacaDevice::stateUpdated);
		QSignalSpy online(dev.data(), &AlpacaDevice::onlineChanged);
		dev->start(50);
		QVERIFY(updated.wait(WAIT_MS));
		QVERIFY(dev->isOnline());
		server->close();
		delete server;
		QTRY_VERIFY_WITH_TIMEOUT(!dev->isOnline(), 8000);
		QVERIFY(dev->hasState()); // last known position is kept
		QCOMPARE(online.last().first().toBool(), false);
	}

	void goesOfflineWhenServerStopsAnswering()
	{
		// The hub accepts the connection but never replies: the 5 s request timeout must end the poll.
		FakeAlpacaServer server;
		QScopedPointer<AlpacaDevice> dev(makeDevice(server));
		QSignalSpy updated(dev.data(), &AlpacaDevice::stateUpdated);
		dev->start(50);
		QVERIFY(updated.wait(WAIT_MS));
		QVERIFY(dev->isOnline());
		server.responseDelayMs = 60000;
		QTRY_VERIFY_WITH_TIMEOUT(!dev->isOnline(), 8000);
		QVERIFY(dev->hasState());
	}

	void markerShowsThePolledPosition()
	{
		// After a (re)connect the marker must appear where the mount points, not slew in from RA/Dec 0/0.
		FakeAlpacaServer server;
		TelescopeClientAlpaca client(QStringLiteral("t"),
		                             QStringLiteral("127.0.0.1:%1:0:false").arg(server.serverPort())); // J2000
		QTRY_VERIFY_WITH_TIMEOUT(client.hasKnownPosition(), WAIT_MS);
		auto expected = [](double raHours, double decDeg) {
			Vec3d v;
			StelUtils::spheToRect(raHours * M_PI / 12.0, decDeg * M_PI / 180.0, v);
			return v;
		};
		QVERIFY((client.getJ2000EquatorialPos(nullptr) - expected(5.5, -5.25)).norm() < 1e-12);

		server.props["rightascension"] = 6.0;
		server.props["declination"] = 10.0;
		QTRY_VERIFY_WITH_TIMEOUT((client.getJ2000EquatorialPos(nullptr) - expected(6.0, 10.0)).norm() < 1e-12, WAIT_MS);
	}

	void syncAndAbortAvailableBeforeCapabilitiesArrive()
	{
		// The Slew dialog asks once, right when the client is created, and never again.
		// Nothing listens on this port, so no capabilities will ever arrive.
		TelescopeClientAlpaca client(QStringLiteral("t"), QStringLiteral("127.0.0.1:1:0:true"));
		QVERIFY(client.isTelescopeSyncSupported());
		QVERIFY(client.isAbortSlewSupported());
	}

	void parsesParams()
	{
		QString host; int port = 0, device = -1; bool useDevice = false;
		QVERIFY(TelescopeClientAlpaca::parseParams("192.168.20.111:6800:0:true", host, port, device, useDevice));
		QCOMPARE(host, QStringLiteral("192.168.20.111"));
		QCOMPARE(port, 6800); QCOMPARE(device, 0); QVERIFY(useDevice);
		QVERIFY(TelescopeClientAlpaca::parseParams("observatory.local:11111:2:false", host, port, device, useDevice));
		QCOMPARE(host, QStringLiteral("observatory.local")); QCOMPARE(device, 2); QVERIFY(!useDevice);
		QVERIFY(TelescopeClientAlpaca::parseParams("[fe80::1]:11111:0:true", host, port, device, useDevice));
		QCOMPARE(host, QStringLiteral("fe80::1"));
		QVERIFY(!TelescopeClientAlpaca::parseParams("host:notaport:0:true", host, port, device, useDevice));
		QVERIFY(!TelescopeClientAlpaca::parseParams("host:6800:0", host, port, device, useDevice));
		QVERIFY(!TelescopeClientAlpaca::parseParams("host:99999:0:true", host, port, device, useDevice));
	}

	void acceptsAnyClientPort()
	{
		// Alpaca connects out, so ports below 1024 (e.g. 80 on embedded devices) are fine.
		QVERIFY(TelescopeClientAlpaca::isValidPort(80));
		QVERIFY(TelescopeClientAlpaca::isValidPort(1));
		QVERIFY(TelescopeClientAlpaca::isValidPort(65535));
		QVERIFY(!TelescopeClientAlpaca::isValidPort(0));
		QVERIFY(!TelescopeClientAlpaca::isValidPort(65536));
		QString host; int port = 0, device = -1; bool useDevice = false;
		QVERIFY(TelescopeClientAlpaca::parseParams("alpaca.local:80:0:true", host, port, device, useDevice));
		QCOMPARE(port, 80);
	}

	void choosesCoordinateSystem()
	{
		using T = AlpacaDevice::EquatorialCoordinateType;
		using F = TelescopeClientAlpaca::Frame;
		const auto j2000 = TelescopeControl::EquinoxJ2000, jnow = TelescopeControl::EquinoxJNow;
		QCOMPARE(TelescopeClientAlpaca::deviceFrame(T::Topocentric, true, j2000), F::JNow);
		QCOMPARE(TelescopeClientAlpaca::deviceFrame(T::Other, true, j2000), F::JNow);
		QCOMPARE(TelescopeClientAlpaca::deviceFrame(T::J2000, true, jnow), F::J2000);
		QCOMPARE(TelescopeClientAlpaca::deviceFrame(T::B1950, true, jnow), F::B1950);
		QCOMPARE(TelescopeClientAlpaca::deviceFrame(T::J2050, true, jnow), F::J2050);
		// a manual choice in the dialog wins over what the device reports
		QCOMPARE(TelescopeClientAlpaca::deviceFrame(T::J2000, false, jnow), F::JNow);
		QCOMPARE(TelescopeClientAlpaca::deviceFrame(T::B1950, false, j2000), F::J2000);
	}

	void precessesToFixedEpochs()
	{
		// J2000 (0h, 0deg) precesses by about 3.075 s/yr in RA and 20.04"/yr in Dec over 50 years:
		// B1950 ~ (23h57m26s, -0deg16'42"), J2050 ~ (0h02m34s, +0deg16'42").
		const Vec3d origin(1.0, 0.0, 0.0);
		auto raSeconds = [](const Vec3d& v) {
			double ra = std::atan2(v[1], v[0]);
			if (ra < -M_PI / 2) ra += 2 * M_PI; // keep values just below 24h negative
			return ra * 12.0 / M_PI * 3600.0;
		};
		auto decArcmin = [](const Vec3d& v) { return std::asin(v[2]) * 180.0 / M_PI * 60.0; };

		using F = TelescopeClientAlpaca::Frame;
		const Vec3d b1950 = TelescopeClientAlpaca::j2000ToFixedEpoch(origin, F::B1950);
		QVERIFY2(raSeconds(b1950) > -156 && raSeconds(b1950) < -151, qPrintable(QString::number(raSeconds(b1950))));
		QVERIFY2(decArcmin(b1950) > -17.0 && decArcmin(b1950) < -16.4, qPrintable(QString::number(decArcmin(b1950))));
		const Vec3d j2050 = TelescopeClientAlpaca::j2000ToFixedEpoch(origin, F::J2050);
		QVERIFY2(raSeconds(j2050) > 151 && raSeconds(j2050) < 156, qPrintable(QString::number(raSeconds(j2050))));
		QVERIFY2(decArcmin(j2050) > 16.4 && decArcmin(j2050) < 17.0, qPrintable(QString::number(decArcmin(j2050))));

		// and back
		const Vec3d vega(0.1238, -0.7698, 0.6261);
		for (F f : {F::B1950, F::J2050})
		{
			const Vec3d back = TelescopeClientAlpaca::fixedEpochToJ2000(TelescopeClientAlpaca::j2000ToFixedEpoch(vega, f), f);
			QVERIFY((back - vega).norm() < 1e-12);
		}
	}
};

QTEST_GUILESS_MAIN(TestTelescopeControl_Alpaca)
#include "testTelescopeControl_Alpaca.moc"

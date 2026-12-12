/*
 * Stellarium
 * Copyright (C) 2026 aelde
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

#include "tests/testSimbadSearcher.hpp"
#include "SimbadSearcher.hpp"
#include "StelTranslator.hpp"
#include "StelUtils.hpp"

#include <QNetworkProxy>
#include <QScopedPointer>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>

QTEST_GUILESS_MAIN(TestSimbadSearcher)

namespace
{
// SIMBAD answers with Unix line ends, whatever the line ends of this file are in a checkout
QByteArray unixLineEnds(const char* text)
{
	return QByteArray(text).replace("\r", "");
}

// Answers of simbad.cfa.harvard.edu to the queries SimbadSearcher sends
const QByteArray foundAnswer = unixLineEnds(R"SIMBAD(::script::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::

format object "%COO(d;A D)\n%OTYPE(V)\n%IDLIST(HIP)\n%IDLIST(Gaia DR3)\n%IDLIST(1)"
set epoch J2000
set limit 4
query id alf CMa

::console:::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::

C.D.S.  -  SIMBAD4 rel 1.8  -  2026.12.11CET15:08:33
total execution time: 0.05 secs
simbatch done

::data::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::

101.28715533 -16.71611586
Spectroscopic Binary
HIP 32349

* alf CMa

)SIMBAD");

const QByteArray unknownIdentifierAnswer = unixLineEnds(R"SIMBAD(::script::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::

format object "%COO(d;A D)\n%OTYPE(V)\n%IDLIST(HIP)\n%IDLIST(Gaia DR3)\n%IDLIST(1)"
set epoch J2000
set limit 4
query id zzqqxx notanobject

::console:::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::

C.D.S.  -  SIMBAD4 rel 1.8  -  2026.12.11CET15:08:34
total execution time: 0.002 secs
simbatch done

::error:::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::

[4] 'zzqqxx notanobject': No known catalog could be found

)SIMBAD");

const QByteArray noObjectAtCoordinatesAnswer = unixLineEnds(R"SIMBAD(::script::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::

format object "At coords (J2000.0) %-20COO(s:;A D):\nObject: %IDLIST(1) (%OTYPE(V))\nDistance from query: %5.2DIST arcsec\n\n\n"
set epoch J2000
set limit 3
query coo 10h00m00s +45d00m00s radius=1s

::console:::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::

C.D.S.  -  SIMBAD4 rel 1.8  -  2026.12.11CET15:08:48
total execution time: 0.001 secs
simbatch done

::error:::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::

[4] '10h00m00s +45d00m00s':
No astronomical object found :

)SIMBAD");

// What a mirror which is down may serve instead
const QByteArray unavailablePage = "<!doctype html><html><head><title>Page unavailable</title></head>"
                                   "<body><h1>This page is currently unavailable.</h1></body></html>";

QByteArray httpResponse(const QByteArray& status, const QByteArray& contentType, const QByteArray& body)
{
	return "HTTP/1.1 " + status + "\r\n"
	       "Content-Type: " + contentType + "\r\n"
	       "Content-Length: " + QByteArray::number(body.size()) + "\r\n"
	       "Connection: close\r\n"
	       "\r\n" + body;
}

//! Serves @p response to every request, or never answers if it is empty.
class FakeSimbadServer : public QObject
{
public:
	explicit FakeSimbadServer(const QByteArray& response)
		: response(response)
	{
		connect(&server, &QTcpServer::newConnection, this, &FakeSimbadServer::accept);
		if (!server.listen(QHostAddress::LocalHost))
			qFatal("Cannot listen on localhost: %s", qPrintable(server.errorString()));
	}

	QString url() const { return QString("http://127.0.0.1:%1/").arg(server.serverPort()); }

	//! What the clients sent
	QByteArray requests;

private:
	void accept()
	{
		while (QTcpSocket* socket = server.nextPendingConnection())
		{
			connect(socket, &QTcpSocket::readyRead, this, [this, socket]
			{
				requests += socket->readAll();
				if (response.isEmpty() || !requests.endsWith("\r\n\r\n"))
					return;
				socket->write(response);
				socket->disconnectFromHost();
			});
		}
	}

	QTcpServer server;
	const QByteArray response;
};

//! Wait for the end of the lookup, which must be reported once.
//! @return what went wrong, or an empty string.
QString waitForEnd(SimbadLookupReply* reply)
{
	QSignalSpy spy(reply, &SimbadLookupReply::statusChanged);
	if (!spy.wait(5000))
		return QString("The end of the lookup is not reported. Status: %1").arg(reply->getCurrentStatusString());
	// e.g. the timeout coming after the answer
	QTest::qWait(500);
	if (spy.count() != 1)
		return QString("The end of the lookup is reported %1 times").arg(spy.count());
	return QString();
}
}

#define WAIT_FOR_END(reply) \
	do { \
		const QString failure = waitForEnd(reply); \
		QVERIFY2(failure.isEmpty(), qPrintable(failure)); \
	} while (false)

void TestSimbadSearcher::initTestCase()
{
	// For q_(): the messages are not translated here.
	if (!StelTranslator::globalTranslator)
		StelTranslator::globalTranslator = new StelTranslator("stellarium", "en");
	// The fake server is on this machine.
	QNetworkProxy::setApplicationProxy(QNetworkProxy(QNetworkProxy::NoProxy));
}

void TestSimbadSearcher::foundObjectIsParsed()
{
	FakeSimbadServer server(httpResponse("200 OK", "text/plain", foundAnswer));
	SimbadSearcher searcher;
	QScopedPointer<SimbadLookupReply> reply(searcher.lookup(server.url(), "alf CMa", 4, 0));
	WAIT_FOR_END(reply.data());
	QCOMPARE(reply->getCurrentStatus(), SimbadLookupReply::SimbadLookupFinished);
	QVERIFY(server.requests.startsWith("GET /simbad/sim-script?script="));
	QVERIFY(server.requests.contains("alf%20CMa"));

	const auto& results = reply->getResults();
	QCOMPARE(results.size(), size_t(1));
	const auto& star = *results.begin();
	QCOMPARE(star.name, QString("HIP 32349"));
	QCOMPARE(star.type, QString("Spectroscopic Binary"));
	Vec3d expected;
	StelUtils::spheToRect(101.28715533*M_PI/180., -16.71611586*M_PI/180., expected);
	QVERIFY((star.position - expected).norm() < 1e-9);
	QCOMPARE(reply->getCurrentStatusString(), QString("Found"));
}

void TestSimbadSearcher::unknownIdentifierEndsWithoutResults()
{
	FakeSimbadServer server(httpResponse("200 OK", "text/plain", unknownIdentifierAnswer));
	SimbadSearcher searcher;
	QScopedPointer<SimbadLookupReply> reply(searcher.lookup(server.url(), "zzqqxx notanobject", 4, 0));
	WAIT_FOR_END(reply.data());
	QCOMPARE(reply->getCurrentStatus(), SimbadLookupReply::SimbadLookupFinished);
	QVERIFY(reply->getResults().empty());
	QVERIFY(reply->getErrorString().isEmpty());
	QCOMPARE(reply->getCurrentStatusString(), QString("Not found"));
}

void TestSimbadSearcher::coordinatesWithoutObjectEndWithoutResults()
{
	FakeSimbadServer server(httpResponse("200 OK", "text/plain", noObjectAtCoordinatesAnswer));
	SimbadSearcher searcher;
	Vec3d coords;
	StelUtils::spheToRect(150.*M_PI/180., 45.*M_PI/180., coords);
	QScopedPointer<SimbadLookupReply> reply(searcher.lookupCoords(server.url(), coords, 3, 0, 1));
	WAIT_FOR_END(reply.data());
	QCOMPARE(reply->getCurrentStatus(), SimbadLookupReply::SimbadCoordinateLookupFinished);
	QVERIFY(reply->getResult().isEmpty());
	QCOMPARE(reply->getCurrentStatusString(), QString("Not found"));
}

void TestSimbadSearcher::httpErrorIsReportedWithoutUrl()
{
	FakeSimbadServer server(httpResponse("404 Not Found", "text/html", unavailablePage));
	SimbadSearcher searcher;
	QScopedPointer<SimbadLookupReply> reply(searcher.lookup(server.url(), "alf CMa", 4, 0));
	WAIT_FOR_END(reply.data());
	QCOMPARE(reply->getCurrentStatus(), SimbadLookupReply::SimbadLookupErrorOccured);
	const QString error = reply->getErrorString();
	QVERIFY2(error.contains("HTTP 404"), qPrintable(error));
	QVERIFY2(error.contains("127.0.0.1"), qPrintable(error));
	// The query URL made the status line, and the search window, as wide as the URL.
	QVERIFY2(!error.contains("sim-script"), qPrintable(error));
	QVERIFY2(error.size() < 80, qPrintable(error));
}

void TestSimbadSearcher::unexpectedAnswerIsAnError()
{
	FakeSimbadServer server(httpResponse("200 OK", "text/html", unavailablePage));
	SimbadSearcher searcher;
	QScopedPointer<SimbadLookupReply> reply(searcher.lookup(server.url(), "alf CMa", 4, 0));
	WAIT_FOR_END(reply.data());
	QCOMPARE(reply->getCurrentStatus(), SimbadLookupReply::SimbadLookupErrorOccured);
	const QString error = reply->getErrorString();
	QVERIFY2(error.contains("127.0.0.1"), qPrintable(error));
	QVERIFY2(!error.contains("sim-script"), qPrintable(error));
}

void TestSimbadSearcher::silentServerTimesOut()
{
	FakeSimbadServer server(QByteArray{});
	SimbadSearcher searcher;
	QCOMPARE(searcher.getTimeout(), SimbadSearcher::DefaultTimeoutMs);
	searcher.setTimeout(300);
	QScopedPointer<SimbadLookupReply> reply(searcher.lookup(server.url(), "alf CMa", 4, 0));
	WAIT_FOR_END(reply.data());
	QCOMPARE(reply->getCurrentStatus(), SimbadLookupReply::SimbadLookupErrorOccured);
	const QString error = reply->getErrorString();
	QVERIFY2(error.contains("No answer from the server"), qPrintable(error));
	QVERIFY2(error.contains("127.0.0.1"), qPrintable(error));
	QVERIFY(server.requests.startsWith("GET /simbad/sim-script?script="));
}

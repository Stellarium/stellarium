/*
 * Stellarium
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

#include "testTelescopeControl_Lx200.hpp"

#include <cmath>

#include <QTcpServer>
#include <QTcpSocket>

#include "TelescopeClientDirectLx200.hpp"

QTEST_GUILESS_MAIN(TestTelescopeControlLx200)

void TestTelescopeControlLx200::testPosition_data()
{
	QTest::addColumn<QByteArray>("raAnswer");
	QTest::addColumn<QByteArray>("decAnswer");
	QTest::addColumn<double>("ra");  // degrees
	QTest::addColumn<double>("dec"); // degrees

	QTest::newRow("north") << QByteArray("05:55:10#") << QByteArray("+07\xDF" "24:25#")
	                       << 15.*(5 + 55/60. + 10/3600.) << 7 + 24/60. + 25/3600.;
	QTest::newRow("south") << QByteArray("16:29:26#") << QByteArray("-26\xDF" "25:59#")
	                       << 15.*(16 + 29/60. + 26/3600.) << -(26 + 25/60. + 59/3600.);
	QTest::newRow("south pole") << QByteArray("00:00:00#") << QByteArray("-90\xDF" "00:00#") << 0. << -90.;
}

void TestTelescopeControlLx200::testPosition()
{
	QFETCH(QByteArray, raAnswer);
	QFETCH(QByteArray, decAnswer);
	QFETCH(double, ra);
	QFETCH(double, dec);

	QTcpServer mount;
	QVERIFY(mount.listen(QHostAddress::LocalHost));
	TelescopeClientDirectLx200 telescope("test", QString("127.0.0.1:%1:1").arg(mount.serverPort()));
	TelescopeClient &client = telescope;
	QVERIFY(client.isConnected());
	QVERIFY(mount.waitForNewConnection(5000));
	QTcpSocket *socket = mount.nextPendingConnection();

	// Play the mount: answer the queries for right ascension and declination
	QByteArray received;
	for (int i = 0; i < 200 && !client.hasKnownPosition(); i++)
	{
		client.performCommunication();
		socket->waitForReadyRead(10);
		received += socket->readAll();
		if (received.contains(":GR#"))
		{
			received.replace(":GR#", "");
			socket->write(raAnswer);
		}
		if (received.contains(":GD#"))
		{
			received.replace(":GD#", "");
			socket->write(decAnswer);
		}
		socket->flush();
	}
	QVERIFY(client.hasKnownPosition());

	const Vec3d pos = client.getJ2000EquatorialPos(nullptr);
	const double raRad = ra*M_PI/180., decRad = dec*M_PI/180.;
	const Vec3d expected(std::cos(raRad)*std::cos(decRad), std::sin(raRad)*std::cos(decRad), std::sin(decRad));
	QVERIFY2((pos - expected).norm() < 1e-5,
	         qPrintable(QString("declination %1 instead of %2").arg(std::asin(pos[2])*180./M_PI).arg(dec)));
}

/*
 * Stellarium
 * Copyright (C) 2020 Alexander Wolf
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

#include "tests/testComparisons.hpp"

#include <QString>
#include <QDebug>
#include <QtGlobal>
#include <QVariantList>
#include <QMap>

#include "StelUtils.hpp"

QTEST_GUILESS_MAIN(TestComparisons)

void TestComparisons::testVersions()
{
	QVariantList data;
	data << "0.19.1" << "0.19.1" <<  0;
	data << "1.4"    << "1.4"    <<  0;
	data << "0.19.1" << "0.19.2" << -1;
	data << "1.4"    << "1.8"    << -1;
	data << "0.19.3" << "0.19.2" <<  1;
	data << "1.9"    << "1.8"    <<  1;
	// a missing part counts as 0
	data << "26.3"   << "26.3.0" <<  0;
	data << "26.3.0" << "26.3"   <<  0;
	data << "26.3"   << "26.3.1" << -1;
	data << "26.3.1" << "26.3"   <<  1;
	data << "3"      << "3.0"    <<  0;
	data << "3"      << "3.23"   << -1;
	data << "4"      << "3.23"   <<  1;
	// a part with two or more digits must not spill into the part before it
	data << "0.10.0" << "1.0"    << -1;
	data << "1.0"    << "0.10.0" <<  1;
	data << "0.22.2" << "1.0"    << -1;
	data << "3.23"   << "4.0"    << -1;
	data << "3.23"   << "4.13"   << -1;
	data << "3.23"   << "5.3"    << -1;
	data << "3.9"    << "3.10"   << -1;
	data << "3.23"   << "3.9"    <<  1;
	// snapshots use the day of the year as the last part
	data << "26.2.349" << "26.3.0"   << -1;
	data << "26.3.0"   << "26.2.349" <<  1;
	data << "26.3.99"  << "26.3.100" << -1;
	data << "26.3.349" << "26.3.349" <<  0;
	data << "26.3.349" << "26.4"     << -1;
	data << "26.3.349" << "27.1"     << -1;
	// more than three parts
	data << "1.2.3.4" << "1.2.3.4" <<  0;
	data << "1.2.3.4" << "1.2.3.5" << -1;
	data << "1.2.3.4" << "1.2.3"   <<  1;
	data << "1.2.4"   << "1.2.3.5" <<  1;

	while (data.count() >= 3)
	{
		QString v1, v2;
		int r, er;
		v1 = data.takeFirst().toString();
		v2 = data.takeFirst().toString();
		er = data.takeFirst().toInt();
		r = StelUtils::compareVersions(v1, v2);
		QVERIFY2(r==er, qPrintable(QString("%1=%2 (result: %3, expected: %4)").arg(v1).arg(v2).arg(r).arg(er)));
	}
}

void TestComparisons::testOSReports()
{
	QVERIFY2(!StelUtils::getOperatingSystemInfo().isEmpty(), "Oops... No operating system info exist!");
}

void TestComparisons::testUAReports()
{
	QVERIFY2(StelUtils::getUserAgentString().contains("Stellarium", Qt::CaseInsensitive), "Oops... No user agent info exist!");
}

void TestComparisons::testAppName()
{
	QVERIFY2(StelUtils::getApplicationName().contains("Stellarium", Qt::CaseInsensitive), "Oops... No application name exist!");
}

void TestComparisons::testAppVersions()
{
	QVERIFY2(!StelUtils::getApplicationVersion().isEmpty(), "Oops... version number cannot be empty!");
	QVERIFY2(!StelUtils::getApplicationPublicVersion().isEmpty(), "Oops... public version number cannot be empty!");
	QVERIFY2(!StelUtils::getApplicationSeries().isEmpty(), "Oops... series number cannot be empty!");
}

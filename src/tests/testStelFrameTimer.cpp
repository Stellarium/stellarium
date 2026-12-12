/*
 * Stellarium
 * Copyright (C) 2026 Stellarium Developers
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

#include "StelFrameTimer.hpp"

#include <QtTest>

class TestStelFrameTimer : public QObject
{
	Q_OBJECT
private slots:
	void droppedPaintDoesNotBlockUpdates_data();
	void droppedPaintDoesNotBlockUpdates();
	void resumeRequiresExposedSurface();
};

void TestStelFrameTimer::droppedPaintDoesNotBlockUpdates_data()
{
	QTest::addColumn<int>("interval");
	QTest::newRow("idle") << 56;
	QTest::newRow("maximum fps") << 0;
}

void TestStelFrameTimer::droppedPaintDoesNotBlockUpdates()
{
	QFETCH(int, interval);
	StelFrameTimer timer;
	timer.setInterval(interval);
	QSignalSpy requests(&timer, &StelFrameTimer::frameRequested);
	timer.sync(true);
	QCOMPARE(requests.count(), 1);

	// Drop the first timer-driven update without ever reporting a completed draw.
	// Stop on the next update so a zero-interval timer cannot flood the spy.
	connect(&timer, &StelFrameTimer::frameRequested, &timer, [&] {
		if (requests.count() == 3)
			timer.sync(false);
	});
	QTRY_COMPARE(requests.count(), 3);
	QVERIFY(!timer.isActive());
}

void TestStelFrameTimer::resumeRequiresExposedSurface()
{
	StelFrameTimer timer;
	timer.setInterval(0);
	QStringList events;
	connect(&timer, &StelFrameTimer::resumed, &timer, [&] { events << "reset"; });
	connect(&timer, &StelFrameTimer::frameRequested, &timer, [&] { events << "frame"; });

	timer.sync(true);
	QCOMPARE(events, QStringList({"reset", "frame"}));
	timer.sync(true, Qt::ApplicationHidden);
	QVERIFY(!timer.isActive());
	timer.sync(true, Qt::ApplicationSuspended);
	QVERIFY(!timer.isActive());

	// The activity resumes first. Wait for Expose, then request exactly one
	// immediate frame even if another lifecycle notification follows.
	events.clear();
	timer.sync(false, Qt::ApplicationActive);
	QVERIFY(!timer.isActive());
	QVERIFY(events.isEmpty());
	timer.sync(true, Qt::ApplicationActive);
	timer.sync(true, Qt::ApplicationActive);
	QVERIFY(timer.isActive());
	QCOMPARE(events, QStringList({"reset", "frame"}));
}

QTEST_GUILESS_MAIN(TestStelFrameTimer)
#include "testStelFrameTimer.moc"

/*
 * Stellarium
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

#include "scripting/StelScriptWait.hpp"
#include <QtTest>

class TestStelScriptWait : public QObject
{
	Q_OBJECT

private slots:
	void shortWait()
	{
		StelScriptWait loop;
		QElapsedTimer elapsed;
		elapsed.start();
		QCOMPARE(loop.execTimed(103), 0);
		QVERIFY(elapsed.elapsed() >= 103);
	}

	void pauseTimedWait()
	{
		StelScriptWait loop;
		QSignalSpy paused(&loop, &StelScriptWait::paused);
		QElapsedTimer active;
		qint64 beforePause = 0;
		bool resumed = false;
		QTimer::singleShot(0, &loop, [&]() {
			beforePause = active.elapsed();
			loop.pause();
			loop.pause();
			// Stay paused beyond the original deadline.
			QTimer::singleShot(100, &loop, [&]() {
				resumed = true;
				active.restart();
				loop.resume();
				loop.resume();
			});
		});
		QTimer::singleShot(5000, &loop, [&]() { loop.exit(1); });
		active.start();
		QCOMPARE(loop.execTimed(50), 0);
		QCOMPARE(paused.count(), 1);
		QVERIFY(resumed);
		// Exclude the pause itself and allow for millisecond rounding on both sides.
		QVERIFY(beforePause + active.elapsed() >= 48);
	}

	void explicitPause()
	{
		StelScriptWait loop;
		connect(&loop, &StelScriptWait::paused, &loop, &StelScriptWait::resume);
		QTimer::singleShot(5000, &loop, [&]() { loop.exit(1); });
		QCOMPARE(loop.execPaused(), 0);
	}

	void stopWhilePaused()
	{
		StelScriptWait loop;
		connect(&loop, &StelScriptWait::paused, &loop, [&]() { loop.exit(1); });
		QTimer::singleShot(5000, &loop, [&]() { loop.exit(2); });
		QCOMPARE(loop.execPaused(), 1);
		// A late resume must not release a subsequent keypress wait.
		QTimer::singleShot(0, &loop, &StelScriptWait::resume);
		QTimer::singleShot(50, &loop, [&]() { loop.exit(3); });
		QCOMPARE(loop.exec(), 3);
	}

	void stopDuringCountdown()
	{
		StelScriptWait loop;
		QTimer::singleShot(0, &loop, [&]() { loop.exit(1); });
		QCOMPARE(loop.execTimed(50), 1);
		// An abandoned timer must not release the next wait.
		QTimer::singleShot(100, &loop, [&]() { loop.exit(2); });
		QCOMPARE(loop.exec(), 2);
	}
};

QTEST_GUILESS_MAIN(TestStelScriptWait)
#include "testStelScriptWait.moc"

/*
 * Stellarium
 * Copyright (C) 2026 KainanP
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

#include "tests/testStelLoadingBarDebouncer.hpp"

#include "StelLoadingBarDebouncer.hpp"
#include "MultiLevelJsonBase.hpp"

#include <QEventLoop>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QPointer>
#include <QSemaphore>
#include <QTcpServer>
#include <QTcpSocket>
#include <QThread>
#include <QTimer>

QTEST_GUILESS_MAIN(TestStelLoadingBarDebouncer)

namespace
{
//! A layer whose loading progress is set by the test, through the same code as the sky image tiles.
class FakeLayer : public MultiLevelJsonBase
{
public:
	void draw(StelCore*, StelPainter&, float) override {}
	//! Report the tiles in view and how many of them are not ready yet, as StelSkyImageTile::draw() does.
	void setTiles(int tilesInView, int notReady) {updatePercent(tilesInView, notReady);}
	//! Parse a JSON file in a thread, as when it was downloaded. The thread calls beforeParse first.
	void parse(const QByteArray& json, std::function<void()> beforeParse = std::function<void()>())
	{
		startJsonLoad(json, false, false, std::move(beforeParse));
	}
	//! Download a JSON file, then parse it.
	void download(QNetworkAccessManager& manager, const QUrl& url) {startDownload(manager, QNetworkRequest(url));}
	//! The number of keys of the map the layer was loaded from, or -1.
	int loadedKeys = -1;
protected:
	void loadFromQVariantMap(const QVariantMap& map) override {loadedKeys = static_cast<int>(map.size());}
};

//! Holds a JSON parser thread until the test lets it parse
struct ParserGate
{
	QSemaphore started;
	QSemaphore go;
	std::function<void()> hook() {return [this]{started.release(); go.acquire();};}
};

//! A layer and its debouncer, driven by a clock the test controls.
//! No event loop runs, so the debouncer's own timer never fires: the test polls instead.
struct Fixture
{
	qint64 nowMs = 0;
	FakeLayer layer;
	StelLoadingBarDebouncer debouncer;
	QSignalSpy shown;
	QSignalSpy hidden;
	QSignalSpy values;

	Fixture()
		: debouncer([this]{return nowMs;})
		, shown(&debouncer, &StelLoadingBarDebouncer::showBar)
		, hidden(&debouncer, &StelLoadingBarDebouncer::hideBar)
		, values(&debouncer, &StelLoadingBarDebouncer::barValueChanged)
	{
		debouncer.track(&layer);
	}

	//! Advance the clock to t ms and check the conditions, as the timer would.
	void at(qint64 t)
	{
		nowMs = t;
		debouncer.poll();
	}

	//! Advance the clock to t ms, where the layer draws 100 tiles, p of them loaded.
	//! p = 100 ends the load.
	void progress(qint64 t, int p)
	{
		tiles(t, 100, 100-p);
	}

	//! Advance the clock to t ms, where the layer draws tilesInView tiles, notReady of them not loaded yet.
	void tiles(qint64 t, int tilesInView, int notReady)
	{
		nowMs = t;
		layer.setTiles(tilesInView, notReady);
	}
};
}

void TestStelLoadingBarDebouncer::noBarForShortLoads()
{
	Fixture f;
	// A load that ends before 0.5 s, even if slow
	f.progress(0, 10);
	QVERIFY(f.debouncer.isLoading());
	f.progress(200, 20);
	f.at(300);
	f.progress(450, 40);
	f.at(499);
	f.progress(499, 100);
	QVERIFY(!f.debouncer.isLoading());
	f.at(600);
	f.at(5000);
	// Many short loads in a row, like the on-demand loads while panning
	for (int i = 0; i < 20; ++i)
	{
		const qint64 start = 10000 + 300*i;
		f.progress(start, 10);
		f.at(start + 100);
		f.progress(start + 200, 30);
		f.progress(start + 250, 100);
		f.at(start + 299);
	}
	QCOMPARE(f.shown.count(), 0);
	QCOMPARE(f.hidden.count(), 0);
}

void TestStelLoadingBarDebouncer::barForSlowLoads()
{
	Fixture f;
	f.progress(0, 5);
	f.progress(250, 8);
	f.at(400);
	f.at(499);
	QCOMPARE(f.shown.count(), 0);
	// The remaining time is about (100-8)*500/(8-5) ms = 15 s
	f.at(500);
	QCOMPARE(f.shown.count(), 1);
	QCOMPARE(f.shown.at(0).at(0).toInt(), 8);
	QVERIFY(f.debouncer.isBarShown());
	// A shown bar follows the progress and is not shown twice
	f.progress(800, 20);
	f.progress(2000, 70);
	f.at(2100);
	QCOMPARE(f.shown.count(), 1);
	QCOMPARE(f.values.count(), 2);
	QCOMPARE(f.values.at(1).at(0).toInt(), 70);
	QCOMPARE(f.hidden.count(), 0);
}

void TestStelLoadingBarDebouncer::barForStalledLoads()
{
	Fixture f;
	// No progress since the start: the remaining time can't be estimated, which does not prevent the bar
	f.progress(0, 10);
	f.at(499);
	QCOMPARE(f.shown.count(), 0);
	QCOMPARE(f.debouncer.estimateRemainingMs(), -1);
	f.at(500);
	QCOMPARE(f.shown.count(), 1);
	QCOMPARE(f.shown.at(0).at(0).toInt(), 10);

	// Progress that dropped (more tiles came into view) and does not increase again counts as stalled too,
	// StallMs after the drop
	Fixture g;
	g.progress(0, 40);
	g.progress(300, 20);
	g.at(500);
	g.at(1299);
	QCOMPARE(g.shown.count(), 0);
	g.at(1300);
	QCOMPARE(g.shown.count(), 1);
}

void TestStelLoadingBarDebouncer::barForStalledLoadsPastHalfway()
{
	Fixture f;
	// Past 50% but fast: about (100-60)*500/(60-30) ms = 670 ms remain when the delay expires, no bar yet
	f.progress(0, 30);
	f.progress(400, 60);
	f.at(500);
	f.at(1000);
	QCOMPARE(f.shown.count(), 0);
	// Then it stalls at 60%: after 1 s without progress, its remaining time is unknown
	f.at(1399);
	QCOMPARE(f.shown.count(), 0);
	f.at(1400);
	QCOMPARE(f.shown.count(), 1);
	QCOMPARE(f.shown.at(0).at(0).toInt(), 60);
	f.progress(10000, 100);
	QCOMPARE(f.hidden.count(), 1);
	// A load that starts past 50% and stalls: the remaining time is unknown, so the bar appears
	f.progress(20000, 55);
	f.at(20499);
	QCOMPARE(f.shown.count(), 1);
	f.at(20500);
	QCOMPARE(f.shown.count(), 2);
	QCOMPARE(f.shown.at(1).at(0).toInt(), 55);
	f.progress(30000, 100);
	QCOMPARE(f.hidden.count(), 2);
	// Past 50% and about to finish: (100-90)*500/(90-50) ms = 125 ms remain when the delay expires, no bar
	f.progress(40000, 50);
	f.progress(40400, 90);
	f.at(40500);
	f.progress(40600, 100);
	f.at(50000);
	QCOMPARE(f.shown.count(), 2);
	QCOMPARE(f.hidden.count(), 2);
}

void TestStelLoadingBarDebouncer::noBarWhenAboutToFinish()
{
	Fixture f;
	// The remaining time is about (100-45)*500/(45-2) ms = 640 ms, less than 2 s
	f.progress(0, 2);
	f.progress(500, 45);
	QVERIFY(f.debouncer.estimateRemainingMs() > 0);
	QVERIFY(f.debouncer.estimateRemainingMs() <= StelLoadingBarDebouncer::MinRemainingMs);
	f.at(500);
	f.progress(700, 49);
	f.at(800);
	f.progress(1100, 100);
	f.at(2000);
	QCOMPARE(f.shown.count(), 0);
	QCOMPARE(f.hidden.count(), 0);
}

void TestStelLoadingBarDebouncer::barHidesAtCompletion()
{
	Fixture f;
	f.progress(0, 10);
	f.at(300);
	QCOMPARE(f.shown.count(), 0);
	f.at(600);
	QCOMPARE(f.shown.count(), 1);
	f.progress(3000, 100);
	QCOMPARE(f.hidden.count(), 1);
	QVERIFY(!f.debouncer.isBarShown());
	QVERIFY(!f.debouncer.isLoading());
	f.at(4000);
	// The next load starts over: a short one shows nothing, and ending it hides nothing
	f.progress(5000, 10);
	f.at(5300);
	f.progress(5400, 100);
	f.at(6000);
	QCOMPARE(f.shown.count(), 1);
	QCOMPARE(f.hidden.count(), 1);
}

void TestStelLoadingBarDebouncer::percentReportedForEachLoad()
{
	FakeLayer layer;
	QSignalSpy percents(&layer, &StelSkyLayer::percentLoadedChanged);
	layer.setTiles(10, 6);
	layer.setTiles(10, 0);
	// A new load at the percentage where the previous one stopped reporting
	layer.setTiles(10, 6);
	QCOMPARE(percents.count(), 2);
	QCOMPARE(percents.at(1).at(0).toInt(), 40);

	Fixture f;
	f.progress(0, 40);
	f.progress(100, 100);
	f.progress(200, 40);
	QCOMPARE(f.debouncer.getPercent(), 40);
}

void TestStelLoadingBarDebouncer::percentIsLoadedFraction()
{
	FakeLayer layer;
	QSignalSpy states(&layer, &StelSkyLayer::loadingStateChanged);
	QSignalSpy percents(&layer, &StelSkyLayer::percentLoadedChanged);
	// Nothing in view, or everything ready: no load
	layer.setTiles(0, 0);
	layer.setTiles(8, 0);
	QCOMPARE(states.count(), 0);
	QCOMPARE(percents.count(), 0);
	// A load starts with none of the 8 tiles in view ready: it runs, at 0%
	layer.setTiles(8, 8);
	QCOMPARE(states.count(), 1);
	QCOMPARE(states.at(0).at(0).toBool(), true);
	QCOMPARE(percents.count(), 1);
	QCOMPARE(percents.at(0).at(0).toInt(), 0);
	layer.setTiles(8, 6);
	QCOMPARE(percents.at(1).at(0).toInt(), 25);
	layer.setTiles(8, 1);
	QCOMPARE(percents.at(2).at(0).toInt(), 87);
	// More tiles came into view: the progress drops
	layer.setTiles(16, 9);
	QCOMPARE(percents.at(3).at(0).toInt(), 43);
	QCOMPARE(states.count(), 1);
	// All ready: the load ends, and no 100% is reported
	layer.setTiles(16, 0);
	QCOMPARE(states.count(), 2);
	QCOMPARE(states.at(1).at(0).toBool(), false);
	QCOMPARE(percents.count(), 4);
	// The view emptied during a load: it ends too
	layer.setTiles(4, 4);
	layer.setTiles(0, 0);
	QCOMPARE(states.count(), 4);
	QCOMPARE(states.at(3).at(0).toBool(), false);
}

void TestStelLoadingBarDebouncer::barForLoadsStartingAtZero()
{
	Fixture f;
	// A remote survey: none of the 12 tiles in view is ready for a while, then they arrive slowly
	f.tiles(0, 12, 12);
	QVERIFY(f.debouncer.isLoading());
	QCOMPARE(f.debouncer.getPercent(), 0);
	f.at(499);
	QCOMPARE(f.shown.count(), 0);
	f.at(500);
	QCOMPARE(f.shown.count(), 1);
	QCOMPARE(f.shown.at(0).at(0).toInt(), 0);
	f.tiles(3000, 12, 3);
	QCOMPARE(f.values.count(), 1);
	QCOMPARE(f.values.at(0).at(0).toInt(), 75);
	f.tiles(4000, 12, 0);
	QCOMPARE(f.hidden.count(), 1);
}

void TestStelLoadingBarDebouncer::etaCountsRemainingPercent()
{
	Fixture f;
	// 0% to 40% in 1 s: (100-40)*1000/40 = 1.5 s remain, under 2 s (counting from 0% would give 2.5 s)
	f.tiles(0, 100, 100);
	f.progress(1000, 40);
	QCOMPARE(f.debouncer.estimateRemainingMs(), 1500);
	f.at(1100);
	f.progress(1500, 100);
	QCOMPARE(f.shown.count(), 0);
}

void TestStelLoadingBarDebouncer::barShownByTimerWhenStalled()
{
	// Real clock and event loop: a load stuck at 0% reports nothing more, so only the timer can show the bar
	FakeLayer layer;
	StelLoadingBarDebouncer debouncer;
	debouncer.track(&layer);
	QSignalSpy shown(&debouncer, &StelLoadingBarDebouncer::showBar);
	QSignalSpy hidden(&debouncer, &StelLoadingBarDebouncer::hideBar);
	layer.setTiles(10, 10);
	QVERIFY(debouncer.isLoading());
	QCOMPARE(shown.count(), 0);
	QTRY_COMPARE_WITH_TIMEOUT(shown.count(), 1, 3000);
	QCOMPARE(shown.at(0).at(0).toInt(), 0);
	layer.setTiles(10, 0);
	QCOMPARE(hidden.count(), 1);
}

void TestStelLoadingBarDebouncer::noBarWhileInactive()
{
	Fixture f;
	// The layer is hidden during the debounce window: it reports nothing more, and no bar may appear
	f.progress(0, 10);
	f.at(300);
	f.debouncer.setActive(false);
	f.at(500);
	f.at(5000);
	QCOMPARE(f.shown.count(), 0);
	QVERIFY(f.debouncer.isLoading());
	// Drawn again: the load is timed anew from now
	f.debouncer.setActive(true);
	f.progress(5000, 10);
	f.at(5499);
	QCOMPARE(f.shown.count(), 0);
	f.at(5500);
	QCOMPARE(f.shown.count(), 1);
	QCOMPARE(f.shown.at(0).at(0).toInt(), 10);
	// Hidden while the bar is shown: the bar goes away, and comes back only after a new delay
	f.debouncer.setActive(false);
	QCOMPARE(f.hidden.count(), 1);
	QVERIFY(!f.debouncer.isBarShown());
	f.at(6000);
	f.debouncer.setActive(true);
	f.at(6400);
	QCOMPARE(f.shown.count(), 1);
	// The load ends while hidden: nothing more to show or hide
	f.debouncer.setActive(false);
	f.progress(7000, 100);
	f.debouncer.setActive(true);
	f.at(8000);
	QCOMPARE(f.shown.count(), 1);
	QCOMPARE(f.hidden.count(), 1);
}

void TestStelLoadingBarDebouncer::barForLoadStalledNearTheEnd()
{
	Fixture f;
	// 0% to 99% in 300 ms: the average speed says that the last 1% takes 3 ms
	f.tiles(0, 100, 100);
	f.progress(300, 99);
	f.at(500);
	QVERIFY(f.debouncer.estimateRemainingMs() >= 0);
	QVERIFY(f.debouncer.estimateRemainingMs() < 10);
	f.at(1299);
	QCOMPARE(f.shown.count(), 0);
	// But nothing more comes: 1 s after the last progress, the load counts as stalled
	f.at(1300);
	QCOMPARE(f.debouncer.estimateRemainingMs(), -1);
	QCOMPARE(f.shown.count(), 1);
	QCOMPARE(f.shown.at(0).at(0).toInt(), 99);
	f.progress(60000, 100);
	QCOMPARE(f.hidden.count(), 1);
}

void TestStelLoadingBarDebouncer::noStallWhileProgressing()
{
	Fixture f;
	// Slower near the end, but still progressing, and about to finish: no bar
	f.progress(0, 0);
	f.progress(400, 50);
	f.at(1000);
	f.progress(1300, 60);
	f.at(2200);
	QVERIFY(f.debouncer.estimateRemainingMs() > 0);
	QVERIFY(f.debouncer.estimateRemainingMs() <= StelLoadingBarDebouncer::MinRemainingMs);
	f.progress(2250, 80);
	f.progress(2500, 100);
	QCOMPARE(f.shown.count(), 0);
	// More tiles came into view: the remaining time is estimated from the lower percentage,
	// (100-80)*400/(80-10) ms = 114 ms, so a load that quickly recovers shows no bar
	f.progress(10000, 90);
	f.progress(10100, 10);
	f.progress(10450, 80);
	f.at(10500);
	QCOMPARE(f.debouncer.estimateRemainingMs(), 114);
	f.progress(10600, 100);
	QCOMPARE(f.shown.count(), 0);
	// A drop that is not followed by progress: the remaining time is unknown, StallMs after the drop
	f.progress(20000, 60);
	f.progress(20100, 30);
	f.at(20500);
	f.at(21099);
	QCOMPARE(f.shown.count(), 0);
	f.at(21100);
	QCOMPARE(f.shown.count(), 1);
	QCOMPARE(f.shown.at(0).at(0).toInt(), 30);
}

void TestStelLoadingBarDebouncer::percentKeptWhenDrawnAgain()
{
	Fixture f;
	// A load stalls at 80% while the layer is hidden
	f.progress(0, 20);
	f.progress(300, 80);
	f.debouncer.setActive(false);
	f.at(5000);
	f.debouncer.setActive(true);
	QCOMPARE(f.debouncer.getPercent(), 80);
	// Drawn again, the layer reports the same 80%, which it doesn't repeat
	QSignalSpy percents(&f.layer, &StelSkyLayer::percentLoadedChanged);
	f.progress(5000, 80);
	QCOMPARE(percents.count(), 0);
	// The delay starts over, and the bar shows the last reported percentage
	f.at(5499);
	QCOMPARE(f.shown.count(), 0);
	f.at(5500);
	QCOMPARE(f.shown.count(), 1);
	QCOMPARE(f.shown.at(0).at(0).toInt(), 80);
	// Hidden and drawn again with the bar shown: it comes back at 80% too
	f.debouncer.setActive(false);
	f.debouncer.setActive(true);
	f.at(6000);
	QCOMPARE(f.shown.count(), 2);
	QCOMPARE(f.shown.at(1).at(0).toInt(), 80);
	// The speed before the layer was hidden is forgotten: from 80% at 6000 ms to 90% at 6300 ms,
	// (100-90)*300/10 ms = 300 ms remain
	f.debouncer.setActive(false);
	f.at(6000);
	f.debouncer.setActive(true);
	f.progress(6300, 90);
	QCOMPARE(f.debouncer.estimateRemainingMs(), 300);
}

void TestStelLoadingBarDebouncer::jsonParsedInThread()
{
	FakeLayer layer;
	layer.parse("{\"a\": 1, \"b\": [2, 3]}");
	QTRY_COMPARE_WITH_TIMEOUT(layer.loadedKeys, 2, 10000);
	QVERIFY(!layer.hasErrorOccured());
	QVERIFY(layer.findChild<QThread*>() == nullptr);

	FakeLayer bad;
	bad.parse("{\"a\": ");
	QTRY_VERIFY_WITH_TIMEOUT(bad.findChild<QThread*>() == nullptr, 10000);
	QVERIFY(bad.hasErrorOccured());
	QCOMPARE(bad.loadedKeys, -1);
}

void TestStelLoadingBarDebouncer::layerDeletedWhileParsingJson()
{
	// Deleted during the parsing, as when the layers are reloaded (Ctrl+I) or removed while the program runs:
	// this must neither abort (a QThread destroyed while it runs), nor block until the parsing ends,
	// nor leak the thread. The parser is held until the deletion returns.
	ParserGate gate;
	QEventLoop loop;
	QPointer<QThread> thread;
	bool runningAfterDelete = false;
	QTimer::singleShot(0, &loop, [&]{
		auto* layer = new FakeLayer;
		layer->parse("{\"a\": 1}", gate.hook());
		if (!gate.started.tryAcquire(1, 10000))
		{
			loop.quit();
			return;
		}
		thread = layer->findChild<QThread*>();
		if (thread)
			QObject::connect(thread, &QObject::destroyed, &loop, &QEventLoop::quit);
		delete layer;
		runningAfterDelete = thread && thread->isRunning();
		gate.go.release();
		if (!thread)
			loop.quit();
	});
	QTimer::singleShot(60000, &loop, &QEventLoop::quit);
	loop.exec();
	QVERIFY(runningAfterDelete);
	QVERIFY(thread.isNull());
}

void TestStelLoadingBarDebouncer::layerDeletedWithoutEventLoop()
{
	// Deleted during the parsing with no event loop running, as at exit: nothing would delete the thread later,
	// so the deletion waits for it. The parser is let go only some time after the deletion started.
	ParserGate gate;
	auto* layer = new FakeLayer;
	layer->parse("{\"a\": 1}", gate.hook());
	QVERIFY(gate.started.tryAcquire(1, 10000));
	const QPointer<QThread> thread = layer->findChild<QThread*>();
	QVERIFY(thread);
	QThread* releaser = QThread::create([&gate]{
		QThread::msleep(100);
		gate.go.release();
	});
	releaser->start();
	delete layer;
	releaser->wait();
	delete releaser;
	QVERIFY(thread.isNull());
}

void TestStelLoadingBarDebouncer::layerDeletedWhileDownloadingJson()
{
	// A server that accepts the request and never answers
	QTcpServer server;
	QVERIFY(server.listen(QHostAddress::LocalHost));
	QNetworkAccessManager manager;
	manager.setProxy(QNetworkProxy::NoProxy);
	auto* layer = new FakeLayer;
	layer->download(manager, QUrl(QString("http://127.0.0.1:%1/layer.json").arg(server.serverPort())));
	const QPointer<QNetworkReply> reply = manager.findChild<QNetworkReply*>();
	QVERIFY(reply);
	QTRY_VERIFY_WITH_TIMEOUT(server.hasPendingConnections(), 10000);
	QTcpSocket* socket = server.nextPendingConnection();
	QTRY_VERIFY_WITH_TIMEOUT(socket->bytesAvailable() > 0, 10000);
	// Deleted during the download, as on Ctrl+I: the request stops, and its reply is freed
	delete layer;
	QTRY_VERIFY_WITH_TIMEOUT(reply.isNull(), 5000);
	QTRY_COMPARE_WITH_TIMEOUT(socket->state(), QAbstractSocket::UnconnectedState, 5000);
}

void TestStelLoadingBarDebouncer::noBlinkWhenProgressDrops()
{
	Fixture f;
	// A load that progresses quickly enough to show no bar
	f.progress(0, 20);
	f.progress(400, 60);
	f.at(500);
	f.progress(550, 70);
	f.at(600);
	QCOMPARE(f.shown.count(), 0);
	// Then more tiles come into view while panning: the progress drops past the delay. It must not show the bar
	// before the load had the time to progress from there.
	f.progress(650, 35);
	QCOMPARE(f.shown.count(), 0);
	f.at(700);
	f.progress(800, 50);
	f.at(900);
	// (100-90)*250/(90-35) ms = 45 ms remain
	f.progress(900, 90);
	f.at(950);
	f.progress(1000, 100);
	QCOMPARE(f.shown.count(), 0);
	QCOMPARE(f.hidden.count(), 0);
	// Several drops in a row: the wait counts from the first one, so a load that keeps dropping without
	// progressing still shows its bar once it counts as stalled
	f.progress(10000, 60);
	f.progress(10500, 50);
	f.at(10600);
	f.progress(11000, 40);
	f.progress(11400, 30);
	f.at(11499);
	QCOMPARE(f.shown.count(), 0);
	f.at(11500);
	QCOMPARE(f.shown.count(), 1);
	QCOMPARE(f.shown.at(0).at(0).toInt(), 30);
}

void TestStelLoadingBarDebouncer::layerDeletedBeforeExit()
{
	// Deleted during the parsing while the application runs, which then quits before the parsing ends:
	// the thread, which would have deleted itself in the event loop, must not be left behind
	ParserGate gate;
	QPointer<QThread> thread;
	bool runningAfterDelete = false;
	// Lets the parser go as the application quits, before the layer's own handler
	const auto release = QObject::connect(qApp, &QCoreApplication::aboutToQuit, qApp, [&gate]{gate.go.release();});
	QTimer::singleShot(0, qApp, [&]{
		auto* layer = new FakeLayer;
		layer->parse("{\"a\": 1}", gate.hook());
		if (!gate.started.tryAcquire(1, 10000))
		{
			QCoreApplication::quit();
			return;
		}
		thread = layer->findChild<QThread*>();
		delete layer;
		runningAfterDelete = thread && thread->isRunning();
		QCoreApplication::quit();
	});
	QCoreApplication::exec();
	QObject::disconnect(release);
	const bool deleted = thread.isNull();
	if (!deleted)
	{
		thread->wait();
		delete thread;
	}
	QVERIFY(runningAfterDelete);
	QVERIFY(deleted);
}

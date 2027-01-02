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

#include "tests/testStelTextureLoadQueue.hpp"
#include "StelTextureLoadQueue.hpp"
#include "StelTexture.hpp"
#include "StelTextureMgr.hpp"
#include "StelTextureTypes.hpp"

#include <QOpenGLContext>
#include <thread>

QTEST_GUILESS_MAIN(TestStelTextureLoadQueue)

namespace
{
// Stands for StelTexture: only the bind request counter and the frame of the last request matter to the queue.
struct FakeTexture
{
	explicit FakeTexture(const QString& name) : name(name) {}
	unsigned getBindRequestCount() const { return bindRequests; }
	quint64 getLastBindRequestFrame() const { return lastFrame; }
	// What StelTexture::bind() does while the texture is not loaded yet, in frame number @p frame
	void bindFailed(unsigned times = 1, quint64 frame = 0) { bindRequests += times; lastFrame = frame; }

	QString name;
	unsigned bindRequests = 0;
	quint64 lastFrame = 0;
};
using FakeTextureSP = QSharedPointer<FakeTexture>;

FakeTextureSP make(const QString& name) { return FakeTextureSP::create(name); }

QStringList drain(StelTextureLoadQueue<FakeTexture>& queue)
{
	QStringList order;
	while (const auto tex = queue.takeNext())
		order << tex->name;
	return order;
}
}

void TestStelTextureLoadQueue::equalRequestsKeepInsertionOrder()
{
	StelTextureLoadQueue<FakeTexture> queue;
	const auto a = make("a"), b = make("b"), c = make("c");
	queue.push(a);
	queue.push(b);
	queue.push(c);
	QCOMPARE(drain(queue), QStringList({"a", "b", "c"}));
	QVERIFY(queue.isEmpty());
}

void TestStelTextureLoadQueue::mostRequestedComesFirst()
{
	// Many deep-sky textures were requested once while zooming in; then the planet
	// in the middle of the screen is requested in every frame.
	StelTextureLoadQueue<FakeTexture> queue;
	QList<FakeTextureSP> nebulae;
	for (int i = 0; i < 5; ++i)
	{
		nebulae << make(QString("nebula%1").arg(i));
		nebulae.last()->bindFailed();
		queue.push(nebulae.last());
	}
	const auto planet = make("planet");
	planet->bindFailed(10);
	queue.push(planet);

	const QStringList order = drain(queue);
	QCOMPARE(order.first(), QString("planet"));
	QCOMPARE(order.mid(1), QStringList({"nebula0", "nebula1", "nebula2", "nebula3", "nebula4"}));
}

void TestStelTextureLoadQueue::requestsAfterPushAreAccounted()
{
	// Priority is evaluated when taking, not when pushing
	StelTextureLoadQueue<FakeTexture> queue;
	const auto early = make("early"), late = make("late");
	queue.push(early);
	queue.push(late);
	late->bindFailed(3);
	early->bindFailed(1);
	QCOMPARE(queue.highestBindRequestCount(), 3u);
	QCOMPARE(queue.takeNext()->name, QString("late"));
	early->bindFailed(5);
	QCOMPARE(queue.takeNext()->name, QString("early"));
	QVERIFY(queue.takeNext().isNull());
}

void TestStelTextureLoadQueue::staleRequestsComeAfterRecentOnes()
{
	// A remote tile was in view from frame 1 to 100, then the view was panned. Its download finishes
	// in frame 200, so it is queued with a high count from its time on screen, while the textures
	// in view now, queued before, have lower counts.
	StelTextureLoadQueue<FakeTexture> queue;
	const auto inView = make("inView"), drawnLater = make("drawnLater"), leftView = make("leftView");
	inView->bindFailed(3, 200);
	// Drawn after the queue is served in the current frame: last asked for in the previous one
	drawnLater->bindFailed(2, 199);
	queue.push(inView);
	queue.push(drawnLater);
	leftView->bindFailed(100, 100);
	queue.push(leftView);
	// With the count only, leftView would go first.
	QCOMPARE(drain(queue), QStringList({"inView", "drawnLater", "leftView"}));

	// Among the textures asked for lately, the count still decides.
	const auto a = make("a"), b = make("b");
	a->bindFailed(1, 200);
	b->bindFailed(5, 200 - StelTextureLoadQueue<FakeTexture>::recentFrames);
	queue.push(a);
	queue.push(b);
	QCOMPARE(drain(queue), QStringList({"b", "a"}));

	// One frame more and it is stale, whatever its count.
	const auto fresh = make("fresh"), stale = make("stale");
	stale->bindFailed(50, 200 - StelTextureLoadQueue<FakeTexture>::recentFrames - 1);
	fresh->bindFailed(1, 200);
	queue.push(stale);
	queue.push(fresh);
	QCOMPARE(drain(queue), QStringList({"fresh", "stale"}));
}

void TestStelTextureLoadQueue::destroyedTexturesAreDropped()
{
	StelTextureLoadQueue<FakeTexture> queue;
	auto gone = make("gone");
	gone->bindFailed(100);
	const auto kept = make("kept");
	queue.push(gone);
	queue.push(kept);
	gone.reset();
	QCOMPARE(queue.highestBindRequestCount(), 0u);
	QCOMPARE(drain(queue), QStringList({"kept"}));
	QVERIFY(queue.isEmpty());
}

void TestStelTextureLoadQueue::removeAndHighestCount()
{
	StelTextureLoadQueue<FakeTexture> queue;
	QCOMPARE(queue.highestBindRequestCount(), 0u);
	const auto a = make("a"), b = make("b");
	a->bindFailed(7);
	b->bindFailed(2);
	queue.push(a);
	queue.push(b);
	QCOMPARE(queue.highestBindRequestCount(), 7u);
	queue.remove(a.data());
	QCOMPARE(queue.size(), 1);
	QCOMPARE(queue.highestBindRequestCount(), 2u);
	QCOMPARE(drain(queue), QStringList({"b"}));
}

void TestStelTextureLoadQueue::priorityFloorOnlyAfterSpentBudget()
{
	StelTextureUploadScheduler<FakeTexture> scheduler;
	const auto planet = make("planet"), star = make("star"), nebula = make("nebula");
	planet->bindFailed(10);
	star->bindFailed(5);
	nebula->bindFailed(1);
	// Frame 1: the time budget is spent, all are deferred
	scheduler.defer(nebula, true);
	scheduler.defer(star, true);
	scheduler.defer(planet, true);
	scheduler.frameFinished();
	// Frame 2: the planet goes first. The nebula and the star, bound before it, are refused by the
	// priority floor only: the time budget is not spent.
	QVERIFY(!scheduler.isUploadTurn(*nebula));
	scheduler.defer(nebula, false);
	QVERIFY(!scheduler.isUploadTurn(*star));
	scheduler.defer(star, false);
	QVERIFY(scheduler.isUploadTurn(*planet));
	scheduler.uploadDone(planet.data());
	scheduler.frameFinished();
	// Frame 3: as the budget of frame 2 was not spent, the textures bound before the star are not held back.
	QVERIFY(scheduler.isUploadTurn(*nebula));
}

void TestStelTextureLoadQueue::uploadedTextureLeavesBothQueues()
{
	// A texture deferred and then uploaded during the same frame (e.g. bound a second time after the
	// texture that was ahead of it has been uploaded) must not hold back the others in the next frame.
	StelTextureUploadScheduler<FakeTexture> scheduler;
	const auto planet = make("planet"), nebula = make("nebula");
	planet->bindFailed(10);
	nebula->bindFailed(1);
	scheduler.defer(planet, true);
	scheduler.defer(nebula, true);
	scheduler.uploadDone(planet.data());
	scheduler.frameFinished();
	QVERIFY(scheduler.isUploadTurn(*nebula));
}

void TestStelTextureLoadQueue::queuedDecodeCountsAsLoading()
{
	// While its decoding waits for a free loader thread, a texture has neither a loader nor a network
	// reply, but it is still loading: HiPS evicts the loading tiles that left the view (see HipsSurvey).
	const StelTextureSP tex(new StelTexture);
	QVERIFY(!tex->isLoading());
	tex->decodeQueued = true;
	QVERIFY(tex->isLoading());
	tex->decodeQueued = false;
	QVERIFY(!tex->isLoading());
}

void TestStelTextureLoadQueue::releaseWithoutManagerSkipsDeletion()
{
	QVERIFY(!StelTexture::textureMgr);
	StelTextureSP tex(new StelTexture);
	tex->id = 42;
	tex->glSize = 1024;
	tex.clear();
	unsigned int bytes = 0;
	QVERIFY(StelTextureMgr::takePendingTextures(bytes).isEmpty());
	QCOMPARE(bytes, 0u);
}

void TestStelTextureLoadQueue::deletionWithoutContextIsQueued()
{
	QVERIFY(QOpenGLContext::currentContext() == nullptr);
	StelTextureMgr::deleteTexture(42, 1024);
	unsigned int bytes = 0;
	QCOMPARE(StelTextureMgr::takePendingTextures(bytes), QVector<GLuint>{42});
	QCOMPARE(bytes, 1024u);
}

void TestStelTextureLoadQueue::workerDeletionIsQueued()
{
	std::thread worker([]() { StelTextureMgr::deleteTexture(43, 512); });
	worker.join();
	unsigned int bytes = 0;
	QCOMPARE(StelTextureMgr::takePendingTextures(bytes), QVector<GLuint>{43});
	QCOMPARE(bytes, 512u);
	QVERIFY(StelTextureMgr::takePendingTextures(bytes).isEmpty());
	QCOMPARE(bytes, 0u);
}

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

#include "StelLoadingBarDebouncer.hpp"
#include "StelSkyLayer.hpp"

#include <QTimer>
#include <utility>

StelLoadingBarDebouncer::StelLoadingBarDebouncer(Clock aclock, QObject* parent)
	: QObject(parent)
	, clock(std::move(aclock))
	, pollTimer(new QTimer(this))
{
	elapsed.start();
	pollTimer->setInterval(PollIntervalMs);
	connect(pollTimer, &QTimer::timeout, this, &StelLoadingBarDebouncer::poll);
}

void StelLoadingBarDebouncer::track(const StelSkyLayer* layer)
{
	connect(layer, &StelSkyLayer::loadingStateChanged, this, &StelLoadingBarDebouncer::setLoading);
	connect(layer, &StelSkyLayer::percentLoadedChanged, this, &StelLoadingBarDebouncer::setPercent);
}

qint64 StelLoadingBarDebouncer::now() const
{
	return clock ? clock() : elapsed.elapsed();
}

void StelLoadingBarDebouncer::setLoading(bool b)
{
	if (b == loading)
		return;
	loading = b;
	percent = -1;
	firstPercent = -1;
	dropMs = -1;
	if (loading && active)
	{
		loadStartMs = now();
		pollTimer->start();
	}
	else
		stop();
}

void StelLoadingBarDebouncer::setActive(bool b)
{
	if (b == active)
		return;
	active = b;
	if (active && loading)
	{
		// Keep the last reported percentage: the layer reports it again only once it changes.
		// But the load is timed anew: its speed before the layer was hidden says nothing about the rest of it.
		loadStartMs = now();
		firstPercent = percent;
		firstPercentMs = loadStartMs;
		lastIncreaseMs = loadStartMs;
		dropMs = -1;
		pollTimer->start();
	}
	else if (!active)
		stop();
}

void StelLoadingBarDebouncer::stop()
{
	pollTimer->stop();
	if (barShown)
	{
		barShown = false;
		emit hideBar();
	}
}

void StelLoadingBarDebouncer::setPercent(int p)
{
	if (!loading)
		return;
	if (firstPercent < 0)
	{
		firstPercent = p;
		firstPercentMs = now();
		lastIncreaseMs = firstPercentMs;
	}
	else if (p > percent)
	{
		lastIncreaseMs = now();
		dropMs = -1;
	}
	else if (p < percent)
	{
		// More tiles came into view: estimate the rest of the load from this lower percentage,
		// once it has had the time to progress from there
		firstPercent = p;
		firstPercentMs = now();
		if (dropMs < 0)
			dropMs = firstPercentMs;
	}
	percent = p;
	if (barShown)
		emit barValueChanged(p);
	else
		poll();
}

qint64 StelLoadingBarDebouncer::estimateRemainingMs() const
{
	if (!loading || percent < 0 || firstPercent < 0)
		return -1;
	const qint64 t = now();
	// A load whose progress stopped increasing may never end: the average speed since its first percentage,
	// which may have been fast, says nothing about when it resumes
	if (t - lastIncreaseMs >= StallMs)
		return -1;
	const int progress = percent - firstPercent;
	const qint64 duration = t - firstPercentMs;
	if (progress <= 0 || duration <= 0)
		return -1;
	return (100 - percent) * duration / progress;
}

bool StelLoadingBarDebouncer::shouldShow() const
{
	if (!loading || !active || barShown)
		return false;
	const qint64 t = now();
	if (t - loadStartMs < ShowDelayMs)
		return false;
	// The progress dropped and has not increased since: wait for it, as long as it would take to count as stalled.
	// Otherwise a load that is about to finish would show its bar each time more tiles come into view, e.g. while panning.
	if (dropMs >= 0 && t - dropMs < StallMs)
		return false;
	const qint64 remaining = estimateRemainingMs();
	return remaining < 0 || remaining > MinRemainingMs;
}

void StelLoadingBarDebouncer::poll()
{
	if (!shouldShow())
		return;
	barShown = true;
	pollTimer->stop();
	emit showBar(percent);
}

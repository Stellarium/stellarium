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
		// The progress reported before the layer was hidden says nothing about the rest of the load
		percent = -1;
		firstPercent = -1;
		loadStartMs = now();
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
	percent = p;
	if (firstPercent < 0)
	{
		firstPercent = p;
		firstPercentMs = now();
	}
	if (barShown)
		emit barValueChanged(p);
	else
		poll();
}

qint64 StelLoadingBarDebouncer::estimateRemainingMs() const
{
	if (!loading || percent < 0 || firstPercent < 0)
		return -1;
	const int progress = percent - firstPercent;
	const qint64 duration = now() - firstPercentMs;
	if (progress <= 0 || duration <= 0)
		return -1;
	return (100 - percent) * duration / progress;
}

bool StelLoadingBarDebouncer::shouldShow() const
{
	if (!loading || !active || barShown)
		return false;
	if (now() - loadStartMs < ShowDelayMs)
		return false;
	// A load that is already past half way will likely end soon: showing it now would only blink.
	if (percent >= MaxPercentToShow)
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

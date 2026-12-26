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

#ifndef STELLOADINGBARDEBOUNCER_HPP
#define STELLOADINGBARDEBOUNCER_HPP

#include <QObject>
#include <QElapsedTimer>
#include <functional>

class QTimer;
class StelSkyLayer;

//! Decide when the loading progress bar of a sky layer is worth showing.
//! A layer reports its loading state and progress through its loadingStateChanged() and
//! percentLoadedChanged() signals. Loads that finish quickly would make a bar appear and vanish
//! (it blinks, e.g. while panning over on-demand tiles), so the bar is shown only when all of
//! these hold at the same time:
//! - the load has lasted at least ShowDelayMs;
//! - the estimated remaining time is above MinRemainingMs, or cannot be estimated.
//! The remaining time is extrapolated linearly from the progress made since the first
//! percentage of the current load was reported, or since the percentage last dropped because
//! more tiles came into view. If the progress has not increased since then, or has not increased
//! for StallMs, there is no sign that the load is about to end, so the estimate counts as unknown
//! and does not prevent the bar. After a drop, the bar waits up to StallMs for the progress to
//! increase again, so that a load which quickly recovers does not show it.
//! Once shown, the bar stays until the load ends. A load that ends before the bar was shown never
//! shows it.
//! A layer that is not drawn reports nothing, so its load can neither progress nor end: while
//! inactive (see setActive()), the bar is hidden and never shown.
class StelLoadingBarDebouncer : public QObject
{
	Q_OBJECT

public:
	//! A monotonic clock in milliseconds. Tests inject their own clock.
	using Clock = std::function<qint64()>;

	//! Minimum duration of a load before its bar may appear.
	static constexpr qint64 ShowDelayMs = 500;
	//! The bar may appear only if the estimated remaining time is above this.
	static constexpr qint64 MinRemainingMs = 2000;
	//! A load whose progress has not increased for this long counts as stalled: its remaining time is unknown.
	static constexpr qint64 StallMs = 1000;
	//! How often the conditions are re-checked while a load runs and the bar is hidden.
	static constexpr int PollIntervalMs = 100;

	//! @param clock the clock to use, or an empty function for a QElapsedTimer.
	explicit StelLoadingBarDebouncer(Clock clock = Clock(), QObject* parent = nullptr);

	//! Connect the loading signals of a layer to this object.
	void track(const StelSkyLayer* layer);

	bool isLoading() const {return loading;}
	bool isBarShown() const {return barShown;}
	bool isActive() const {return active;}
	//! The last reported percentage of the current load, or -1 if none was reported.
	int getPercent() const {return percent;}
	//! The estimated remaining time of the current load in ms, or -1 if it cannot be estimated.
	qint64 estimateRemainingMs() const;

public slots:
	//! Called when the load starts (true) or ends (false).
	void setLoading(bool b);
	//! Called when the progress of the current load changes.
	void setPercent(int p);
	//! Show the bar if the conditions are now met. Called by an internal timer.
	void poll();
	//! Set whether the layer is drawn, and so reports its progress. When it becomes inactive,
	//! the bar is hidden. When it becomes active again during a load, the load is timed anew,
	//! from the last reported percentage.
	void setActive(bool b);

signals:
	//! Emitted when the bar should appear, with the current progress (-1 if unknown).
	void showBar(int percent);
	//! Emitted when the progress of a shown bar changes.
	void barValueChanged(int percent);
	//! Emitted when a shown bar should disappear.
	void hideBar();

private:
	qint64 now() const;
	bool shouldShow() const;
	//! Stop polling and hide the bar if shown.
	void stop();

	Clock clock;
	QElapsedTimer elapsed;
	QTimer* pollTimer;
	bool loading = false;
	bool barShown = false;
	bool active = true;
	qint64 loadStartMs = 0;
	int percent = -1;
	//! The percentage from which the remaining time is extrapolated, and when it was reported.
	int firstPercent = -1;
	qint64 firstPercentMs = 0;
	//! When the percentage last increased, or the current load was first or again timed.
	qint64 lastIncreaseMs = 0;
	//! When the percentage first dropped since it last increased, or -1.
	qint64 dropMs = -1;
};

#endif // STELLOADINGBARDEBOUNCER_HPP

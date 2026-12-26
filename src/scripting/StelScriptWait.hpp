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

#ifndef STELSCRIPTWAIT_HPP
#define STELSCRIPTWAIT_HPP

#include <QEventLoop>
#include <QTimer>

//! Keep the GUI responsive while a script waits. Keypress waits use the
//! inherited exec() directly and are unaffected by the timer controls.
class StelScriptWait : public QEventLoop
{
	Q_OBJECT

public:
	explicit StelScriptWait(QObject* parent=nullptr) : QEventLoop(parent)
	{
		timer.setSingleShot(true);
		timer.setTimerType(Qt::PreciseTimer);
		connect(&timer, &QTimer::timeout, this, &QEventLoop::quit);
	}

	int execTimed(int milliseconds)
	{
		timer.start(milliseconds);
		return run();
	}

	int execPaused()
	{
		remaining = 0;
		// Deliver the notification inside exec() so a slot can stop the wait.
		QTimer notify;
		notify.setSingleShot(true);
		connect(&notify, &QTimer::timeout, this, &StelScriptWait::paused);
		notify.start(0);
		return run();
	}

	void pause()
	{
		if (!timer.isActive())
			return;
		remaining = timer.remainingTime();
		timer.stop();
		emit paused();
	}

	void resume()
	{
		if (remaining < 0)
			return;
		timer.start(remaining);
		remaining = -1;
	}

signals:
	void paused();

private:
	int run()
	{
		const int result = exec();
		// Stop can interrupt either kind of wait. Never let the previous
		// timeout or a delayed resume release the next wait.
		timer.stop();
		remaining = -1;
		return result;
	}

	QTimer timer;
	int remaining = -1;
};

#endif // STELSCRIPTWAIT_HPP

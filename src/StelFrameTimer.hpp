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

#ifndef STELFRAMETIMER_HPP
#define STELFRAMETIMER_HPP

#include <QTimer>

//! Schedule sky updates independently of whether the previous paint completed.
class StelFrameTimer : public QTimer
{
	Q_OBJECT
public:
	explicit StelFrameTimer(QObject* parent = nullptr) : QTimer(parent)
	{
		setTimerType(Qt::PreciseTimer);
		// QWidget::update() coalesces requests. If a surface disappears before
		// paint(), waiting for a draw completion would block every future frame.
		connect(this, &QTimer::timeout, this, &StelFrameTimer::frameRequested);
	}

	//! Android can resume its activity before the new surface is exposed.
	void sync(bool exposed, Qt::ApplicationState state = Qt::ApplicationActive)
	{
		if (!exposed || state == Qt::ApplicationHidden || state == Qt::ApplicationSuspended)
		{
			stop();
		}
		else if (!isActive())
		{
			emit resumed();
			start();
			emit frameRequested();
		}
	}

signals:
	//! Reset the animation clock before the first frame after a pause.
	void resumed();
	//! Request a repaint on resume and on every subsequent timer tick.
	void frameRequested();
};

#endif // STELFRAMETIMER_HPP

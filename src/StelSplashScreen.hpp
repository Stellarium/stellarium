/*
 * Copyright (C) 2019 Ruslan Kabatsayev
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

#ifndef STELLARIUM_SPLASH_SCREEN_HPP
#define STELLARIUM_SPLASH_SCREEN_HPP

#include <memory>
#include <QThread>
#include <QApplication>
#include <QColor>
#include <QPixmap>
#include <QWidget>

class SplashTextHolder;
struct SplashScreenTextHorizMetrics
{
	int shift;
	int width;
};
class SplashScreen
{
	class SplashScreenWidget : public QWidget
	{
		QPixmap makePixmap(double sizeRatio);
	public:
		SplashScreenWidget(double sizeRatio);
		//! Show the pixmap at its own size, centred on the primary screen.
		void setPixmap(const QPixmap& pixmap);
		//! Draw a message over the pixmap and repaint at once.
		void showMessage(const QString& message, int alignment, const QColor& color);
		void clearMessage();
		void ensureFirstPaint() const
		{
			while(!painted)
			{
				QThread::msleep(1);
				qApp->processEvents();
			}
		}

	protected:
		void paintEvent(QPaintEvent*) override;

	private:
		std::unique_ptr<SplashTextHolder> textHolder;
		QPixmap pixmap;
		QString message;
		int messageAlignment = Qt::AlignLeft;
		QColor messageColor = Qt::black;
		QFont splashFont;
		QFont titleFont;
		QFont subtitleFont;
		QFont versionFont;
		double sizeRatio = 1;
		bool painted=false;
		SplashScreenTextHorizMetrics titleHM;
		SplashScreenTextHorizMetrics subtitleHM;
		SplashScreenTextHorizMetrics versionHM;
	};

	static SplashScreenWidget* instance;

public:
	static void present(double sizeRatio);
	static void finish();
	static void showMessage(QString const& message);
	static void clearMessage();
};

#endif

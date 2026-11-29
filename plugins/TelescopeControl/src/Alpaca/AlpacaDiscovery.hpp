/*
 * Stellarium Telescope Control plug-in: ASCOM Alpaca discovery
 * Copyright (C) 2026 r0msmith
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

#ifndef ALPACADISCOVERY_HPP
#define ALPACADISCOVERY_HPP

#include <QList>
#include <QObject>
#include <QSet>
#include <QString>

class QNetworkAccessManager;
class QUdpSocket;

//! Finds Alpaca servers with the UDP discovery protocol (port 32227) and
//! lists their telescopes through the management API.
//! Note that discovery broadcasts do not cross subnets or VLANs; servers
//! elsewhere must be entered manually.
class AlpacaDiscovery : public QObject
{
	Q_OBJECT

public:
	struct Telescope
	{
		QString host;
		int port = 0;
		int deviceNumber = 0;
		QString name;
	};

	explicit AlpacaDiscovery(QObject* parent = nullptr);

	//! Start a discovery round. finished() is emitted after about timeoutMs
	//! plus the time needed to query the servers that answered.
	void discover(int timeoutMs = 2000);

	static constexpr quint16 DISCOVERY_PORT = 32227;

signals:
	void finished(const QList<AlpacaDiscovery::Telescope>& telescopes);

private:
	void readDatagrams();
	void queryServers();

	QUdpSocket* mSocket;
	QNetworkAccessManager* mNam;
	QSet<QString> mServers; //!< "host:port"
	QList<Telescope> mResults;
	int mPendingQueries = 0;
	bool mRunning = false;
};

#endif // ALPACADISCOVERY_HPP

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

#include "AlpacaDiscovery.hpp"
#include "common/TelescopeLogging.hpp"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkInterface>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <QUdpSocket>
#include <algorithm>
#include <tuple>

AlpacaDiscovery::AlpacaDiscovery(QObject* parent)
	: QObject(parent)
	, mSocket(new QUdpSocket(this))
	, mNam(new QNetworkAccessManager(this))
{
	connect(mSocket, &QUdpSocket::readyRead, this, &AlpacaDiscovery::readDatagrams);
}

void AlpacaDiscovery::discover(int timeoutMs)
{
	if (mRunning)
		return;
	mRunning = true;
	mServers.clear();
	mResults.clear();

	if (mSocket->state() != QAbstractSocket::BoundState)
		mSocket->bind(QHostAddress(QHostAddress::AnyIPv4), 0); // explicit QHostAddress: the bare enum is ambiguous on Qt 5

	const QByteArray probe("alpacadiscovery1");
	QList<QHostAddress> targets{QHostAddress::Broadcast, QHostAddress::LocalHost};
	const QList<QNetworkInterface> interfaces = QNetworkInterface::allInterfaces();
	for (const QNetworkInterface& iface : interfaces)
	{
		if (!(iface.flags() & QNetworkInterface::IsUp) || !(iface.flags() & QNetworkInterface::CanBroadcast))
			continue;
		const QList<QNetworkAddressEntry> entries = iface.addressEntries();
		for (const QNetworkAddressEntry& entry : entries)
			if (entry.ip().protocol() == QAbstractSocket::IPv4Protocol && !entry.broadcast().isNull())
				targets.append(entry.broadcast());
	}
	for (const QHostAddress& target : std::as_const(targets))
		mSocket->writeDatagram(probe, target, DISCOVERY_PORT);

	QTimer::singleShot(timeoutMs, this, &AlpacaDiscovery::queryServers);
}

void AlpacaDiscovery::readDatagrams()
{
	while (mSocket->hasPendingDatagrams())
	{
		QByteArray data(int(mSocket->pendingDatagramSize()), Qt::Uninitialized);
		QHostAddress sender;
		mSocket->readDatagram(data.data(), data.size(), &sender);
		const int port = QJsonDocument::fromJson(data).object().value(QStringLiteral("AlpacaPort")).toInt();
		if (port <= 0 || port > 65535)
			continue;
		bool ok = false;
		const QHostAddress v4(sender.toIPv4Address(&ok));
		mServers.insert(QStringLiteral("%1:%2").arg((ok ? v4 : sender).toString()).arg(port));
	}
}

void AlpacaDiscovery::queryServers()
{
	if (mServers.isEmpty())
	{
		mRunning = false;
		emit finished(mResults);
		return;
	}
	mPendingQueries = int(mServers.size());
	for (const QString& server : std::as_const(mServers))
	{
		const QString host = server.section(':', 0, -2);
		const int port = server.section(':', -1).toInt();
		QNetworkRequest request(QUrl(QStringLiteral("http://%1:%2/management/v1/configureddevices").arg(host).arg(port)));
		QNetworkReply* reply = mNam->get(request);
		QTimer::singleShot(5000, reply, &QNetworkReply::abort); // not setTransferTimeout(): that needs Qt 5.15
		connect(reply, &QNetworkReply::finished, this, [this, reply, host, port]() {
			reply->deleteLater();
			if (reply->error() == QNetworkReply::NoError)
			{
				const QJsonArray devices = QJsonDocument::fromJson(reply->readAll()).object().value(QStringLiteral("Value")).toArray();
				for (const QJsonValue& d : devices)
				{
					const QJsonObject o = d.toObject();
					if (o.value(QStringLiteral("DeviceType")).toString().compare(QStringLiteral("Telescope"), Qt::CaseInsensitive) != 0)
						continue;
					mResults.append({host, port, o.value(QStringLiteral("DeviceNumber")).toInt(),
					                 o.value(QStringLiteral("DeviceName")).toString()});
				}
			}
			else
				qCWarning(Telescopes) << "Alpaca discovery: could not list devices on" << host << port << reply->errorString();
			if (--mPendingQueries == 0)
			{
				std::sort(mResults.begin(), mResults.end(), [](const Telescope& a, const Telescope& b) {
					return std::tie(a.host, a.port, a.deviceNumber) < std::tie(b.host, b.port, b.deviceNumber);
				});
				mRunning = false;
				emit finished(mResults);
			}
		});
	}
}

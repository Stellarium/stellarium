/*
 * Stellarium Telescope Control plug-in: minimal fake Alpaca telescope for tests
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

#ifndef FAKEALPACASERVER_HPP
#define FAKEALPACASERVER_HPP

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>
#include <QVariantMap>

//! Serves /api/v1/telescope/0/<member> from a property map, one request per connection.
class FakeAlpacaServer : public QTcpServer
{
	Q_OBJECT
public:
	struct Request { QString method; QString member; QUrlQuery params; };

	QVariantMap props;
	bool deviceState = true;
	QString failMember; //!< PUT to this member fails like the AM5 refusing a cross-meridian sync
	bool unreachable = false; //!< answer every request with HTTP 503 (hub down or restarting)
	bool answersWhileDisconnected = false; //!< like OmniSim: no NotConnected errors, full DeviceState
	int responseDelayMs = 0;
	QList<Request> requests;
	QList<QPair<double, double>> slews;
	QList<QPair<double, double>> syncs;
	int aborts = 0;

	explicit FakeAlpacaServer(QObject* parent = nullptr) : QTcpServer(parent)
	{
		props = {
			{"connected", true}, {"name", "Fake AM5"}, {"equatorialsystem", 1}, {"doesrefraction", false},
			{"canslewasync", true}, {"cansync", true}, {"cansettracking", true}, {"interfaceversion", 4},
			{"rightascension", 5.5}, {"declination", -5.25}, {"tracking", false}, {"atpark", false}, {"slewing", false},
		};
		connect(this, &QTcpServer::newConnection, this, &FakeAlpacaServer::onNewConnection);
		listen(QHostAddress::LocalHost, 0);
	}

	int count(const QString& method, const QString& member) const
	{
		int n = 0;
		for (const auto& r : requests)
			if (r.method == method && r.member == member)
				++n;
		return n;
	}

private:
	void onNewConnection()
	{
		while (QTcpSocket* s = nextPendingConnection())
		{
			auto* buffer = new QByteArray;
			connect(s, &QTcpSocket::readyRead, this, [this, s, buffer]() {
				buffer->append(s->readAll());
				const int headerEnd = buffer->indexOf("\r\n\r\n");
				if (headerEnd < 0)
					return;
				const QByteArray head = buffer->left(headerEnd);
				int contentLength = 0;
				for (const QByteArray& line : head.split('\n'))
					if (line.toLower().startsWith("content-length:"))
						contentLength = line.mid(15).trimmed().toInt();
				if (buffer->size() < headerEnd + 4 + contentLength)
					return;
				const QList<QByteArray> requestLine = head.split('\n').first().trimmed().split(' ');
				const QByteArray body = buffer->mid(headerEnd + 4, contentLength);
				delete buffer;
				disconnect(s, &QTcpSocket::readyRead, this, nullptr);
				const QString method = QString::fromLatin1(requestLine.value(0));
				const QUrl url(QString::fromLatin1(requestLine.value(1)));
				QUrlQuery params(method == QLatin1String("GET") ? url.query() : QString::fromUtf8(body));
				const QString member = url.path().section('/', -1).toLower();
				requests.append({method, member, params});
				const QByteArray reply = handle(method, member, params);
				QPointer<QTcpSocket> sock(s);
				QTimer::singleShot(responseDelayMs, this, [sock, reply]() {
					if (!sock) return;
					sock->write(reply);
					sock->disconnectFromHost();
				});
			});
			connect(s, &QTcpSocket::disconnected, s, &QObject::deleteLater);
		}
	}

	static QByteArray respond(const QJsonValue& value, int error = 0, const QString& message = QString())
	{
		QJsonObject o{{"Value", value}, {"ErrorNumber", error}, {"ErrorMessage", message},
		              {"ClientTransactionID", 0}, {"ServerTransactionID", 0}};
		const QByteArray json = QJsonDocument(o).toJson(QJsonDocument::Compact);
		return "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nConnection: close\r\nContent-Length: "
		       + QByteArray::number(json.size()) + "\r\n\r\n" + json;
	}

	QByteArray handle(const QString& method, const QString& member, const QUrlQuery& p)
	{
		if (unreachable)
			return "HTTP/1.1 503 Service Unavailable\r\nConnection: close\r\nContent-Length: 0\r\n\r\n";
		// Like AlpacaBridge: with the device disconnected, operations fail with NotConnected (0x407)
		// and DeviceState carries no position.
		static const QStringList alwaysAnswered{"connected", "name", "interfaceversion", "devicestate"};
		if (!isConnected() && !answersWhileDisconnected && !alwaysAnswered.contains(member))
			return respond(QJsonValue(), 0x407, "Device not connected");
		return method == QLatin1String("GET") ? handleGet(member) : handlePut(member, p);
	}

	bool isConnected() const { return props.value("connected").toBool(); }

	QByteArray handleGet(const QString& member) const
	{
		if (member == QLatin1String("devicestate"))
			return deviceStateResponse();
		if (props.contains(member))
			return respond(QJsonValue::fromVariant(props.value(member)));
		return respond(QJsonValue(), 0x400, "not implemented");
	}

	QByteArray deviceStateResponse() const
	{
		if (!deviceState)
			return respond(QJsonValue(), 0x400, "not implemented");
		const QStringList names = (isConnected() || answersWhileDisconnected)
			? QStringList{"RightAscension", "Declination", "Slewing", "Tracking", "AtPark"}
			: QStringList{"Slewing", "AtPark"};
		QJsonArray a;
		for (const QString& k : names)
			a.append(QJsonObject{{"Name", k}, {"Value", QJsonValue::fromVariant(props.value(k.toLower()))}});
		return respond(a);
	}

	static QPair<double, double> coordinates(const QUrlQuery& p)
	{
		return {p.queryItemValue("RightAscension").toDouble(), p.queryItemValue("Declination").toDouble()};
	}

	QByteArray handlePut(const QString& member, const QUrlQuery& p)
	{
		if (member == failMember)
			return respond(QJsonValue(), 0x500, ":SMMC failed with mount error e9 (sync coordinates are on opposite sides of meridian)");
		auto flag = [&](const char* key) { return p.queryItemValue(key).compare("true", Qt::CaseInsensitive) == 0; };
		if (member == QLatin1String("connected"))
			props["connected"] = flag("Connected");
		else if (member == QLatin1String("tracking"))
			props["tracking"] = flag("Tracking");
		else if (member == QLatin1String("slewtocoordinatesasync"))
		{
			if (!props.value("tracking").toBool())
				return respond(QJsonValue(), 0x40B, "tracking must be on");
			slews.append(coordinates(p));
		}
		else if (member == QLatin1String("synctocoordinates"))
			syncs.append(coordinates(p));
		else if (member == QLatin1String("abortslew"))
			++aborts;
		else
			return respond(QJsonValue(), 0x400, "not implemented");
		return respond(QJsonValue());
	}
};

#endif // FAKEALPACASERVER_HPP

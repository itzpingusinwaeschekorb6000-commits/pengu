#pragma once

// A tiny HTTP/1.1 server on localhost that stands in for Supabase in the
// account tests: it records every request and answers with the handler.

#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTcpServer>
#include <QTcpSocket>
#include <functional>
#include <memory>

class FakeServer : public QTcpServer {
public:
    struct Request {
        QString method, path;
        QHash<QString, QString> headers;  // lowercase names
        QByteArray body;
        QJsonObject json() const { return QJsonDocument::fromJson(body).object(); }
    };
    struct Reply {
        int status = 200;
        QByteArray body = "{}";
    };

    QList<Request> requests;
    std::function<Reply(const Request &)> handler = [](const Request &) { return Reply{}; };

    FakeServer() {
        listen(QHostAddress::LocalHost);
        connect(this, &QTcpServer::newConnection, this, [this] {
            while (QTcpSocket *socket = nextPendingConnection())
                serve(socket);
        });
    }

    QString url() const { return QString("http://127.0.0.1:%1").arg(serverPort()); }
    QStringList paths() const {
        QStringList list;
        for (const auto &r : requests)
            list << r.path;
        return list;
    }

private:
    void serve(QTcpSocket *socket) {
        auto buffer = std::make_shared<QByteArray>();
        connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
        connect(socket, &QTcpSocket::readyRead, socket, [this, socket, buffer] {
            buffer->append(socket->readAll());
            // Several requests may arrive on one kept-alive connection.
            for (;;) {
                const qsizetype end = buffer->indexOf("\r\n\r\n");
                if (end < 0)
                    return;
                const QList<QByteArray> lines = buffer->left(end).split('\n');
                Request request;
                const QList<QByteArray> first = lines.value(0).trimmed().split(' ');
                request.method = QString::fromLatin1(first.value(0));
                request.path = QString::fromLatin1(first.value(1));
                for (qsizetype i = 1; i < lines.size(); ++i) {
                    const QByteArray line = lines[i].trimmed();
                    const qsizetype colon = line.indexOf(':');
                    if (colon > 0)
                        request.headers.insert(QString::fromLatin1(line.left(colon)).toLower(),
                                               QString::fromLatin1(line.mid(colon + 1).trimmed()));
                }
                const qsizetype length = request.headers.value("content-length").toLongLong();
                if (buffer->size() < end + 4 + length)
                    return;
                request.body = buffer->mid(end + 4, length);
                buffer->remove(0, end + 4 + length);
                requests << request;
                const Reply reply = handler(request);
                QByteArray response = "HTTP/1.1 " + QByteArray::number(reply.status) + " Fake\r\n";
                response += "Content-Type: application/json\r\n";
                response += "Content-Length: " + QByteArray::number(reply.body.size()) + "\r\n";
                response += "Connection: keep-alive\r\n\r\n";
                response += reply.body;
                socket->write(response);
            }
        });
    }
};

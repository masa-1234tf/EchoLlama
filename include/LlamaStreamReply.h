#pragma once
#include <QObject>
#include <QByteArray>

class LlamaStreamReply : public QObject
{
    Q_OBJECT
public:
    explicit LlamaStreamReply(QObject* parent = nullptr) : QObject(parent) {}

    void appendData(const QByteArray& data) {
        m_buffer.append(data);
        emit readyRead();
    }

    QByteArray readAll() {
        QByteArray out = m_buffer;
        m_buffer.clear();
        return out;
    }

    void finish() { emit finished(); }

signals:
    void readyRead();
    void finished();

private:
    QByteArray m_buffer;
};
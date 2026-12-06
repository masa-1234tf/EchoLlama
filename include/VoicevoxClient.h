#ifndef VOICEVOXCLIENT_H
#define VOICEVOXCLIENT_H

#include <QObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QList>
#include <QString>
#include <QUrl>
#include <QQueue>
#include <QBuffer>
#include <memory>

class QAudioSink;

class VoicevoxClient : public QObject
{
    Q_OBJECT
public:
    static bool ensureEngineRunning();

    struct SpeakerStyle {
        QString speakerName;
        QString styleName;
        int styleId;
    };

    explicit VoicevoxClient(QObject* parent = nullptr);
    ~VoicevoxClient();

    QList<SpeakerStyle> listSpeakers(int timeoutMs = 5000);

    // ���P�ʂŃL���[�ɒǉ��B���� �������Đ� �����B
    void speak(const QString& text, int speakerId = 1);

    // �u�������͗��Ȃ��v�ʒm�B�S�L���[������� speakFinished ��1�񔭉΁B
    void finishInput();

    // �� �ǉ�: VOICEVOX�G���W�� + �I�[�f�B�I�f�o�C�X�̃E�H�[���A�b�v
    void warmup(int timeoutMs = 5000);

signals:
    void speakStarted();
    void speakFinished();
    void speakError(const QString& error);

private:
    struct TextItem {
        QString text;
        int speakerId;
    };

    void startSynthesis(const TextItem& item);
    void startPlayback(const QByteArray& wavData);
    void onPlaybackEnded();
    void pump();
    void maybeEmitFinished();

    QNetworkAccessManager* m_manager;
    QAudioSink* m_audioSink = nullptr;
    QBuffer                m_audioBuffer;   // �� QMediaPlayer/tempFile ��u��

    QQueue<TextItem>   m_textQueue;   // �����҂�
    QQueue<QByteArray> m_wavQueue;    // �Đ��҂�

    bool m_synthesizing = false;
    bool m_playing = false;
    bool m_inputFinished = false;
    bool m_sessionActive = false;

    const QUrl m_baseUrl{ "http://127.0.0.1:50021" };
};

#endif // VOICEVOXCLIENT_H
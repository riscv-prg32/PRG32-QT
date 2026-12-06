#pragma once

#include "SaveStore.h"
#include <QByteArray>
#include <QElapsedTimer>
#include <QObject>
#include <QPointer>
#include <QTcpServer>
#include <QTimer>

class AppController;
class QTcpSocket;

class IoProtocolServer : public QObject {
    Q_OBJECT

  public:
    explicit IoProtocolServer(AppController* controller, QObject* parent = nullptr);
    quint16 port() const {
        return server_.serverPort();
    }

  private:
    void process(QTcpSocket* socket, QByteArray& buffer);
    void handle(QTcpSocket* socket, quint8 type, quint16 flags, quint32 requestId, const QByteArray& payload);
    void handleKey(QTcpSocket* socket, quint32 requestId, const QByteArray& payload);
    /** TYPE (0x12): queue up to 32 characters for prg32_read_key(), whole or refused. */
    void handleType(QTcpSocket* socket, quint32 requestId, const QByteArray& payload);
    /** SAVE_LIST (0x0C): one page of the stored saves that fits in a firmware frame. */
    void handleSaveList(QTcpSocket* socket, quint32 requestId, const QByteArray& payload);
    /** SAVE_EXPORT (0x0D): one SAVE_DATA piece of a stored container. */
    void handleSaveExport(QTcpSocket* socket, quint32 requestId, const QByteArray& payload);
    /** SAVE_IMPORT (0x0E): collect a container in chunks and store it after the last one. */
    void handleSaveImport(QTcpSocket* socket, quint16 flags, quint32 requestId, const QByteArray& payload);
    /** SAVE_DELETE (0x0F): delete one save; "deleted" is false when there was none. */
    void handleSaveDelete(QTcpSocket* socket, quint32 requestId, const QByteArray& payload);
    /** The SAVE_IMPORT progress reply, with the stored save after the last chunk. */
    void sendImportProgress(QTcpSocket* socket, quint32 requestId);
    /** Forget an unfinished or finished save import. */
    void resetSaveImport();
    void send(QTcpSocket* socket, quint8 type, quint16 flags, quint32 requestId, const QByteArray& payload);
    void status(QTcpSocket* socket, quint32 requestId, bool ok, const QString& message);
    /** End the active upload unfinished, as the firmware's upload_fail() does, and show why. */
    void abandonUpload(const QString& reason);

    /** Cancels an upload that receives no frame for the firmware's PROTOCOL_UPLOAD_IDLE_MS. */
    QTimer uploadIdle_;
    /** The connection that began the active upload; its disconnection abandons the upload. */
    QPointer<QTcpSocket> uploadSocket_;

    QTcpServer server_;
    AppController* controller_;
    QByteArray upload_;
    QString uploadName_;
    QString uploadCommand_;
    int uploadSlot_ = -1;
    quint32 uploadSize_ = 0;
    quint32 uploadCrc_ = 0;

    /** The save import in progress: g_save_import in the firmware's prg32_usb_protocol.c. */
    struct PendingSaveImport {
        QByteArray buffer;
        quint32 total = 0;
        quint32 lastChunkCrc = 0;
        bool active = false;
        bool done = false;
        prg32::SaveEntry stored;
    };
    PendingSaveImport saveImport_;
    /** Abandons a save import whose chunks stop for the firmware's PROTOCOL_SAVE_IMPORT_IDLE_MS. */
    QTimer saveImportIdle_;
    /** Started with the listener: HELLO `runtime.uptime_ms`. */
    QElapsedTimer started_;
};

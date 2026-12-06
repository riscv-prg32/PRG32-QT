#include "IoProtocolServer.h"
#include "AppController.h"
#include "InputButtons.h"
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTcpSocket>
#include <QTimer>
#include <QtEndian>
#include <cstring>

namespace {
constexpr char Magic[] = {'P', 'R', 'G', '3', '2', 'I', 'O', '\0'};
constexpr int HeaderSize = 24;
constexpr quint8 Version = 1;
constexpr int MaximumPayload = 16 * 1024;
constexpr int MaximumChunk = 4 * 1024;
/** One firmware cartridge slot and execution window. */
constexpr int MaximumCartridgeBytes = 128 * 1024;
/** PROTOCOL_UPLOAD_IDLE_MS in prg32_usb_protocol.c: an upload silent this long is cancelled. */
constexpr int UploadIdleMs = 10000;
/** PROTOCOL_SAVE_IMPORT_IDLE_MS: a save import silent this long is abandoned. */
constexpr int SaveImportIdleMs = 10000;
/** PROTOCOL_SAVE_CHUNK: container bytes in one SAVE_DATA piece. */
constexpr quint32 SaveChunk = 960;
/** PROTOCOL_SAVE_LIST_MAX: the firmware's 1024-byte transmit frame less 64 bytes of margin. */
constexpr int SaveListMaximumJson = 1024 - 64;
/** PRG32_TYPE_MAX_CHARS: characters one TYPE message may queue. */
constexpr int MaximumTypeChars = 32;
/** Header flag bit 0 of a reply: the final piece. */
constexpr quint16 FlagFinal = 0x0001;
/** Header flag bit 1 of a request: a resend after a lost reply. */
constexpr quint16 FlagResend = 0x0002;
constexpr int DefaultKeyHoldMs = 200;
constexpr int MaximumKeyHoldMs = 60000;
enum : quint8 {
    Hello = 1,
    UploadBegin,
    UploadData,
    UploadEnd,
    Run,
    Debug,
    PerformanceGet,
    WifiScan,
    WifiSet,
    WifiForget,
    Key,
    SaveList,
    SaveExport,
    SaveImport,
    SaveDelete,
    AudioSelftest,
    AudioStress,
    Type,
    Status = 0x80,
    ResultData = 0x81,
    SaveData = 0x82
};
quint32 crc32(const QByteArray& bytes) {
    quint32 crc = 0xffffffffu;
    for (const auto value : bytes) {
        crc ^= quint8(value);
        for (int bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ (0xedb88320u & quint32(-qint32(crc & 1u)));
    }
    return ~crc;
}
QByteArray compact(const QJsonObject& value) {
    return QJsonDocument(value).toJson(QJsonDocument::Compact);
}
/** The firmware's REMOTE_KEYS table, in the same order as HELLO `keys` on the board. */
struct KeyName {
    const char* name;
    quint32 bit;
};
constexpr KeyName KeyNames[] = {{"LEFT", prg32qt::input::Left},
                                {"RIGHT", prg32qt::input::Right},
                                {"UP", prg32qt::input::Up},
                                {"DOWN", prg32qt::input::Down},
                                {"A", prg32qt::input::A},
                                {"B", prg32qt::input::B},
                                {"START", prg32qt::input::Select},
                                {"C", prg32qt::input::C},
                                {"D", prg32qt::input::D},
                                {"L", prg32qt::input::L},
                                {"R", prg32qt::input::R}};
QJsonArray keyNames() {
    QJsonArray names;
    for (const KeyName& entry : KeyNames)
        names.append(entry.name);
    return names;
}
/** Bit of a key name, with SELECT as a second name for START; 0 when the name is unknown. */
quint32 keyBit(const QString& name) {
    if (name == "SELECT")
        return prg32qt::input::Select;
    for (const KeyName& entry : KeyNames) {
        if (name == QLatin1String(entry.name))
            return entry.bit;
    }
    return 0;
}
/** slot_from_name() in prg32_usb_protocol.c: exactly "cart0" to "cart7", otherwise -1. */
int slotFromName(const QJsonValue& value) {
    const QString name = value.toString();
    if (!value.isString() || name.size() != 5 || !name.startsWith(QLatin1String("cart")))
        return -1;
    const int slot = name.at(4).unicode() - '0';
    return slot >= 0 && slot < AppController::CartridgeSlotCount ? slot : -1;
}
/** command_is_known() in prg32_usb_protocol.c. */
bool commandIsKnown(const QString& command) {
    return command == QLatin1String("store") || command == QLatin1String("run") ||
           command == QLatin1String("debug") || command == QLatin1String("performance");
}
/** The runtime contract as a protocol host needs it: uploads here have the firmware's slot size. */
QJsonObject helloRuntime(QJsonObject runtime) {
    runtime["cart_max_size"] = MaximumCartridgeBytes;
    return runtime;
}
/** json_u32() in prg32_usb_protocol.c: a number from 0 to 4294967295. */
bool jsonU32(const QJsonObject& object, const char* name, quint32& value) {
    const QJsonValue item = object.value(QLatin1String(name));
    if (!item.isDouble() || item.toDouble() < 0 || item.toDouble() > 4294967295.0)
        return false;
    value = quint32(item.toDouble());
    return true;
}
/** save_target(): a string `app` and a numeric `slot`. */
bool saveTarget(const QJsonObject& request, std::string& app, quint32& slot) {
    if (!request.value("app").isString())
        return false;
    app = request.value("app").toString().toStdString();
    return jsonU32(request, "slot", slot);
}
/** save_error_text() in prg32_usb_protocol.c. */
QString saveErrorText(int result) {
    switch (result) {
    case prg32::SaveErrorInvalid:
        return QStringLiteral("invalid save request");
    case prg32::SaveErrorNotFound:
        return QStringLiteral("save not found");
    case prg32::SaveErrorQuota:
        return QStringLiteral("save quota exceeded");
    case prg32::SaveErrorFull:
        return QStringLiteral("save storage full");
    case prg32::SaveErrorIo:
        return QStringLiteral("save storage error");
    default:
        return QStringLiteral("save storage unavailable");
    }
}
/** add_save_entry(): the fields SAVE_LIST and SAVE_IMPORT report for one save. */
QJsonObject saveEntryJson(const prg32::SaveEntry& entry) {
    return {{"app", QString::fromStdString(entry.app)},
            {"slot", double(entry.slot)},
            {"size", double(entry.size)},
            {"schema", double(entry.schema)},
            {"sequence", double(entry.sequence)},
            {"timestamp", double(entry.timestamp)}};
}
/** prg32_input_type_char(): the key a byte types, or 0 when it cannot be typed. */
quint16 typeChar(quint8 byte) {
    constexpr quint8 FirstPrintable = 32;
    constexpr quint8 LastPrintable = 126;
    constexpr quint16 KeyBackspace = 8;
    constexpr quint16 KeyTab = 9;
    constexpr quint16 KeyEnter = 10;
    constexpr quint16 KeyEscape = 27;
    constexpr quint16 KeyDelete = 127;
    if (byte >= FirstPrintable && byte <= LastPrintable)
        return byte;
    switch (byte) {
    case '\n':
        return KeyEnter;
    case KeyBackspace:
        return KeyBackspace;
    case '\t':
        return KeyTab;
    case KeyEscape:
        return KeyEscape;
    case KeyDelete:
        return KeyDelete;
    default:
        return 0;
    }
}
} // namespace

IoProtocolServer::IoProtocolServer(AppController* controller, QObject* parent)
    : QObject(parent), controller_(controller) {
    connect(&server_, &QTcpServer::newConnection, this, [this] {
        while (auto* socket = server_.nextPendingConnection()) {
            auto* buffer = new QByteArray;
            connect(socket, &QTcpSocket::readyRead, this, [this, socket, buffer] {
                buffer->append(socket->readAll());
                process(socket, *buffer);
            });
            connect(socket, &QObject::destroyed, this, [buffer] { delete buffer; });
            // A host that goes away mid-upload must not leave KEY and RUN refused for good.
            connect(socket, &QTcpSocket::disconnected, this, [this, socket] {
                if (uploadSlot_ >= 0 && uploadSocket_ == socket)
                    abandonUpload(QStringLiteral("UPLOAD FAILED: host disconnected"));
                socket->deleteLater();
            });
        }
    });
    uploadIdle_.setSingleShot(true);
    uploadIdle_.setInterval(UploadIdleMs);
    connect(&uploadIdle_, &QTimer::timeout, this, [this] {
        if (uploadSlot_ >= 0)
            abandonUpload(QStringLiteral("UPLOAD TIMED OUT"));
    });
    saveImportIdle_.setSingleShot(true);
    saveImportIdle_.setInterval(SaveImportIdleMs);
    connect(&saveImportIdle_, &QTimer::timeout, this, [this] {
        if (saveImport_.active)
            resetSaveImport();
    });
    server_.listen(QHostAddress::LocalHost, 8081);
}

void IoProtocolServer::process(QTcpSocket* socket, QByteArray& buffer) {
    const QByteArray magic(Magic, int(sizeof(Magic)));
    while (true) {
        const int start = buffer.indexOf(magic);
        if (start < 0) {
            buffer = buffer.right(qMin(buffer.size(), magic.size() - 1));
            return;
        }
        if (start)
            buffer.remove(0, start);
        if (buffer.size() < HeaderSize)
            return;
        const auto* header = reinterpret_cast<const uchar*>(buffer.constData());
        const quint8 version = header[8], type = header[9];
        const quint16 flags = qFromLittleEndian<quint16>(header + 10);
        const quint32 requestId = qFromLittleEndian<quint32>(header + 12);
        const quint32 size = qFromLittleEndian<quint32>(header + 16);
        const quint32 checksum = qFromLittleEndian<quint32>(header + 20);
        if (version != Version || size > quint32(MaximumPayload)) {
            buffer.remove(0, 1);
            continue;
        }
        if (buffer.size() < HeaderSize + int(size))
            return;
        const QByteArray payload = buffer.mid(HeaderSize, int(size));
        buffer.remove(0, HeaderSize + int(size));
        if (uploadSlot_ >= 0)
            uploadIdle_.start();
        if (crc32(payload) != checksum) {
            status(socket, requestId, false, QStringLiteral("payload checksum mismatch"));
            continue;
        }
        handle(socket, type, flags, requestId, payload);
    }
}

void IoProtocolServer::handle(
    QTcpSocket* socket, quint8 type, quint16 flags, quint32 requestId, const QByteArray& payload) {
    if (type == Hello) {
        send(socket,
             Status,
             1,
             requestId,
             compact({{"ok", true},
                      {"protocol", "prg32-io-1.0"},
                      {"capabilities",
                       QJsonArray{"upload", "run", "debug", "performance", "keys", "saves", "type"}},
                      {"keys", keyNames()},
                      {"debug_supported", true},
                      {"firmware", QStringLiteral("qt-" PRG32QT_VERSION)},
                      {"target", "qt"},
                      {"slots", AppController::CartridgeSlotCount},
                      {"max_chunk", MaximumChunk},
                      {"max_payload", MaximumPayload},
                      {"runtime", helloRuntime(controller_->runtimeJson())}}));
        return;
    }
    if (type == UploadBegin) {
        // handle_upload_begin(): name, size, crc32 and a cartN slot are required; command defaults to store.
        const auto metadata = QJsonDocument::fromJson(payload).object();
        const QJsonValue command = metadata.value("command");
        const int slotNumber = slotFromName(metadata.value("slot"));
        const QString slot = metadata.value("slot").toString();
        const double size = metadata.value("size").toDouble(-1);
        const double crc = metadata.value("crc32").toDouble(-1);
        const bool commandOk =
            command.isUndefined() || (command.isString() && commandIsKnown(command.toString()));
        if (!metadata.value("name").isString() || slotNumber < 0 || size <= 0 ||
            size > MaximumCartridgeBytes || size != double(qint64(size)) || crc < 0 || crc > 4294967295.0 ||
            crc != double(qint64(crc)) || !commandOk) {
            status(socket, requestId, false, QStringLiteral("invalid upload metadata"));
            return;
        }
        upload_.clear();
        upload_.reserve(int(size));
        uploadName_ = metadata.value("name").toString().left(32);
        uploadCommand_ = command.toString(QStringLiteral("store"));
        uploadSlot_ = slotNumber;
        uploadSize_ = quint32(size);
        uploadCrc_ = quint32(crc);
        uploadSocket_ = socket;
        uploadIdle_.start();
        controller_->releaseRemoteKeys(controller_->remoteKeys());
        controller_->stop();
        controller_->setUploadState(true, uploadName_, slot, 0, QStringLiteral("UPLOADING..."));
        status(socket, requestId, true, QStringLiteral("upload accepted"));
        return;
    }
    if (type == UploadData) {
        // handle_upload_data(): a 4-byte offset and 1 to 4096 bytes of data.
        if (uploadSlot_ < 0) {
            status(socket, requestId, false, QStringLiteral("no upload in progress"));
            return;
        }
        if (payload.size() <= 4 || payload.size() - 4 > MaximumChunk) {
            status(socket, requestId, false, QStringLiteral("invalid upload chunk"));
            return;
        }
        const quint32 offset =
            qFromLittleEndian<quint32>(reinterpret_cast<const uchar*>(payload.constData()));
        const QByteArray data = payload.mid(4);
        // A chunk that ends where the received data ends is a resend after a lost reply: acknowledge it and
        // write nothing, as the firmware does (the final CRC still covers what was kept).
        const bool repeated = quint64(offset) + quint64(data.size()) == quint64(upload_.size());
        if (!repeated) {
            if (offset != quint32(upload_.size()) || upload_.size() + data.size() > int(uploadSize_)) {
                status(socket, requestId, false, QStringLiteral("out-of-order upload chunk"));
                return;
            }
            upload_.append(data);
        }
        controller_->setUploadState(true,
                                    uploadName_,
                                    QString("cart%1").arg(uploadSlot_),
                                    int((quint64(upload_.size()) * 100u) / uploadSize_),
                                    QStringLiteral("UPLOADING..."));
        send(socket,
             Status,
             1,
             requestId,
             compact({{"ok", true}, {"received", upload_.size()}, {"total", double(uploadSize_)}}));
        return;
    }
    if (type == UploadEnd) {
        if (uploadSlot_ < 0) {
            status(socket, requestId, false, QStringLiteral("no upload in progress"));
            return;
        }
        uploadIdle_.stop();
        uploadSocket_.clear();
        QString error;
        bool ok = quint32(upload_.size()) == uploadSize_ && crc32(upload_) == uploadCrc_;
        if (!ok)
            error = QStringLiteral("upload length or checksum mismatch");
        if (ok)
            ok = controller_->uploadSlot(uploadSlot_, upload_, error);
        if (ok && (uploadCommand_ == "run" || uploadCommand_ == "debug" || uploadCommand_ == "performance"))
            ok = controller_->selectSlot(uploadSlot_, error);
        if (ok && uploadCommand_ == "debug")
            controller_->setDebugEnabled(true);
        if (ok && uploadCommand_ != "store")
            emit controller_->playerRequested();
        controller_->setUploadState(true,
                                    uploadName_,
                                    QString("cart%1").arg(uploadSlot_),
                                    100,
                                    ok ? QStringLiteral("UPLOAD SUCCESSFUL")
                                       : QStringLiteral("UPLOAD FAILED: %1").arg(error));
        if (ok) {
            send(socket,
                 Status,
                 1,
                 requestId,
                 compact({{"ok", true},
                          {"message", "upload complete"},
                          {"name", uploadName_},
                          {"slot", QString("cart%1").arg(uploadSlot_)},
                          {"size", double(uploadSize_)},
                          {"running", uploadCommand_ != "store"}}));
        } else {
            status(socket, requestId, false, error);
        }
        uploadSlot_ = -1;
        QTimer::singleShot(1800, controller_, [controller = controller_] {
            controller->setUploadState(false, {}, {}, 0, {});
        });
        return;
    }
    if (type == Run || type == Debug) {
        // handle_run(): refused during an upload, and the slot must be named exactly.
        if (uploadSlot_ >= 0) {
            status(socket, requestId, false, QStringLiteral("upload in progress"));
            return;
        }
        const int slotNumber = slotFromName(QJsonDocument::fromJson(payload).object().value("slot"));
        QString error;
        controller_->releaseRemoteKeys(controller_->remoteKeys());
        if (slotNumber < 0) {
            status(socket, requestId, false, QStringLiteral("invalid cartridge slot"));
            return;
        }
        const bool ok = controller_->selectSlot(slotNumber, error);
        if (ok && type == Debug)
            controller_->setDebugEnabled(true);
        if (ok)
            emit controller_->playerRequested();
        status(socket, requestId, ok, ok ? QStringLiteral("cartridge selected") : error);
        return;
    }
    if (type == PerformanceGet) {
        send(socket, ResultData, 1, requestId, compact(controller_->performanceJson()));
        return;
    }
    if (type == Key) {
        handleKey(socket, requestId, payload);
        return;
    }
    if (type == Type) {
        handleType(socket, requestId, payload);
        return;
    }
    if (type == SaveList) {
        handleSaveList(socket, requestId, payload);
        return;
    }
    if (type == SaveExport) {
        handleSaveExport(socket, requestId, payload);
        return;
    }
    if (type == SaveImport) {
        handleSaveImport(socket, flags, requestId, payload);
        return;
    }
    if (type == SaveDelete) {
        handleSaveDelete(socket, requestId, payload);
        return;
    }
    if (type == WifiScan || type == WifiSet || type == WifiForget) {
        status(socket, requestId, false, QStringLiteral("Wi-Fi is not available in this build"));
        return;
    }
    status(socket, requestId, false, QStringLiteral("unsupported protocol message"));
}

void IoProtocolServer::handleKey(QTcpSocket* socket, quint32 requestId, const QByteArray& payload) {
    if (uploadSlot_ >= 0) {
        status(socket, requestId, false, QStringLiteral("upload in progress"));
        return;
    }
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(payload, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        status(socket, requestId, false, QStringLiteral("invalid key request"));
        return;
    }
    const QJsonObject request = document.object();
    const QString action = request.value("action").toString(QStringLiteral("press"));
    if (action != "press" && action != "release") {
        status(socket, requestId, false, QStringLiteral("invalid key action"));
        return;
    }
    const QJsonValue keysValue = request.value("keys");
    if (!keysValue.isUndefined() && !keysValue.isArray()) {
        status(socket, requestId, false, QStringLiteral("keys must be an array"));
        return;
    }
    quint32 mask = 0;
    const QJsonArray keys = keysValue.toArray();
    for (const QJsonValue& key : keys) {
        const quint32 bit = keyBit(key.toString());
        if (bit == 0) {
            // One unknown name refuses the whole request, with no key changed.
            status(socket, requestId, false, QStringLiteral("unknown key %1").arg(key.toString()));
            return;
        }
        mask |= bit;
    }
    if (action == "release") {
        controller_->releaseRemoteKeys(keys.isEmpty() ? controller_->remoteKeys() : mask);
    } else {
        if (mask == 0) {
            status(socket, requestId, false, QStringLiteral("missing keys"));
            return;
        }
        const int holdMs =
            request.contains("hold_ms") ? request.value("hold_ms").toInt(-1) : DefaultKeyHoldMs;
        if (holdMs < 1 || holdMs > MaximumKeyHoldMs) {
            status(socket, requestId, false, QStringLiteral("invalid hold_ms"));
            return;
        }
        controller_->pressRemoteKeys(mask, holdMs);
    }
    QJsonArray active;
    const quint32 down = controller_->remoteKeys();
    for (const KeyName& entry : KeyNames) {
        if (down & entry.bit)
            active.append(entry.name);
    }
    send(socket, Status, 1, requestId, compact({{"ok", true}, {"active", active}}));
}

void IoProtocolServer::handleType(QTcpSocket* socket, quint32 requestId, const QByteArray& payload) {
    // handle_type() and prg32_type_request_apply(): every character is checked before any is queued.
    if (uploadSlot_ >= 0) {
        status(socket, requestId, false, QStringLiteral("upload in progress"));
        return;
    }
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(payload, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        status(socket, requestId, false, QStringLiteral("invalid type request"));
        return;
    }
    const QJsonValue textValue = document.object().value("text");
    const QByteArray text = textValue.toString().toUtf8();
    if (!textValue.isString() || text.isEmpty()) {
        status(socket, requestId, false, QStringLiteral("missing text"));
        return;
    }
    if (text.size() > MaximumTypeChars) {
        status(socket, requestId, false, QStringLiteral("text too long"));
        return;
    }
    std::vector<uint16_t> keys;
    keys.reserve(size_t(text.size()));
    for (const char character : text) {
        const quint8 byte = quint8(character);
        const quint16 key = typeChar(byte);
        if (key == 0) {
            status(socket,
                   requestId,
                   false,
                   QStringLiteral("cannot type character 0x%1").arg(byte, 2, 16, QLatin1Char('0')));
            return;
        }
        keys.push_back(key);
    }
    size_t pending = 0;
    if (!controller_->typeKeys(keys, pending)) {
        status(socket, requestId, false, QStringLiteral("typed keys not read yet"));
        return;
    }
    send(socket,
         Status,
         FlagFinal,
         requestId,
         compact({{"ok", true}, {"typed", int(keys.size())}, {"pending", int(pending)}}));
}

void IoProtocolServer::handleSaveList(QTcpSocket* socket, quint32 requestId, const QByteArray& payload) {
    QJsonObject request;
    quint32 start = 0;
    if (!payload.isEmpty()) {
        const QJsonDocument document = QJsonDocument::fromJson(payload);
        if (!document.isObject()) {
            status(socket, requestId, false, QStringLiteral("invalid save request"));
            return;
        }
        request = document.object();
        if (request.contains("start") && !jsonU32(request, "start", start)) {
            status(socket, requestId, false, QStringLiteral("invalid save request"));
            return;
        }
    }
    const QString filter = request.value("app").toString();
    const bool filtered = request.value("app").isString();
    prg32::SaveStore& saves = controller_->saves();
    const std::vector<prg32::SaveEntry> entries = saves.list();
    QJsonObject reply{{"ok", true},
                      {"count", double(entries.size())},
                      {"capacity", double(prg32::SaveStore::Capacity)},
                      {"used", double(saves.used())},
                      {"slots", double(prg32::SaveStore::SlotCount)},
                      {"max_size", double(prg32::SaveStore::MaxSize)},
                      {"app_quota", double(prg32::SaveStore::AppQuota)}};
    QJsonArray list;
    for (quint32 index = start; index < quint32(entries.size()); ++index) {
        const prg32::SaveEntry& entry = entries[index];
        if (filtered && filter != QString::fromStdString(entry.app))
            continue;
        list.append(saveEntryJson(entry));
        reply["saves"] = list;
        // As many saves as fit in one firmware frame; "next" names where the next page starts.
        if (compact(reply).size() > SaveListMaximumJson) {
            list.removeLast();
            reply["next"] = double(index);
            break;
        }
    }
    reply["saves"] = list;
    send(socket, Status, FlagFinal, requestId, compact(reply));
}

void IoProtocolServer::handleSaveExport(QTcpSocket* socket, quint32 requestId, const QByteArray& payload) {
    const QJsonObject request = QJsonDocument::fromJson(payload).object();
    std::string app;
    quint32 slot = 0;
    quint32 offset = 0;
    quint32 sequence = 0;
    const bool wantSequence = request.contains("sequence");
    if (!saveTarget(request, app, slot) ||
        (request.contains("offset") && !jsonU32(request, "offset", offset)) ||
        (wantSequence && !jsonU32(request, "sequence", sequence)) || !prg32::SaveStore::validAppId(app) ||
        slot >= prg32::SaveStore::SlotCount) {
        status(socket, requestId, false, QStringLiteral("invalid save request"));
        return;
    }
    const std::vector<uint8_t>* container = controller_->saves().container(app, slot);
    if (!container) {
        status(socket, requestId, false, saveErrorText(prg32::SaveErrorNotFound));
        return;
    }
    const prg32::SaveEntry entry = *controller_->saves().entry(app, slot);
    const quint32 total = quint32(container->size());
    if (offset > total) {
        status(socket, requestId, false, saveErrorText(prg32::SaveErrorInvalid));
        return;
    }
    if (wantSequence && entry.sequence != sequence) {
        status(socket, requestId, false, QStringLiteral("save changed during export"));
        return;
    }
    // SAVE_DATA: little-endian offset, total container size and sequence, then up to 960 bytes.
    const quint32 length = qMin(SaveChunk, total - offset);
    constexpr int PrefixSize = 3 * int(sizeof(quint32));
    QByteArray frame(PrefixSize, Qt::Uninitialized);
    auto* prefix = reinterpret_cast<uchar*>(frame.data());
    qToLittleEndian<quint32>(offset, prefix);
    qToLittleEndian<quint32>(total, prefix + sizeof(quint32));
    qToLittleEndian<quint32>(entry.sequence, prefix + 2 * sizeof(quint32));
    frame.append(reinterpret_cast<const char*>(container->data() + offset), int(length));
    send(socket, SaveData, offset + length == total ? FlagFinal : 0, requestId, frame);
}

void IoProtocolServer::resetSaveImport() {
    saveImportIdle_.stop();
    saveImport_ = PendingSaveImport{};
}

void IoProtocolServer::sendImportProgress(QTcpSocket* socket, quint32 requestId) {
    QJsonObject reply{
        {"ok", true}, {"received", double(saveImport_.buffer.size())}, {"total", double(saveImport_.total)}};
    if (saveImport_.done)
        reply["stored"] = saveEntryJson(saveImport_.stored);
    send(socket, Status, FlagFinal, requestId, compact(reply));
}

void IoProtocolServer::handleSaveImport(QTcpSocket* socket,
                                        quint16 flags,
                                        quint32 requestId,
                                        const QByteArray& payload) {
    // handle_save_import(): uint32 offset, then 1 to 4096 bytes of a `.prg32sav` container.
    if (payload.size() <= int(sizeof(quint32)) || payload.size() - int(sizeof(quint32)) > MaximumChunk) {
        status(socket, requestId, false, QStringLiteral("invalid save chunk"));
        return;
    }
    const quint32 offset = qFromLittleEndian<quint32>(reinterpret_cast<const uchar*>(payload.constData()));
    const QByteArray data = payload.mid(int(sizeof(quint32)));
    const quint32 chunkCrc = crc32(data);
    // A host that lost a reply resends the same chunk with FLAG_RESEND: answer it again, store nothing.
    if ((flags & FlagResend) && (saveImport_.active || saveImport_.done) &&
        quint64(offset) + quint64(data.size()) == quint64(saveImport_.buffer.size()) &&
        chunkCrc == saveImport_.lastChunkCrc) {
        if (saveImport_.active)
            saveImportIdle_.start();
        sendImportProgress(socket, requestId);
        return;
    }
    if (offset == 0) {
        resetSaveImport();
        const auto* bytes = reinterpret_cast<const uint8_t*>(data.constData());
        const char* why =
            data.size() < int(prg32::SaveStore::HeaderSize)
                ? "first save chunk must hold the 112-byte header"
                : prg32::SaveStore::checkHeader(std::span<const uint8_t>(bytes, size_t(data.size())));
        if (why) {
            status(socket, requestId, false, QString::fromLatin1(why));
            return;
        }
        // The payload length field at container offset 12.
        constexpr int LengthOffset = 12;
        const quint32 length =
            qFromLittleEndian<quint32>(reinterpret_cast<const uchar*>(data.constData()) + LengthOffset);
        saveImport_.total = prg32::SaveStore::HeaderSize + length;
        saveImport_.active = true;
    } else if (!saveImport_.active) {
        status(socket, requestId, false, QStringLiteral("no save import in progress"));
        return;
    }
    if (offset != quint32(saveImport_.buffer.size()) ||
        quint32(data.size()) > saveImport_.total - quint32(saveImport_.buffer.size())) {
        // Nothing is stored before the last chunk, so a bad chunk only ends the import.
        resetSaveImport();
        status(socket, requestId, false, QStringLiteral("out-of-order save chunk"));
        return;
    }
    saveImport_.buffer.append(data);
    saveImport_.lastChunkCrc = chunkCrc;
    saveImportIdle_.start();
    if (quint32(saveImport_.buffer.size()) < saveImport_.total) {
        sendImportProgress(socket, requestId);
        return;
    }
    saveImportIdle_.stop();
    saveImport_.active = false;
    const char* why = nullptr;
    const auto* bytes = reinterpret_cast<const uint8_t*>(saveImport_.buffer.constData());
    const int result = controller_->saves().import(
        std::span<const uint8_t>(bytes, size_t(saveImport_.buffer.size())), saveImport_.stored, why);
    if (result != 0) {
        const QString reason = why ? QString::fromLatin1(why) : saveErrorText(result);
        resetSaveImport();
        status(socket, requestId, false, reason);
        return;
    }
    saveImport_.done = true;
    sendImportProgress(socket, requestId);
}

void IoProtocolServer::handleSaveDelete(QTcpSocket* socket, quint32 requestId, const QByteArray& payload) {
    const QJsonObject request = QJsonDocument::fromJson(payload).object();
    std::string app;
    quint32 slot = 0;
    const int result = saveTarget(request, app, slot) ? controller_->saves().remove(app, slot)
                                                      : int(prg32::SaveErrorInvalid);
    if (result < 0) {
        status(socket, requestId, false, saveErrorText(result));
        return;
    }
    send(socket, Status, FlagFinal, requestId, compact({{"ok", true}, {"deleted", result == 1}}));
}

void IoProtocolServer::abandonUpload(const QString& reason) {
    uploadIdle_.stop();
    uploadSocket_.clear();
    upload_.clear();
    const QString slot = QString("cart%1").arg(uploadSlot_);
    uploadSlot_ = -1;
    controller_->setUploadState(true, uploadName_, slot, 0, reason);
    QTimer::singleShot(
        1800, controller_, [controller = controller_] { controller->setUploadState(false, {}, {}, 0, {}); });
}

void IoProtocolServer::send(
    QTcpSocket* socket, quint8 type, quint16 flags, quint32 requestId, const QByteArray& payload) {
    QByteArray frame(HeaderSize + payload.size(), Qt::Uninitialized);
    auto* header = reinterpret_cast<uchar*>(frame.data());
    std::memcpy(header, Magic, sizeof(Magic));
    header[8] = Version;
    header[9] = type;
    qToLittleEndian<quint16>(flags, header + 10);
    qToLittleEndian<quint32>(requestId, header + 12);
    qToLittleEndian<quint32>(quint32(payload.size()), header + 16);
    qToLittleEndian<quint32>(crc32(payload), header + 20);
    std::memcpy(frame.data() + HeaderSize, payload.constData(), size_t(payload.size()));
    socket->write(frame);
}
void IoProtocolServer::status(QTcpSocket* socket, quint32 requestId, bool ok, const QString& message) {
    QJsonObject response{{"ok", ok}};
    response.insert(ok ? "message" : "error", message);
    send(socket, Status, 1, requestId, compact(response));
}

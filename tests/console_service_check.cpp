// The Qt side of ABI 1.21 and 1.22 (src/qt/QtConsoleService.*): GETs, redirects, limits, Store installation
// and stored icons, against an HTTP server on the loopback interface.
// CI builds tests as Release, which defines NDEBUG; keep the checks active in every configuration.
#undef NDEBUG
#include "Cartridge.h"
#include "QtConsoleService.h"
#include "Runtime.h"
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QSettings>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <cassert>
#include <cstdio>
#include <cstring>

namespace {
/** Answers each request with the raw response its path names. */
class LoopbackServer : public QTcpServer {
  public:
    QHash<QString, QByteArray> responses;
    QStringList requests;
    QByteArray lastHeaders;
    LoopbackServer() {
        connect(this, &QTcpServer::newConnection, this, [this] {
            while (QTcpSocket* socket = nextPendingConnection()) {
                connect(socket, &QTcpSocket::readyRead, this, [this, socket] { answer(socket); });
                connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            }
        });
        const bool listening = listen(QHostAddress::LocalHost);
        assert(listening);
    }
    QString base() const {
        return QStringLiteral("http://127.0.0.1:%1").arg(serverPort());
    }

  private:
    void answer(QTcpSocket* socket) {
        const QByteArray request = socket->property("request").toByteArray() + socket->readAll();
        socket->setProperty("request", request);
        if (!request.contains("\r\n\r\n"))
            return;
        const QString path = QString::fromLatin1(request.split(' ').at(1));
        requests << path;
        lastHeaders = request;
        // A path without a response is never answered.
        if (!responses.contains(path))
            return;
        socket->write(responses.value(path));
        socket->disconnectFromHost();
    }
};
QByteArray response(const QByteArray& status, const QByteArray& body, const QByteArray& headers = {}) {
    return "HTTP/1.1 " + status +
           "\r\nConnection: close\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\n" + headers +
           "\r\n" + body;
}
/** Run the event loop until the request ends, and return its status. */
int finished(prg32::ConsoleService& service) {
    constexpr qint64 LimitMs = 15000;
    QElapsedTimer timer;
    timer.start();
    while (service.webStatus() == 0) {
        assert(timer.elapsed() < LimitMs);
        QCoreApplication::processEvents(QEventLoop::WaitForMoreEvents, 50);
    }
    return service.webStatus();
}
QByteArray body(const prg32::ConsoleService& service) {
    const std::vector<uint8_t>* bytes = service.webBody();
    assert(bytes);
    return QByteArray(reinterpret_cast<const char*>(bytes->data()), qsizetype(bytes->size()));
}
void appendWord(QByteArray& bytes, uint32_t value) {
    for (int shift = 0; shift < 32; shift += 8)
        bytes.append(char(value >> shift));
}
/** A portable package whose entry points return at once, with an ICON metadata block. */
QByteArray package(const QByteArray& icon, uint32_t requiredFeatures) {
    constexpr uint32_t ReturnInstruction = 0x00008067u; // jalr zero, 0(ra)
    prg32::CartHeaderV2 header{};
    std::memcpy(header.v1.magic, "PRG2", sizeof header.v1.magic);
    header.v1.abiMajor = 1;
    header.v1.abiMinor = prg32::Runtime::AbiMinorVersion;
    header.v1.headerSize = sizeof header;
    header.v1.flags = prg32::Cartridge::FlagAbiTable;
    header.v1.codeSize = sizeof ReturnInstruction;
    std::memcpy(header.v1.name, "icon-test", sizeof "icon-test");
    header.abiHash = prg32::Runtime::CurrentAbiHash;
    header.requiredFeatures = requiredFeatures;
    header.importModel = prg32::Cartridge::ImportModelAbiTable;
    QByteArray bytes(reinterpret_cast<const char*>(&header), sizeof header);
    appendWord(bytes, ReturnInstruction);
    // prg32_cart_meta_header_t: magic, version 1, one entry, trailer size; then type, length, data.
    constexpr uint32_t TrailerHeaderBytes = 16;
    constexpr uint32_t BlockHeaderBytes = 8;
    bytes.append("PRG32META").append(char(1)).append(char(1)).append(char(0));
    appendWord(bytes, TrailerHeaderBytes + BlockHeaderBytes + uint32_t(icon.size()));
    bytes.append("ICON");
    appendWord(bytes, uint32_t(icon.size()));
    return bytes + icon;
}
} // namespace

int main(int argc, char** argv) {
    QCoreApplication application(argc, argv);
    QTemporaryDir slotFolder;
    assert(slotFolder.isValid());
    // The default slot's setting goes to this folder, not to the user's settings.
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, slotFolder.path());
    QCoreApplication::setOrganizationName(QStringLiteral("riscv-prg32-test"));
    QCoreApplication::setApplicationName(QStringLiteral("console-service-check"));
    const auto slotPath = [&slotFolder](int slot) {
        return QDir(slotFolder.path()).filePath(QStringLiteral("cart%1.prg32").arg(slot));
    };
    const auto storeSlot = [&slotPath](int slot, const QByteArray& bytes, QString&) {
        QFile file(slotPath(slot));
        return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
    };
    LoopbackServer server;
    const std::string base = server.base().toStdString();
    QtConsoleService service(slotPath, storeSlot);

    // 1. A plain GET, and an HTTP error whose body the cartridge can read.
    server.responses["/news?q=1"] = response("200 OK", "hello", "Set-Cookie: a=b\r\n");
    assert(service.webGet(base + "/news?q=1") == 0);
    assert(service.webStatus() == 0);
    assert(finished(service) == 200 && body(service) == "hello");
    assert(*service.webUrl() == base + "/news?q=1");
    assert(server.lastHeaders.toLower().contains("user-agent: prg32\r\n"));
    server.responses["/missing"] = response("404 Not Found", "gone");
    assert(service.webGet(base + "/missing") == 0);
    assert(finished(service) == 404 && body(service) == "gone");
    assert(!server.lastHeaders.toLower().contains("cookie:"));

    // 2. Redirects: the final address keeps its query and loses its fragment; the sixth hop is refused.
    server.responses["/old"] = response("302 Found", "", "Location: /news?q=1#top\r\n");
    assert(service.webGet(base + "/old") == 0);
    assert(finished(service) == 200 && *service.webUrl() == base + "/news?q=1");
    server.responses["/loop"] = response("302 Found", "", "Location: /loop\r\n");
    server.requests.clear();
    assert(service.webGet(base + "/loop") == 0);
    assert(finished(service) == prg32::WebErrorConnect && server.requests.size() == 6);

    // 3. The body limit, exactly and one byte over, announced or not.
    const QByteArray largest(qsizetype(prg32::ConsoleService::WebBodyMax), 'x');
    server.responses["/largest"] = response("200 OK", largest);
    assert(service.webGet(base + "/largest") == 0);
    assert(finished(service) == 200 && body(service) == largest);
    server.responses["/larger"] = response("200 OK", largest + "x");
    assert(service.webGet(base + "/larger") == 0);
    assert(finished(service) == prg32::WebErrorTooLarge && body(service).isEmpty());
    server.responses["/unannounced"] = "HTTP/1.1 200 OK\r\nConnection: close\r\n\r\n" + largest + "x";
    assert(service.webGet(base + "/unannounced") == 0);
    assert(finished(service) == prg32::WebErrorTooLarge);

    // 4. An answer that breaks off, and a port where nothing listens.
    server.responses["/broken"] = "HTTP/1.1 200 OK\r\nContent-Length: 100\r\n\r\nshort";
    assert(service.webGet(base + "/broken") == 0);
    assert(finished(service) == prg32::WebErrorIo && body(service).isEmpty());
    {
        QTcpServer closed;
        const bool listening = closed.listen(QHostAddress::LocalHost);
        assert(listening);
        const std::string address = "http://127.0.0.1:" + std::to_string(closed.serverPort()) + "/";
        closed.close();
        assert(service.webGet(address) == 0);
        assert(finished(service) == prg32::WebErrorConnect);
    }

    // 5. A closed request is given up at once, and its answer never reaches the next one.
    assert(service.webGet(base + "/never-answered") == 0);
    service.webClose();
    assert(service.webGet(base + "/news?q=1") == 0);
    assert(finished(service) == 200 && body(service) == "hello");

    // 6. store:/ addresses need a Store, whose trailing slash is not doubled.
    assert(service.webGet("store:/api/games?limit=6") == 0);
    assert(finished(service) == prg32::WebErrorConnect);
    service.setStoreUrlProvider([&server] { return QUrl(server.base() + "/"); });
    server.responses["/api/games?limit=6"] = response("200 OK", "[]");
    assert(service.webGet("store:/api/games?limit=6") == 0);
    assert(finished(service) == 200 && *service.webUrl() == base + "/api/games?limit=6");

    // 7. An installation asks for the variants in turn, stores the package, and does not replace it.
    const QByteArray icon("\x89PNG-test", 9);
    const QByteArray game = package(icon, prg32::Runtime::FeatureCartIcon);
    const auto download = [](const char* id, const char* architecture) {
        return QStringLiteral("/api/games/%1/download?architecture=%2&version=1.0.0").arg(id, architecture);
    };
    server.responses[download("a.game", "qt")] = response("400 Bad Request", "{}");
    server.responses[download("a.game", "qemu")] = response("200 OK", game);
    assert(service.storedIcon(1) == nullptr);
    assert(service.storeInstall("a.game", "1.0.0", 1) == 0);
    assert(finished(service) == 200 && body(service).isEmpty() && !service.webUrl());
    assert(service.storeInstall("a.game", "1.0.0", 1) == prg32::WebErrorSlot);
    const std::vector<uint8_t>* stored = service.storedIcon(1);
    assert(stored &&
           QByteArray(reinterpret_cast<const char*>(stored->data()), qsizetype(stored->size())) == icon);
    assert(service.storedIcon(prg32::ConsoleService::SlotCount) == nullptr);

    // 8. A package this host cannot run is refused with a reason; a game the Store lacks gives its status.
    constexpr uint32_t UnknownFeature = 1u << 31;
    server.responses[download("future", "qt")] = response("200 OK", package(icon, UnknownFeature));
    assert(service.storeInstall("future", "1.0.0", 2) == 0);
    assert(finished(service) == prg32::WebErrorCartridge && body(service) == "needs unavailable features");
    assert(!QFile::exists(slotPath(2)));
    for (const char* architecture : {"qt", "qemu", "esp32c6", "ios"})
        server.responses[download("none", architecture)] = response("404 Not Found", "{}");
    assert(service.storeInstall("none", "1.0.0", 2) == 0);
    assert(finished(service) == 404 && body(service) == "404");

    // The slots' headers, for the slot calls #41-#46, follow the files.
    assert(service.storedCount() == 1 && !service.storedCartridge(0));
    const std::optional<prg32::StoredCartridge> listed = service.storedCartridge(1);
    assert(listed && listed->name == "icon-test" && listed->codeSize == 4 && listed->audioSize == 0);
    assert(listed->flags == prg32::Cartridge::FlagAbiTable);
    {
        QFile damaged(slotPath(4));
        const bool written = damaged.open(QIODevice::WriteOnly) && damaged.write("not a cartridge") > 0;
        assert(written);
    }
    assert(!service.storedCartridge(4) && service.storedCount() == 1);
    assert(service.loadedSlot() == -1);
    service.setLoadedSlot(1);
    assert(service.loadedSlot() == 1);
    // The default slot is saved for the next start, and is none once its slot is empty.
    assert(service.defaultSlot() == -1 && service.setDefaultSlot(4) == -1);
    assert(service.setDefaultSlot(1) == 0);
    {
        QtConsoleService restarted(slotPath, storeSlot);
        assert(restarted.defaultSlot() == 1);
    }
    const bool renamed = QFile::rename(slotPath(1), slotPath(5));
    assert(renamed && service.defaultSlot() == -1 && service.storedCartridge(5));
    assert(service.setDefaultSlot(-1) == 0 && service.savedDefaultSlot() == -1);

    // 9. An installation runs to its end after a close, and the next request waits for it.
    assert(service.storeInstall("a.game", "1.0.0", 3) == 0);
    service.webClose();
    int retried = service.webGet(base + "/news?q=1");
    assert(retried == prg32::WebErrorBusy);
    QElapsedTimer timer;
    timer.start();
    while (retried == prg32::WebErrorBusy && timer.elapsed() < 15000) {
        QCoreApplication::processEvents(QEventLoop::WaitForMoreEvents, 50);
        retried = service.webGet(base + "/news?q=1");
    }
    assert(retried == 0 && QFile::exists(slotPath(3)));
    assert(finished(service) == 200);
    std::puts("PRG32-QT console service checks passed");
}

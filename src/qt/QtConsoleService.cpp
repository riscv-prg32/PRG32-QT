#include "QtConsoleService.h"
#include "Cartridge.h"
#include "Runtime.h"
#include <QFile>
#include <QFileInfo>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSettings>
#include <QUrlQuery>
#include <array>
#include <span>
#include <utility>
namespace {
/** WEB_TIMEOUT_MS and WEB_MAX_REDIRECTS of prg32_web.c. */
constexpr int TimeoutMs = 8000;
constexpr int MaximumRedirects = 5;
constexpr int HttpOk = 200;
/** Where the default slot of ABI calls #44 and #45 is kept. */
constexpr const char* DefaultSlotSetting = "cartridges/defaultSlot";
/** Store variants this host runs, in StoreClient::downloadGame()'s order of preference. */
constexpr std::array<const char*, 4> Architectures = {"qt", "qemu", "esp32c6", "ios"};

std::vector<uint8_t> bytesOf(const QByteArray& data) {
    return {data.cbegin(), data.cend()};
}
std::span<const uint8_t> spanOf(const QByteArray& data) {
    return {reinterpret_cast<const uint8_t*>(data.constData()), size_t(data.size())};
}
bool isRedirect(int status) {
    return status == 301 || status == 302 || status == 303 || status == 307 || status == 308;
}
/** Why this host cannot run a package, by the loader's rules (Runtime::load()); empty when it can. */
QString refusal(const QByteArray& package) {
    std::string error;
    const auto cartridge = prg32::Cartridge::parse(spanOf(package), error);
    if (!cartridge)
        return QString::fromStdString(error);
    if (!cartridge->isPortable())
        return QStringLiteral("not a portable cartridge");
    if (!prg32::Runtime::abiHashCompatible(cartridge->abiHash()))
        return QStringLiteral("incompatible PRG32 ABI hash");
    if (cartridge->requiredFeatures() & ~prg32::Runtime::ProvidedFeatures)
        return QStringLiteral("needs unavailable features");
    return {};
}
} // namespace
QtConsoleService::QtConsoleService(SlotPath slotPath, StoreSlot storeSlot, QObject* parent)
    : QObject(parent), slotPath_(std::move(slotPath)), storeSlot_(std::move(storeSlot)) {
}
QtConsoleService::~QtConsoleService() {
    abandonGet();
}
void QtConsoleService::setStoreUrlProvider(std::function<QUrl()> provider) {
    storeUrl_ = std::move(provider);
}
QString QtConsoleService::storeBase() const {
    QString base = storeUrl_ ? storeUrl_().toString(QUrl::FullyEncoded) : QString();
    while (base.endsWith('/'))
        base.chop(1);
    return base;
}
void QtConsoleService::beginGet(const std::string& url) {
    const QString storePrefix = QStringLiteral("store:");
    QString address = QString::fromStdString(url);
    if (address.startsWith(storePrefix)) {
        const QString base = storeBase();
        if (base.isEmpty()) {
            finish(prg32::WebErrorConnect, {});
            return;
        }
        address = base + address.mid(storePrefix.size());
        if (size_t(address.size()) >= WebUrlMax) {
            finish(prg32::WebErrorUrl, {});
            return;
        }
    }
    // The address is reported as it was asked for, unless a redirect changes it.
    const QUrl requested(address);
    fetch(requested,
          qint64(WebBodyMax),
          MaximumRedirects,
          [this, address, requested](int status, const QByteArray& body, const QUrl& last) {
              const QString final = last == requested ? address : last.toString(QUrl::FullyEncoded);
              finish(status, bytesOf(body), final.toStdString());
          });
}
void QtConsoleService::abandonGet() {
    if (!reply_)
        return;
    // Disconnected first: abort() would report the end of a request that nobody waits for.
    reply_->disconnect(this);
    reply_->abort();
    reply_->deleteLater();
    reply_ = nullptr;
}
void QtConsoleService::fetch(const QUrl& url, qint64 maximumBytes, int redirectsLeft, Done done) {
    const bool http = url.scheme() == QLatin1String("http") || url.scheme() == QLatin1String("https");
    if (!url.isValid() || !http || url.host().isEmpty()) {
        done(prg32::WebErrorConnect, {}, url);
        return;
    }
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("PRG32"));
    // Without this Qt asks for gzip and unpacks it, past what Content-Length says.
    request.setRawHeader("Accept-Encoding", "identity");
    // Redirects are followed here, with the firmware's limit and its rule that any http(s) address will do.
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::AuthenticationReuseAttribute, QNetworkRequest::Manual);
    request.setTransferTimeout(TimeoutMs);
    QNetworkReply* reply = network_.get(request);
    reply_ = reply;
    const auto stopWhenTooLarge = [reply, maximumBytes] {
        const qint64 announced = reply->header(QNetworkRequest::ContentLengthHeader).toLongLong();
        if (announced > maximumBytes || reply->bytesAvailable() > maximumBytes) {
            reply->setProperty("tooLarge", true);
            reply->abort();
        }
    };
    connect(reply, &QNetworkReply::metaDataChanged, this, stopWhenTooLarge);
    connect(reply, &QNetworkReply::readyRead, this, stopWhenTooLarge);
    connect(reply,
            &QNetworkReply::finished,
            this,
            [this, reply, maximumBytes, redirectsLeft, done = std::move(done)] {
                finishFetch(reply, maximumBytes, redirectsLeft, done);
            });
}
void QtConsoleService::finishFetch(QNetworkReply* reply,
                                   qint64 maximumBytes,
                                   int redirectsLeft,
                                   const Done& done) {
    // Qt numbers failures of the connection itself below ContentAccessDenied; HTTP answers such as 404 are
    // errors to Qt above it, and results to the cartridge.
    const QNetworkReply::NetworkError error = reply->error();
    const bool transferFailed = error != QNetworkReply::NoError && error < QNetworkReply::ContentAccessDenied;
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QUrl url = reply->url();
    const QUrl target = reply->attribute(QNetworkRequest::RedirectionTargetAttribute).toUrl();
    const bool tooLarge = reply->property("tooLarge").toBool();
    const QByteArray body = reply->isOpen() ? reply->readAll() : QByteArray();
    reply->deleteLater();
    reply_ = nullptr;
    if (tooLarge) {
        done(prg32::WebErrorTooLarge, {}, url);
    } else if (status == 0) {
        done(prg32::WebErrorConnect, {}, url);
    } else if (transferFailed) {
        done(prg32::WebErrorIo, {}, url);
    } else if (isRedirect(status)) {
        if (redirectsLeft == 0 || target.isEmpty())
            done(prg32::WebErrorConnect, {}, url);
        else
            fetch(url.resolved(target).adjusted(QUrl::RemoveFragment), maximumBytes, redirectsLeft - 1, done);
    } else {
        done(status, body, url);
    }
}
bool QtConsoleService::slotEmpty(int slot) const {
    return !QFileInfo::exists(slotPath_(slot));
}
void QtConsoleService::beginInstall(const std::string& id, const std::string& version, int slot) {
    if (storeBase().isEmpty()) {
        finish(prg32::WebErrorConnect, {});
        return;
    }
    downloadGame(QString::fromStdString(id), QString::fromStdString(version), slot, 0);
}
void QtConsoleService::downloadGame(const QString& id, const QString& version, int slot, int architecture) {
    QUrl url(storeBase() + QStringLiteral("/api/games/") + id + QStringLiteral("/download"));
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("architecture"), QString::fromLatin1(Architectures[architecture]));
    query.addQueryItem(QStringLiteral("version"), version);
    url.setQuery(query);
    const qint64 maximumBytes = prg32::Cartridge::MaximumGuestBytes;
    fetch(url,
          maximumBytes,
          MaximumRedirects,
          [this, id, version, slot, architecture](int status, const QByteArray& package, const QUrl&) {
              // The Store answers 4xx for a variant it does not have: ask for the next one.
              const bool refusedVariant = status >= 400 && status < 500;
              if (refusedVariant && size_t(architecture) + 1 < Architectures.size()) {
                  downloadGame(id, version, slot, architecture + 1);
                  return;
              }
              if (status != HttpOk) {
                  finishInstall(status, status > 0 ? QString::number(status) : QStringLiteral("no answer"));
                  return;
              }
              QString reason = refusal(package);
              if (!reason.isEmpty()) {
                  finishInstall(prg32::WebErrorCartridge, reason);
                  return;
              }
              // Another host may have filled the slot over the network during the download.
              if (!slotEmpty(slot)) {
                  finishInstall(prg32::WebErrorSlot, QStringLiteral("slot is not empty"));
                  return;
              }
              if (!storeSlot_(slot, package, reason)) {
                  finishInstall(prg32::WebErrorCartridge, reason);
                  return;
              }
              finishInstall(HttpOk, {});
          });
}
void QtConsoleService::finishInstall(int status, const QString& reason) {
    finish(status, bytesOf(reason.toUtf8()));
}
const QtConsoleService::SlotFile* QtConsoleService::slotFile(int slot) {
    if (slot < 0 || slot >= SlotCount)
        return nullptr;
    const QFileInfo info(slotPath_(slot));
    if (!info.exists())
        return nullptr;
    SlotFile& cached = slotFiles_[size_t(slot)];
    if (cached.modified == info.lastModified() && cached.size == info.size())
        return &cached;
    cached = {info.lastModified(), info.size(), std::nullopt, std::nullopt};
    QFile file(info.filePath());
    if (!file.open(QIODevice::ReadOnly))
        return &cached;
    std::string error;
    const auto cartridge = prg32::Cartridge::parse(spanOf(file.readAll()), error);
    if (!cartridge)
        return &cached;
    const prg32::CartHeaderV1& header = cartridge->header();
    cached.cartridge = {
        cartridge->name(), header.codeSize, header.memSize, cartridge->audioBytes(), header.flags};
    for (const prg32::MetadataBlock& block : cartridge->metadata()) {
        // PRG32_CART_META_BLOCK_ICON: the PNG or JPEG file as packaged.
        if (block.type == "ICON") {
            cached.icon = block.data;
            break;
        }
    }
    return &cached;
}
const std::vector<uint8_t>* QtConsoleService::storedIcon(uint8_t slot) {
    const SlotFile* file = slotFile(slot);
    return file && file->icon ? &*file->icon : nullptr;
}
std::optional<prg32::StoredCartridge> QtConsoleService::storedCartridge(int slot) {
    const SlotFile* file = slotFile(slot);
    return file ? file->cartridge : std::nullopt;
}
int QtConsoleService::savedDefaultSlot() const {
    return QSettings().value(DefaultSlotSetting, -1).toInt();
}
bool QtConsoleService::saveDefaultSlot(int slot) {
    QSettings settings;
    if (slot < 0)
        settings.remove(DefaultSlotSetting);
    else
        settings.setValue(DefaultSlotSetting, slot);
    settings.sync();
    return settings.status() == QSettings::NoError;
}

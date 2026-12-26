// Qt transfers and slot files behind the slot calls #41-#46 and the web, Store and icon calls #194-#201.
#pragma once
#include "ConsoleService.h"
#include <QByteArray>
#include <QDateTime>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <QUrl>
#include <array>
#include <functional>
class QNetworkReply;
/**
 * Runs one background GET or Store installation at a time on the Qt event loop, as the firmware's web task
 * does beside the cartridge. HTTPS certificates are checked; requests carry no cookies or credentials.
 */
class QtConsoleService final : public QObject, public prg32::ConsoleService {
    Q_OBJECT
  public:
    /** Path of the file behind a cartridge slot, whether or not it exists. */
    using SlotPath = std::function<QString(int slot)>;
    /** Store a checked package in a slot; false with a reason when that fails. */
    using StoreSlot = std::function<bool(int slot, const QByteArray& bytes, QString& error)>;

    QtConsoleService(SlotPath slotPath, StoreSlot storeSlot, QObject* parent = nullptr);
    ~QtConsoleService() override;
    /** The Cartridge Store that store:/ addresses and installations use, read at each request. */
    void setStoreUrlProvider(std::function<QUrl()> provider);
    const std::vector<uint8_t>* storedIcon(uint8_t slot) override;
    std::optional<prg32::StoredCartridge> storedCartridge(int slot) override;
    int savedDefaultSlot() const override;
    int loadedSlot() const override {
        return loadedSlot_;
    }
    /** Name the slot the running cartridge came from; -1 for a file or a Store download. */
    void setLoadedSlot(int slot) {
        loadedSlot_ = slot;
    }

  protected:
    void beginGet(const std::string& url) override;
    void beginInstall(const std::string& id, const std::string& version, int slot) override;
    void abandonGet() override;
    bool slotEmpty(int slot) const override;
    bool saveDefaultSlot(int slot) override;

  private:
    /** Receives an HTTP status or a WebError, the body, and the address it came from. */
    using Done = std::function<void(int status, const QByteArray& body, const QUrl& url)>;
    void fetch(const QUrl& url, qint64 maximumBytes, int redirectsLeft, Done done);
    void finishFetch(QNetworkReply* reply, qint64 maximumBytes, int redirectsLeft, const Done& done);
    /** Try the package architectures from `architecture` on, then check and store the first one offered. */
    void downloadGame(const QString& id, const QString& version, int slot, int architecture);
    void finishInstall(int status, const QString& reason);
    /** The Store's address without a trailing slash; empty without a Store. */
    QString storeBase() const;

    SlotPath slotPath_;
    StoreSlot storeSlot_;
    std::function<QUrl()> storeUrl_;
    QNetworkAccessManager network_;
    QPointer<QNetworkReply> reply_;
    /** One slot's file as it was read last: cartridges ask for icons in many small pieces. */
    struct SlotFile {
        QDateTime modified;
        qint64 size = -1;
        std::optional<prg32::StoredCartridge> cartridge;
        std::optional<std::vector<uint8_t>> icon;
    };
    /** The slot's file, read again only when it changed; nullptr when the slot is empty. */
    const SlotFile* slotFile(int slot);
    std::array<SlotFile, SlotCount> slotFiles_;
    int loadedSlot_ = -1;
};

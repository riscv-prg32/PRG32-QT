// Platform-neutral boundary for the console services: the cartridge slots of ABI calls #41-#46, the web
// requests and Cartridge Store installation of ABI 1.21, and the icons of stored cartridges of ABI 1.22.
#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <vector>
namespace prg32 {
/** PRG32_WEB_ERR_* (prg32.h): results of the web calls #194-#200. */
enum WebError : int32_t {
    WebErrorIdle = -1,      ///< No request, or not finished yet.
    WebErrorUrl = -2,       ///< Not an address (or Store id) these calls take.
    WebErrorBusy = -3,      ///< The last request is still being given up.
    WebErrorConnect = -4,   ///< No network, no such host, or no answer.
    WebErrorIo = -5,        ///< The answer broke off.
    WebErrorTooLarge = -6,  ///< Body or address larger than its limit.
    WebErrorMemory = -7,    ///< The console is out of memory.
    WebErrorSlot = -8,      ///< The slot is in use, or no card is mounted.
    WebErrorCartridge = -9, ///< The Store's cartridge was refused.
};
/** What prg32_cart_get_slot_info() (#42) tells of a stored cartridge: fields of its PRG2 header. */
struct StoredCartridge {
    std::string name;
    uint32_t codeSize = 0, memSize = 0;
    /** Bytes of the AUD0 block; 0 without one. */
    uint32_t audioSize = 0;
    uint16_t flags = 0;
};
/**
 * The one background request a cartridge may have, with the argument rules and states of the firmware's
 * prg32_web.c. This class alone is a console with no network and empty slots: every accepted request
 * finishes with WebErrorConnect, as on a board without Wi-Fi. A host derives from it to do the transfers.
 *
 * All members run on the thread that runs the cartridge.
 */
class ConsoleService {
  public:
    /** PRG32_WEB_URL_MAX: bytes of an address, with the NUL. */
    static constexpr size_t WebUrlMax = 256;
    /** PRG32_WEB_BODY_MAX of a console with PSRAM. */
    static constexpr size_t WebBodyMax = 256u * 1024u;
    /** WEB_ID_MAX and WEB_VERSION_MAX of prg32_web.c, with the NUL. */
    static constexpr size_t StoreIdMax = 128, StoreVersionMax = 32;
    /** PRG32_STORE_TO_CARD: install onto the microSD card, which this host does not have. */
    static constexpr int StoreToCard = -1;
    /** PRG32_CART_SLOT_COUNT of ESP32-C6 and QEMU: cart0 to cart7. */
    static constexpr int SlotCount = 8;

    ConsoleService() = default;
    ConsoleService(const ConsoleService&) = delete;
    ConsoleService& operator=(const ConsoleService&) = delete;
    virtual ~ConsoleService() = default;

    /** ABI #194: start a GET of an http://, https:// or store:/ address; 0 or a WebError. */
    int webGet(const std::string& url);
    /** ABI #195: 0 while the request runs, then its HTTP status or a WebError. */
    int webStatus() const;
    /** The finished request's body for ABI #196 and #197, or nullptr. */
    const std::vector<uint8_t>* webBody() const;
    /** ABI #198: the address the finished body came from; empty for an installation or without a request. */
    std::optional<std::string> webUrl() const;
    /** ABI #199, and every cartridge change: forget the request. A started installation runs to its end. */
    void webClose();
    /** ABI #200: start installing a Store game into an empty slot; 0 or a WebError. */
    int storeInstall(const std::string& id, const std::string& version, int slot);
    /** ABI #201: the icon file packaged with the cartridge in a slot, or nullptr when it has none. */
    virtual const std::vector<uint8_t>* storedIcon(uint8_t slot);
    /** The cartridge stored in a slot from 0 to SlotCount - 1; empty when the slot holds no valid one. */
    virtual std::optional<StoredCartridge> storedCartridge(int slot);
    /** The slot the running cartridge was started from; -1 when it did not come from a slot. */
    virtual int loadedSlot() const;
    /** ABI #28: this device's address, or "-" without a network, as the firmware built without Wi-Fi. */
    const std::string& networkAddress() const {
        return networkAddress_;
    }
    /** Set the address of ABI #28; an empty one means no network. */
    void setNetworkAddress(const std::string& address) {
        networkAddress_ = address.empty() ? "-" : address;
    }
    /** ABI #41: the number of slots that hold a valid cartridge. */
    int storedCount();
    /** ABI #44: the saved default slot, or -1 when none is saved or its slot is empty now. */
    int defaultSlot();
    /** ABI #45: save the default slot, or clear it with a negative one; 0, or -1 for an unusable slot. */
    int setDefaultSlot(int slot);

  protected:
    /** Transfer an accepted address; call finish() once, now or later. */
    virtual void beginGet(const std::string& url);
    /** Download and store an accepted game; call finish() once, now or later. */
    virtual void beginInstall(const std::string& id, const std::string& version, int slot);
    /** Drop a running GET: finish() must not be called for it any more. */
    virtual void abandonGet() {
    }
    /** Whether a slot from 0 to SlotCount - 1 holds no cartridge. */
    virtual bool slotEmpty(int slot) const;
    /** The default slot as it was last saved; -1 for none. */
    virtual int savedDefaultSlot() const;
    /** Keep the default slot, -1 for none; false when it cannot be saved. */
    virtual bool saveDefaultSlot(int slot);
    /**
     * End the running request.
     * @param status an HTTP status or a WebError. A GET that ends in an error keeps no body.
     * @param body the answer, or for an installation the short text that says what went wrong.
     * @param url the address the body came from after redirects; empty keeps the requested one.
     */
    void finish(int status, std::vector<uint8_t> body, const std::string& url = {});

  private:
    /** web_job_t of prg32_web.c. */
    struct Request {
        bool install = false, finished = false;
        int status = 0;
        std::string url;
        std::vector<uint8_t> body;
    };
    /** Close the earlier request and open a new one; 0, or WebErrorBusy while an installation runs on. */
    int open(Request request);
    std::optional<Request> request_;
    std::string networkAddress_ = "-";
    /** An installation whose cartridge closed it, still running. */
    bool installRunsOn_ = false;
};
} // namespace prg32

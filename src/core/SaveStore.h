// Portable store of cartridge saves: the PRG32 save ABI 1.9 (calls #144-#150) and the `.prg32sav`
// container of PRG32 docs/software/save_abi.md, kept in memory with an optional persistence hook.
// Phase F increments 11 and 12 are ported too: writes equal to the stored save are skipped, and a
// cartridge changes a slot at most once per PRG32_SAVE_MIN_INTERVAL_MS (PRG32_SAVE_ERR_BUSY).
#pragma once
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace prg32 {
class Cartridge;

/** Negative results of the save calls: PRG32_SAVE_ERR_* in the firmware's prg32.h. */
enum SaveResult : int {
    SaveErrorInvalid = -1,
    SaveErrorNotFound = -2,
    SaveErrorTooSmall = -3,
    SaveErrorQuota = -4,
    SaveErrorFull = -5,
    SaveErrorIo = -6,
    SaveErrorUnavailable = -7,
    /** A cartridge's changed write less than SaveStore::MinIntervalMs after the slot's last write. */
    SaveErrorBusy = -8
};

/**
 * The store counters a host can report (SAVE_LIST `store`), named as prg32_save_stats_t in the firmware's
 * prg32_save_host.h. Only the counters that mean something without flash banks are kept here.
 */
struct SaveStats {
    /** Saves committed: cartridge writes, host imports and deletes that changed the store. */
    uint32_t appends = 0;
    /** Persistence calls that failed (the firmware's flash failures). */
    uint32_t failures = 0;
    /** Writes and imports equal to the stored save, taken without storing anything. */
    uint32_t skipped = 0;
    /** Cartridge writes refused with SaveErrorBusy. */
    uint32_t busy = 0;
};

/** One live save, as SAVE_LIST and prg32_save_info() describe it. */
struct SaveEntry {
    std::string app;
    uint32_t slot = 0;
    uint32_t size = 0;
    uint32_t schema = 0;
    uint32_t sequence = 0;
    uint32_t timestamp = 0;
};

/**
 * The saves of every application, keyed by application identity and slot.
 *
 * Each save is held as its exported `.prg32sav` container bytes, so export copies them unchanged. Limits,
 * errors, quota and the sequence rule follow `components/prg32/prg32_save.c` in the PRG32 firmware; the
 * flash banks and compaction are replaced by a persistence hook that the host implements with files.
 */
class SaveStore {
  public:
    /** Slots per application: 0 (autosave) to 8. */
    static constexpr uint32_t SlotCount = 9u;
    /** Largest payload of one save, in bytes. */
    static constexpr uint32_t MaxSize = 16u * 1024u;
    /** Stored bytes (headers included, rounded to 4) one application may use. */
    static constexpr uint32_t AppQuota = 64u * 1024u;
    /** Saves of all applications together: the firmware's RAM index size. */
    static constexpr uint32_t MaxSaves = 64u;
    /** Stored bytes of all applications: one 256 KiB flash bank less its 32-byte bank header. */
    static constexpr uint32_t Capacity = 256u * 1024u - 32u;
    /** Size of the container header that precedes the payload. */
    static constexpr uint32_t HeaderSize = 112u;
    /** Size of the NUL-padded application identity field, terminator included. */
    static constexpr uint32_t AppIdSize = 64u;
    /** PRG32_SAVE_MIN_INTERVAL_MS: shortest time between two changed cartridge writes of one slot. */
    static constexpr uint32_t MinIntervalMs = 1000u;

    /** Milliseconds of a monotonic clock; only differences are used, so a 32-bit wrap is harmless. */
    using Clock = std::function<uint32_t()>;

    /** Start the clock at zero now: the store's time since the host started, as the firmware's boot. */
    SaveStore();

    /** Replace the clock, for tests that step time as the firmware's golden harness does. */
    void setClock(Clock clock) {
        clock_ = std::move(clock);
    }

    /** The counters since the store was created. */
    const SaveStats& stats() const {
        return stats_;
    }

    /**
     * Called before a save is replaced or deleted, with the new container or nullptr for a deletion.
     * Returning false refuses the change with SaveErrorIo and keeps the previous save.
     */
    using Persist = std::function<bool(const std::string& app, uint32_t slot, const std::vector<uint8_t>*)>;

    void setPersist(Persist persist) {
        persist_ = std::move(persist);
    }

    /**
     * Add a container read back from storage at start-up, without persisting it again.
     * @return nullptr when it was added, otherwise the firmware's reason for refusing it.
     */
    const char* restore(std::span<const uint8_t> container);

    /**
     * prg32_save_write(): store payload as the application's slot. 0, or a SaveResult error.
     * A save equal to the stored one returns 0 and stores nothing; a changed save less than MinIntervalMs
     * after the slot's last write returns SaveErrorBusy and stores nothing.
     */
    int write(const std::string& app, uint32_t slot, uint32_t schema, std::span<const uint8_t> payload);

    /** prg32_save_delete() and SAVE_DELETE: 1 when a save was deleted, 0 when there was none, or an error. */
    int remove(const std::string& app, uint32_t slot);

    /** The stored container of a live save, or nullptr. */
    const std::vector<uint8_t>* container(const std::string& app, uint32_t slot) const;

    /** The description of a live save. */
    std::optional<SaveEntry> entry(const std::string& app, uint32_t slot) const;

    /** Every live save, oldest write first. */
    std::vector<SaveEntry> list() const;

    /** Stored bytes of one application's saves, or of all of them when app is null. */
    uint32_t used(const std::string* app = nullptr) const;

    /**
     * SAVE_IMPORT: validate a whole container as untrusted input and store it with the next sequence.
     * A container whose schema, timestamp and payload equal the stored save stores nothing and keeps
     * the stored sequence. Imports are never refused as busy and do not start a slot's time.
     * @param stored receives the stored save on success.
     * @param reason receives the firmware's text for a refused container, or nullptr.
     * @return 0, or a SaveResult error.
     */
    int import(std::span<const uint8_t> container, SaveEntry& stored, const char*& reason);

    /** prg32_save_host_check_header(): the first problem of a container header, or nullptr. */
    static const char* checkHeader(std::span<const uint8_t> container);

    /** The firmware's identity rule: 1 to 63 printable ASCII bytes. */
    static bool validAppId(const std::string& app);

    /**
     * The application identity a console gives a cartridge: the top-level `id` of its META block, or
     * `name:` followed by the header name (prg32_cart_app_id() in the firmware's prg32_cart.c).
     */
    static std::string applicationIdentity(const Cartridge& cartridge);

    /** The firmware's META scanner (meta_json_id()): the top-level `"id"` string, or no value. */
    static std::optional<std::string> metaJsonId(std::span<const uint8_t> text);

    /** Bytes a container of this payload length takes in the store: header and payload, rounded to 4. */
    static uint32_t storedSize(uint32_t length) {
        constexpr uint32_t WordMask = 3u;
        return (HeaderSize + length + WordMask) & ~WordMask;
    }

  private:
    using Key = std::pair<std::string, uint32_t>;
    /** same_as_stored(): the live save of key has this schema, timestamp and payload. */
    bool
    sameAsStored(const Key& key, uint32_t schema, uint32_t timestamp, std::span<const uint8_t> payload) const;
    /** store_locked(): quota and room checks, then the commit with the next sequence. */
    int store(const std::string& app,
              uint32_t slot,
              uint32_t schema,
              uint32_t timestamp,
              std::span<const uint8_t> payload);
    static std::vector<uint8_t> pack(const std::string& app,
                                     uint32_t slot,
                                     uint32_t schema,
                                     uint32_t sequence,
                                     uint32_t timestamp,
                                     std::span<const uint8_t> payload);
    static SaveEntry describe(const std::string& app, const std::vector<uint8_t>& container);

    std::map<Key, std::vector<uint8_t>> saves_;
    /**
     * Clock time of each slot's last changed cartridge write. Kept apart from saves_ so that, as in the
     * firmware's RAM index, it survives a delete of the slot; it is never persisted, so it starts again
     * when the host restarts.
     */
    std::map<Key, uint32_t> lastWriteMs_;
    uint32_t nextSequence_ = 1u;
    Persist persist_;
    Clock clock_;
    SaveStats stats_;
};
} // namespace prg32

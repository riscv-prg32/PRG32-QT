// Portable store of cartridge saves: the PRG32 save ABI 1.9 (calls #144-#150) and the `.prg32sav`
// container of PRG32 docs/software/save_abi.md, kept in memory with an optional persistence hook.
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
    SaveErrorUnavailable = -7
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

    /** prg32_save_write(): store payload as the application's slot. 0, or a SaveResult error. */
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
    uint32_t nextSequence_ = 1u;
    Persist persist_;
};
} // namespace prg32

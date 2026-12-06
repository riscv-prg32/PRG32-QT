// Cartridge saves (PRG32 save ABI 1.9, ABI calls #144-#150) kept by the host.
#pragma once
#include <array>
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace prg32 {

/**
 * The host's save store: what components/prg32/prg32_save.c keeps on the console's flash.
 *
 * Saves belong to an application identity (Cartridge::applicationIdentity()), in slots 0 (autosave) to 8.
 * Each save is one `.prg32sav` container (docs/software/save_abi.md in the PRG32 SDK), byte for byte the
 * format the console exports, stored as `<directory>/<application>/slot-<n>.prg32sav`. Without a
 * directory the store lives in memory only (headless certification runs). Limits and error codes are the
 * console's: 16 KiB per save, a 64 KiB quota per application counted in stored container bytes, 64 saves in
 * all, and one 256 KiB bank of capacity.
 */
class SaveStore {
  public:
    static constexpr uint32_t SlotCount = 9;
    static constexpr uint32_t MaxSize = 16384;
    static constexpr uint32_t AppQuota = 65536;
    static constexpr size_t AppIdSize = 64;
    /** Saves the console's RAM index holds, all applications together (SAVE_INDEX_SIZE). */
    static constexpr size_t MaxSaves = 64;
    /** One 256 KiB bank less its 32-byte bank header (prg32_save.c, g_bank_size - BANK_FIRST_CONTAINER). */
    static constexpr uint32_t Capacity = 256u * 1024u - 32u;
    static constexpr uint32_t HeaderSize = 112;

    static constexpr int ErrInvalid = -1;
    static constexpr int ErrNotFound = -2;
    static constexpr int ErrTooSmall = -3;
    static constexpr int ErrQuota = -4;
    static constexpr int ErrFull = -5;
    static constexpr int ErrIo = -6;
    static constexpr int ErrUnavailable = -7;

    /** prg32_save_info_t. */
    struct Info {
        uint32_t size = 0;
        uint32_t schema = 0;
        uint32_t sequence = 0;
        uint32_t timestamp = 0;
    };
    /** prg32_save_caps_t. */
    struct Caps {
        uint32_t slotCount = SlotCount;
        uint32_t maxSize = MaxSize;
        uint32_t appQuota = AppQuota;
        uint32_t appUsed = 0;
        uint32_t freeBytes = 0;
    };

    /** Keep saves under `directory`; an empty path keeps them in memory only. Forgets loaded saves. */
    void setDirectory(std::filesystem::path directory);
    const std::filesystem::path& directory() const {
        return directory_;
    }

    /** prg32_save_write: 0 once the save is stored, or a negative error. */
    int write(const std::string& app, uint32_t slot, uint32_t schema, std::span<const uint8_t> data);
    /** prg32_save_read: the payload size with `payload` filled, or a negative error (ErrTooSmall over
     * `capacity`). */
    int read(const std::string& app, uint32_t slot, uint32_t capacity, std::vector<uint8_t>& payload);
    /** prg32_save_exists: 1 or 0, or ErrInvalid. */
    int exists(const std::string& app, uint32_t slot);
    /** prg32_save_size: the payload size, or a negative error. */
    int size(const std::string& app, uint32_t slot);
    /** prg32_save_delete: 0, also for an empty slot. */
    int remove(const std::string& app, uint32_t slot);
    /** prg32_save_info. */
    int info(const std::string& app, uint32_t slot, Info& out);
    /** prg32_save_caps. */
    int caps(const std::string& app, Caps& out);

    /** Serialize one container (flags 0), as the console exports it. */
    static std::vector<uint8_t> encodeContainer(const std::string& app,
                                                uint32_t slot,
                                                uint32_t schema,
                                                uint32_t sequence,
                                                uint32_t timestamp,
                                                std::span<const uint8_t> payload);

  private:
    struct Save {
        uint32_t schema = 0;
        uint32_t sequence = 0;
        uint32_t timestamp = 0;
        std::vector<uint8_t> payload;
    };
    using Slots = std::array<std::optional<Save>, SlotCount>;
    /** Read every stored container once, on the first call, as the console mounts its store. */
    void mount();
    /** The stored size of a save: header and payload rounded up to 4 bytes (prg32_save.c stored_size). */
    static uint32_t storedSize(uint32_t payloadSize);
    uint32_t liveBytes(const std::string* app) const;
    size_t liveSaves() const;
    std::filesystem::path slotPath(const std::string& app, uint32_t slot) const;
    bool persist(const std::string& app, uint32_t slot, const Save& save) const;
    std::filesystem::path directory_;
    std::map<std::string, Slots> saves_;
    uint32_t nextSequence_ = 1;
    bool mounted_ = false;
};

} // namespace prg32

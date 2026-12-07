// Durable storage of the cartridge save store: one `.prg32sav` file per save in a per-user directory.
#pragma once
#include "SaveStore.h"
#include <QString>

/**
 * Keeps a SaveStore in a directory, one file per live save, holding the exported `.prg32sav` container.
 *
 * The firmware commits a save by writing its container's magic last (PRG32 docs/software/save_abi.md
 * "On Flash"), so a power loss leaves every slot with its old or its new save. A host gets the same
 * guarantee from the file system: each file is written to a temporary file in the same directory, flushed
 * to the disk, and renamed over the old one (QSaveFile). A crash therefore leaves each file old or new,
 * never mixed; the temporary files it may leave behind do not end in `.prg32sav` and are never loaded.
 */
class SaveFiles {
  public:
    /** Files are kept in directory, which is created when the first save is written. */
    explicit SaveFiles(QString directory);

    /**
     * Read every `*.prg32sav` file into store with SaveStore::restore(), then install the persistence hook
     * that keeps the files in step with every later write, import and delete. A file that is damaged
     * (short, oversized, a bad header or CRC) is skipped with a warning, as the firmware skips a container
     * whose CRC fails; it never stops the load.
     * @return the number of files that were skipped.
     */
    int attach(prg32::SaveStore& store) const;

    /** The file that holds a save: the identity in hexadecimal, so any printable identity is a safe name. */
    QString path(const std::string& app, uint32_t slot) const;

    /** Store container as the save of (app, slot), or remove its file when container is null. */
    bool persist(const std::string& app, uint32_t slot, const std::vector<uint8_t>* container) const;

  private:
    QString directory_;
};

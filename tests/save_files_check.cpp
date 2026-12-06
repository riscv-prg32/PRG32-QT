// The per-user save directory of PRG32-Qt (src/qt/SaveFiles.*): every save in its own `.prg32sav` file,
// replaced atomically, loaded at start, damaged files skipped. Runs in a temporary directory.
// CI builds tests as Release, which defines NDEBUG; keep the checks active in every configuration.
#undef NDEBUG
#include "SaveFiles.h"
#include "SaveStore.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <cassert>
#include <cstdio>

namespace {
std::vector<uint8_t> payload(uint8_t first, size_t size) {
    std::vector<uint8_t> bytes(size);
    for (size_t index = 0; index < size; ++index)
        bytes[index] = uint8_t(first + index);
    return bytes;
}
QByteArray fileBytes(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return file.readAll();
}
bool sameBytes(const QByteArray& bytes, const std::vector<uint8_t>& container) {
    return size_t(bytes.size()) == container.size() &&
           std::equal(
               container.begin(), container.end(), reinterpret_cast<const uint8_t*>(bytes.constData()));
}
void writeFile(const QString& path, const QByteArray& bytes) {
    QFile file(path);
    const bool opened = file.open(QIODevice::WriteOnly | QIODevice::Truncate);
    assert(opened);
    const bool written = file.write(bytes) == bytes.size();
    assert(written);
}
} // namespace

int main(int argc, char** argv) {
    QCoreApplication application(argc, argv);
    QTemporaryDir temporary;
    assert(temporary.isValid());
    // A directory that does not exist yet: the first write creates it.
    const QString directory = QDir(temporary.path()).filePath(QStringLiteral("PRG32Saves"));
    const std::string app = "org.prg32.test";
    // Each changed write is a second after the last, so the store's interval rule never refuses one.
    uint32_t clockMs = 0;

    // 1. Writes, imports and deletes reach the files; the file holds the stored container unchanged.
    {
        prg32::SaveStore store;
        store.setClock([&clockMs] { return clockMs; });
        assert(SaveFiles(directory).attach(store) == 0);
        assert(store.write(app, 0, 1, payload(1, 100)) == 0);
        assert(store.write(app, 1, 2, payload(2, prg32::SaveStore::MaxSize)) == 0);
        assert(store.write("name:Other", 8, 3, {}) == 0);
        const SaveFiles files(directory);
        assert(sameBytes(fileBytes(files.path(app, 0)), *store.container(app, 0)));
        assert(sameBytes(fileBytes(files.path(app, 1)), *store.container(app, 1)));
        // A replaced save replaces its file; an equal write leaves it as it is.
        clockMs += prg32::SaveStore::MinIntervalMs;
        assert(store.write(app, 0, 1, payload(9, 50)) == 0);
        assert(sameBytes(fileBytes(files.path(app, 0)), *store.container(app, 0)));
        assert(store.write(app, 0, 1, payload(9, 50)) == 0 && store.stats().skipped == 1);
        assert(store.remove("name:Other", 8) == 1);
        assert(!QFile::exists(files.path("name:Other", 8)));
        // Only the two live saves are left, and no temporary file of the atomic replacement.
        const QStringList left = QDir(directory).entryList(QDir::Files);
        assert(left.size() == 2);
    }

    // 2. A new store (the host restarted) loads them back with their sequences and continues after them.
    {
        prg32::SaveStore store;
        assert(SaveFiles(directory).attach(store) == 0);
        assert(store.list().size() == 2);
        const prg32::SaveEntry first = *store.entry(app, 0);
        assert(first.size == 50 && first.schema == 1);
        assert(store.entry(app, 1)->size == prg32::SaveStore::MaxSize);
        assert(store.write(app, 2, 1, payload(3, 10)) == 0);
        assert(store.entry(app, 2)->sequence > first.sequence);
    }

    // 3. Damaged files are skipped, not fatal: a bad CRC, a cut file, an oversized one, a non-container.
    {
        const SaveFiles files(directory);
        QByteArray damaged = fileBytes(files.path(app, 1));
        damaged[damaged.size() - 1] = char(damaged.at(damaged.size() - 1) ^ 1);
        writeFile(files.path(app, 1), damaged);
        writeFile(files.path(app, 3), fileBytes(files.path(app, 2)).left(60));
        writeFile(files.path(app, 4),
                  fileBytes(files.path(app, 2)) + QByteArray(prg32::SaveStore::MaxSize + 1, 0));
        writeFile(files.path(app, 5), QByteArray("not a save"));
        // A temporary file left by a crash before the rename is never read.
        writeFile(files.path(app, 6) + QStringLiteral(".tmp123"), QByteArray("half written"));
        prg32::SaveStore store;
        const int skipped = files.attach(store);
        assert(skipped == 4);
        // The intact saves are still there; the damaged slot 1 is empty, so a cartridge sees no save.
        assert(store.entry(app, 0) && store.entry(app, 2) && !store.entry(app, 1));
    }

    // 4. A failing directory refuses the write with SaveErrorIo and keeps the previous save.
    {
        const QString blocked = QDir(temporary.path()).filePath(QStringLiteral("blocked"));
        writeFile(blocked, QByteArray("a file where the directory should be"));
        prg32::SaveStore store;
        assert(SaveFiles(blocked).attach(store) == 0);
        assert(store.write(app, 0, 1, payload(1, 4)) == prg32::SaveErrorIo);
        assert(!store.entry(app, 0) && store.stats().failures == 1);
    }
    std::puts("save files: PASS");
    return 0;
}

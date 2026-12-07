// One `.prg32sav` file per save, replaced atomically; see SaveFiles.h.
#include "SaveFiles.h"
#include <QDir>
#include <QFile>
#include <QSaveFile>
#include <QtGlobal>
#include <utility>

SaveFiles::SaveFiles(QString directory) : directory_(std::move(directory)) {
}

QString SaveFiles::path(const std::string& app, uint32_t slot) const {
    const QString hexadecimalApp = QString::fromLatin1(QByteArray::fromStdString(app).toHex());
    const QString name = QStringLiteral("%1-%2.prg32sav").arg(hexadecimalApp).arg(slot);
    return QDir(directory_).filePath(name);
}

bool SaveFiles::persist(const std::string& app, uint32_t slot, const std::vector<uint8_t>* container) const {
    const QString file = path(app, slot);
    if (!container)
        return !QFile::exists(file) || QFile::remove(file);
    if (!QDir().mkpath(directory_))
        return false;
    // QSaveFile writes a temporary file next to the target, flushes it to the disk on commit() and only
    // then renames it over the target: the old file stays whole until the new one is.
    QSaveFile output(file);
    if (!output.open(QIODevice::WriteOnly))
        return false;
    const auto bytes =
        QByteArray(reinterpret_cast<const char*>(container->data()), qsizetype(container->size()));
    if (output.write(bytes) != bytes.size()) {
        output.cancelWriting();
        return false;
    }
    return output.commit();
}

int SaveFiles::attach(prg32::SaveStore& store) const {
    const QDir directory(directory_);
    const QStringList files = directory.entryList({QStringLiteral("*.prg32sav")}, QDir::Files, QDir::Name);
    // One byte more than the largest container, so an oversized file is seen as one.
    constexpr qint64 ReadLimit = qint64(prg32::SaveStore::HeaderSize + prg32::SaveStore::MaxSize) + 1;
    int skipped = 0;
    for (const QString& name : files) {
        QFile file(directory.filePath(name));
        if (!file.open(QIODevice::ReadOnly)) {
            qWarning("PRG32 save %s ignored: cannot be read", qPrintable(name));
            ++skipped;
            continue;
        }
        const QByteArray bytes = file.read(ReadLimit);
        const auto* data = reinterpret_cast<const uint8_t*>(bytes.constData());
        if (const char* reason = store.restore(std::span<const uint8_t>(data, size_t(bytes.size())))) {
            qWarning("PRG32 save %s ignored: %s", qPrintable(name), reason);
            ++skipped;
        }
    }
    // The hook holds its own copy of this object, so the store does not depend on its lifetime.
    store.setPersist(
        [files = *this](const std::string& app, uint32_t slot, const std::vector<uint8_t>* container) {
            return files.persist(app, slot, container);
        });
    return skipped;
}

#pragma once

#include "DiscStore.h"

#include <QString>
#include <QStringList>
#include <string>

namespace peare {
namespace fs {

// Directory-backed images cannot be identified from a single byte stream.
bool isSparseBundle(const QString& path);
ByteStorePtr openSparseBundle(const QString& path, QStringList* sources, std::string* error);

}  // namespace fs
}  // namespace peare

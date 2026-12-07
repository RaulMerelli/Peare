#pragma once

#include "../fs/DiscStore.h"
#include <QByteArray>

namespace peare {
namespace zpaq {

bool decryptArchive(const fs::ByteStorePtr& encrypted, const QByteArray& password,
                    fs::ByteStorePtr* plain);

} // namespace zpaq
} // namespace peare

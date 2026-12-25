#pragma once

#include <QByteArray>

namespace peare {

bool verifyApkSignature(int algorithmId, const QByteArray& certificateDer,
                        const QByteArray& data, const QByteArray& signature,
                        bool* supported);

}

#pragma once

#include <QVector>
#include <QString>
#include <memory>
#include <vector>

namespace peare {

struct ZpaqComponentSpec {
    quint8 type = 0;
    QVector<quint8> args;
};

class ZpaqModel final {
public:
    static quint32 squash(qint32 prediction);
    bool initialize(const QVector<ZpaqComponentSpec>& specs, QString* error);
    bool predict(int index, quint32 context, quint32 c8,
                 const QVector<qint32>& predictions, qint32* result);
    bool update(int index, quint32 context, quint32 c8,
                const QVector<qint32>& predictions, quint8 bit);
    int size() const { return int(components_.size()); }

private:
    struct Component;
    std::vector<std::shared_ptr<Component> > components_;
    quint64 memoryBytes_ = 0;
};

} // namespace peare

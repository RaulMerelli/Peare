#include "ZpaqModel.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <new>
#include <tuple>

namespace peare {
namespace {

const quint64 kModelMemoryLimit = quint64(256) * 1024 * 1024;

qint64 floorDiv(qint64 n, qint64 d)
{
    if (n >= 0) return n / d;
    return -((-n + d - 1) / d);
}

qint64 roundDiv(qint64 n, qint64 d)
{
    return floorDiv(n + d / 2, d);
}

qint32 clamp2k(qint64 x)
{
    return qint32(qMax<qint64>(-2048, qMin<qint64>(2047, x)));
}

qint32 clamp512k(qint64 x)
{
    return qint32(qMax<qint64>(-(qint64(1) << 19),
                               qMin<qint64>((qint64(1) << 19) - 1, x)));
}

quint32 hmap4(quint32 c8)
{
    if (c8 < 16) return c8;
    quint32 shift = 0;
    while (shift < 3 && c8 >= (quint32(1) << (5 + shift))) ++shift;
    const quint32 mask = (quint32(1) << shift) - 1;
    return (c8 >> shift) * 16U + (c8 & mask) + (quint32(1) << shift);
}

struct Tables {
    qint32 stretch[32768];
    quint16 squash[4096];
    bool checksumsMatch;

    Tables() : checksumsMatch(false)
    {
        for (int i = 0; i < 32768; ++i) {
            const double value = 64.0 * std::log((i + 0.5) / (32767.5 - i));
            stretch[i] = qBound(-710, qint32(std::floor(value + 0.5)), 710);
        }
        for (int i = 0; i < 4096; ++i) {
            const int x = i - 2048;
            const double value = 32768.0 / (1.0 + std::exp(-double(x) / 64.0));
            squash[i] = quint16(qBound(0, int(std::floor(value)), 32767));
        }
        quint32 stretchChecksum = 0, stretchPower = 1;
        for (int i = 0; i < 32768; ++i) {
            stretchChecksum += stretchPower * quint32(stretch[i]);
            stretchPower *= 3U;
        }
        quint32 squashChecksum = 0, squashPower = 1;
        for (int i = 0; i < 4096; ++i) {
            squashChecksum += squashPower * quint32(squash[i]);
            squashPower *= 3U;
        }
        checksumsMatch = stretchChecksum == 3887533746U &&
                         squashChecksum == 2278286169U;
    }
};

const Tables& tables()
{
    static const Tables value;
    return value;
}

qint32 stretch(quint32 p)
{
    return tables().stretch[qMin<quint32>(32767, p)];
}

quint32 squash(qint32 p)
{
    return tables().squash[quint32(qBound(-2048, p, 2047) + 2048)];
}

struct History {
    int n0;
    int n1;
    int last;
};

History inverse(const History& h)
{
    return History{h.n1, h.n0, h.last == 2 ? 2 : 1 - h.last};
}

int discount(int n)
{
    return n > 7 ? 7 : n > 5 ? n - 1 : n;
}

History boundHistory(int n0, int n1, int last)
{
    return History{n0, n1, n0 + n1 > 17 ? 2 : last};
}

History nextHistory(const History& h, int bit)
{
    if (h.n0 < h.n1) return inverse(nextHistory(inverse(h), 1 - bit));
    if (h.n0 == 20 && h.n1 == 0 && h.last == 2 && bit == 0) return h;
    if (h.n0 == 48 && h.n1 == 1 && h.last == 2 && bit == 0) return h;
    if (h.n0 == 15 && h.n1 == 2 && bit == 0) return History{8, 1, 0};
    if (h.n0 == 8 && h.n1 == 3 && bit == 0) return History{6, 2, 0};
    if (h.n0 == 8 && h.n1 == 3 && bit == 1) return History{5, 3, 1};
    if (h.n0 == 6 && h.n1 == 4 && bit == 0) return History{5, 3, 0};
    if (h.n0 == 5 && h.n1 == 5 && bit == 0) return History{5, 4, 0};
    if (h.n0 == 5 && h.n1 == 5 && bit == 1) return History{4, 5, 1};
    return bit ? boundHistory(discount(h.n0), h.n1 + 1, 1)
               : boundHistory(h.n0 + 1, discount(h.n1), 0);
}

struct HistoryTable {
    std::vector<History> states;
    std::map<std::tuple<int, int, int>, quint8> indexes;
    std::vector<quint32> initial;

    HistoryTable()
    {
        const int maximumOnes[] = {20, 48, 15, 8, 6, 5};
        for (int n0 = 0; n0 <= 5; ++n0) {
            for (int n1 = n0; n1 <= maximumOnes[n0]; ++n1) {
                const int lastFirst = n0 + n1 > 0 && n0 + n1 <= 17 ? 0 : 2;
                const int lastEnd = lastFirst == 2 ? 3 : 2;
                for (int last = lastFirst; last < lastEnd; ++last) {
                    if ((n0 == 0 && last == 0) || (n1 == 0 && last == 1)) continue;
                    const History canonical = {n0, n1, last};
                    states.push_back(canonical);
                    if (n0 < n1) states.push_back(inverse(canonical));
                }
            }
        }
        std::sort(states.begin(), states.end(), [](const History& a, const History& b) {
            const int pa = a.n0 * 256 + a.n1 * 260 + (a.last == 2 ? 1 : a.last * 2);
            const int pb = b.n0 * 256 + b.n1 * 260 + (b.last == 2 ? 1 : b.last * 2);
            return pa < pb;
        });
        if (states.size() != 255) states.clear();
        initial.resize(255, quint32(1) << 22);
        for (std::size_t i = 0; i < states.size(); ++i) {
            const History& h = states[i];
            indexes[std::make_tuple(h.n0, h.n1, h.last)] = quint8(i);
            initial[i] = quint32((quint64(1) << 22) * quint64(h.n1 * 2 + 1) /
                                 quint64(h.n0 + h.n1 + 1));
        }
    }

    quint8 index(const History& h) const
    {
        const std::map<std::tuple<int, int, int>, quint8>::const_iterator it =
            indexes.find(std::make_tuple(h.n0, h.n1, h.last));
        return it == indexes.end() ? 0 : it->second;
    }

    const History& state(quint8 i) const
    {
        static const History empty = {0, 0, 2};
        return i < states.size() ? states[i] : empty;
    }

    quint32 priority(quint8 i) const
    {
        const History& h = state(i);
        return quint32(h.n0 * 256 + h.n1 * 260 + (h.last == 2 ? 1 : h.last * 2));
    }
};

const HistoryTable& historyTable()
{
    static const HistoryTable value;
    return value;
}

bool byteSize(quint8 bits, quint64 multiplier, quint64* count, quint64* bytes)
{
    if (!count || !bytes || bits > 32) return false;
    const quint64 size = quint64(1) << bits;
    if (size > quint64(std::numeric_limits<int>::max()) ||
        size > std::numeric_limits<quint64>::max() / multiplier) return false;
    *count = size;
    *bytes = size * multiplier;
    return true;
}

} // namespace

struct ZpaqModel::Component {
    quint8 type = 0;
    QVector<quint8> args;
    quint64 size = 0;
    std::vector<quint32> table;
    std::vector<quint32> counts;
    std::vector<qint32> weights;
    std::vector<quint8> histories;
    std::vector<quint32> indexes;
    std::vector<quint8> buffer;
    quint64 position = 0;
    quint32 offset = 0;
    quint32 length = 0;
    quint8 bitPosition = 0;
    quint8 matchBit = 0;
    quint32 cachedContext = 0;
    quint32 cachedCell = 0;
    quint8 cachedHistory = 0;
};

bool ZpaqModel::initialize(const QVector<ZpaqComponentSpec>& specs, QString* error)
{
    components_.clear();
    memoryBytes_ = 0;
    if (!tables().checksumsMatch) {
        if (error) *error = QStringLiteral("ZPAQ probability table checksum mismatch");
        return false;
    }
    const HistoryTable& histories = historyTable();
    if (histories.states.empty()) {
        if (error) *error = QStringLiteral("Invalid ZPAQ bit-history table");
        return false;
    }
    try {
        for (int i = 0; i < specs.size(); ++i) {
            const ZpaqComponentSpec& spec = specs.at(i);
            std::shared_ptr<Component> c(new Component());
            c->type = spec.type;
            c->args = spec.args;
            const quint8* a = spec.args.constData();
            quint64 count = 0, bytes = 0, amount = 0, bufferBytes = 0;
            switch (spec.type) {
            case 1:
                if (spec.args.size() != 1) goto invalid;
                break;
            case 2:
                if (spec.args.size() != 2 || !byteSize(a[0], sizeof(quint32) * 2, &count, &amount)) goto invalid;
                c->size = count;
                break;
            case 3:
            case 8:
                if ((spec.type == 3 && spec.args.size() != 1) ||
                    (spec.type == 8 && (spec.args.size() != 2 || a[1] >= i)) ||
                    !byteSize(a[0], sizeof(quint8) * 64, &count, &amount)) goto invalid;
                c->size = count * 4;
                amount += 255 * sizeof(quint32);
                if (spec.type == 8) amount += 255 * 2 * sizeof(qint32);
                break;
            case 4:
                if (spec.args.size() != 2 || !byteSize(a[0], sizeof(quint32), &count, &amount) ||
                    !byteSize(a[1], sizeof(quint8), &bytes, &bufferBytes)) goto invalid;
                c->size = count;
                if (amount > kModelMemoryLimit - bufferBytes) goto memoryLimit;
                amount += bufferBytes;
                break;
            case 5:
                if (spec.args.size() != 3 || a[0] >= i || a[1] >= i) goto invalid;
                break;
            case 6:
                if (spec.args.size() != 5 || a[1] >= i || a[2] >= i ||
                    !byteSize(a[0], sizeof(qint32), &count, &amount)) goto invalid;
                c->size = count;
                break;
            case 7:
                if (spec.args.size() != 5 || a[1] >= i || !a[2] ||
                    quint16(a[1]) + quint16(a[2]) > quint16(i) ||
                    !byteSize(a[0], quint64(a[2]) * sizeof(qint32), &count, &amount)) goto invalid;
                c->size = count;
                break;
            case 9:
                if (spec.args.size() != 4 || a[1] >= i ||
                    !byteSize(a[0], quint64(32) * sizeof(quint32) * 2, &count, &amount)) goto invalid;
                c->size = count;
                break;
            default:
                goto invalid;
            }
            if (amount > kModelMemoryLimit - memoryBytes_) goto memoryLimit;
            memoryBytes_ += amount;
            switch (spec.type) {
            case 2:
                c->table.assign(std::size_t(c->size), quint32(1) << 21);
                c->counts.assign(std::size_t(c->size), 0);
                break;
            case 3:
                c->histories.assign(std::size_t(c->size) * 16, 0);
                c->table = histories.initial;
                break;
            case 4:
                c->indexes.assign(std::size_t(c->size), 0);
                c->buffer.assign(std::size_t(quint64(1) << a[1]), 0);
                break;
            case 6:
                c->weights.assign(std::size_t(c->size), 32768);
                break;
            case 7:
                c->weights.assign(std::size_t(c->size) * a[2], qint32(65536 / a[2]));
                break;
            case 8:
                c->histories.assign(std::size_t(c->size) * 16, 0);
                c->table = histories.initial;
                c->weights.resize(255 * 2);
                for (int j = 0; j < 255; ++j) {
                    c->weights[std::size_t(j) * 2] = 32768;
                    c->weights[std::size_t(j) * 2 + 1] = clamp512k(
                        qint64(stretch(histories.initial[std::size_t(j)] >> 8)) * 1024);
                }
                break;
            case 9:
                c->table.resize(std::size_t(c->size) * 32);
                c->counts.assign(std::size_t(c->size) * 32, a[2]);
                for (std::size_t j = 0; j < std::size_t(c->size); ++j)
                    for (int k = 0; k < 32; ++k)
                        c->table[j * 32 + std::size_t(k)] = squash(k * 64 - 992) << 7;
                break;
            default:
                break;
            }
            components_.push_back(c);
        }
    } catch (const std::bad_alloc&) {
        if (error) *error = QStringLiteral("ZPAQ model allocation failed");
        components_.clear();
        return false;
    }
    return true;

invalid:
    if (error) *error = QStringLiteral("Invalid ZPAQ component parameters at index %1").arg(components_.size());
    components_.clear();
    return false;
memoryLimit:
    if (error) *error = QStringLiteral("ZPAQ model memory request exceeds the implementation limit");
    components_.clear();
    return false;
}

bool ZpaqModel::predict(int index, quint32 context, quint32 c8,
                        const QVector<qint32>& predictions, qint32* result)
{
    if (!result || index < 0 || std::size_t(index) >= components_.size()) return false;
    Component& c = *components_[std::size_t(index)];
    switch (c.type) {
    case 1:
        *result = (qint32(c.args[0]) - 128) * 4;
        return true;
    case 2: {
        const quint32 cell = (context ^ hmap4(c8)) & quint32(c.size - 1);
        c.cachedCell = cell;
        *result = stretch(c.table[cell] >> 7);
        return true;
    }
    case 3:
    case 8: {
        if (c.type == 3 && c8 == 0) {
            *result = 0;
            return true;
        }
        const bool startContext = c8 == 1;
        if (startContext || (c8 >= 16 && c8 <= 31)) {
            const quint32 key = context + 16 * c8;
            const quint32 base = key & quint32(c.size - 1);
            const quint8 checksum = quint8(key / quint32(c.size));
            quint32 selected = base;
            quint32 selected1 = base ^ 1U;
            quint32 selected2 = base ^ 2U;
            bool found = false;
            const quint32 candidates[] = {selected, selected1, selected2};
            for (int candidate = 0; candidate < 3; ++candidate) {
                const quint32 row = candidates[candidate];
                if (c.histories[std::size_t(row) * 16] == checksum) {
                    selected = row;
                    found = true;
                    break;
                }
            }
            if (!found) {
                const quint32 priority0 = historyTable().priority(c.histories[std::size_t(selected) * 16 + 1]);
                const quint32 priority1 = historyTable().priority(c.histories[std::size_t(selected1) * 16 + 1]);
                const quint32 priority2 = historyTable().priority(c.histories[std::size_t(selected2) * 16 + 1]);
                if (priority0 > priority1 || priority0 > priority2) {
                    selected = priority1 < priority2 ? selected1 : selected2;
                }
            }
            if (!found) {
                c.histories[std::size_t(selected) * 16] = checksum;
                std::fill(c.histories.begin() + std::size_t(selected) * 16 + 1,
                          c.histories.begin() + std::size_t(selected + 1) * 16, quint8(0));
            }
            c.cachedContext = selected;
        }
        const quint8 bi = quint8(hmap4(c8) & 15U);
        c.cachedCell = c.cachedContext * 16 + bi;
        c.cachedHistory = c.histories[c.cachedCell];
        if (c.type == 8 && c8 == 0) {
            *result = 0;
            return true;
        }
        if (c.cachedHistory >= 255) return false;
        if (c.type == 3) *result = stretch(c.table[c.cachedHistory] >> 8);
        else {
            if (c.cachedHistory >= 255) return false;
            const quint8 j = c.args[1];
            if (j >= predictions.size()) return false;
            const qint64 value = qint64(c.weights[std::size_t(c.cachedHistory) * 2]) * predictions[j] +
                                 qint64(c.weights[std::size_t(c.cachedHistory) * 2 + 1]) * 64;
            *result = clamp2k(floorDiv(value, 65536));
        }
        return true;
    }
    case 4: {
        const quint32 cell = context & quint32(c.size - 1);
        c.cachedCell = cell;
        if (!c.length) { c.matchBit = 0; *result = 0; return true; }
        const quint64 mask = quint64(c.buffer.size() - 1);
        const quint8 byte = c.buffer[std::size_t((c.position - c.offset) & mask)];
        c.matchBit = quint8((byte >> (7 - c.bitPosition)) & 1);
        const quint32 probability = c.matchBit ? 32768U - 2048U / c.length : 2048U / c.length;
        *result = stretch(probability);
        return true;
    }
    case 5: {
        const quint8 j = c.args[0], k = c.args[1], weight = c.args[2];
        if (j >= predictions.size() || k >= predictions.size()) return false;
        *result = qint32(floorDiv(qint64(predictions[j]) * weight +
                                  qint64(predictions[k]) * (256 - weight), 256));
        return true;
    }
    case 6: {
        const quint8 j = c.args[1], k = c.args[2];
        if (j >= predictions.size() || k >= predictions.size()) return false;
        const quint32 cell = (context + (c8 & c.args[4])) & quint32(c.size - 1);
        c.cachedCell = cell;
        const qint64 w = c.weights[cell];
        *result = clamp2k(floorDiv(qint64(predictions[j]) * w +
                                   qint64(predictions[k]) * (65536 - w), 65536));
        return true;
    }
    case 7: {
        const quint8 first = c.args[1], m = c.args[2];
        const quint32 cell = (context + (c8 & c.args[4])) & quint32(c.size - 1);
        c.cachedCell = cell;
        qint64 sum = 0;
        for (quint8 j = 0; j < m; ++j) {
            if (first + j >= predictions.size()) return false;
            const qint64 weight = floorDiv(c.weights[std::size_t(cell) * m + j], 256);
            sum += weight * predictions[first + j];
        }
        *result = clamp2k(floorDiv(sum, 256));
        return true;
    }
    case 9: {
        const quint8 j = c.args[1];
        if (j >= predictions.size()) return false;
        const quint32 cell = (context + c8) & quint32(c.size - 1);
        c.cachedContext = cell;
        const quint32 pq = quint32(qBound(0, predictions[j] + 992, 1983));
        const quint32 point = pq >> 6;
        const quint32 weight = pq & 63U;
        const quint64 offset = quint64(cell) * 32 + point;
        const quint32 probability = quint32((quint64(c.table[std::size_t(offset)]) * (64 - weight) +
                                             quint64(c.table[std::size_t(offset + 1)]) * weight) / 8192);
        *result = stretch(probability);
        c.cachedCell = cell * 32 + point + (weight >= 32 ? 1U : 0U);
        return true;
    }
    default:
        return false;
    }
}

quint32 ZpaqModel::squash(qint32 prediction)
{
    return tables().squash[quint32(qBound(-2048, prediction, 2047) + 2048)];
}

bool ZpaqModel::update(int index, quint32 context, quint32 c8,
                       const QVector<qint32>& predictions, quint8 bit)
{
    if (index < 0 || std::size_t(index) >= components_.size() || bit > 1) return false;
    Component& c = *components_[std::size_t(index)];
    const qint64 error = qint64(bit) * 32767 - squash(predictions[index]);
    switch (c.type) {
    case 1:
    case 5:
        return true;
    case 2: {
        const quint32 cell = c.cachedCell;
        const qint64 rate = 131072 / (2 * qint64(c.counts[cell]) + 3);
        const qint64 tableError = qint64(bit) * 32767 - (c.table[cell] >> 7);
        const qint64 delta = floorDiv(tableError * rate, 512);
        c.table[cell] = quint32(qBound<qint64>(0, qint64(c.table[cell]) + delta,
                                               (qint64(1) << 22) - 1));
        const quint32 limit = quint32(c.args[1]) * 4;
        if (c.counts[cell] < limit) ++c.counts[cell];
        return true;
    }
    case 3:
    case 8: {
        const quint8 state = c.histories[c.cachedCell];
        c.histories[c.cachedCell] = historyTable().index(nextHistory(historyTable().state(state), bit));
        if (c.type == 3) {
            const qint64 cmError = qint64(bit) * 32767 - (c.table[state] >> 8);
            c.table[state] = quint32(qBound<qint64>(0, qint64(c.table[state]) + floorDiv(cmError, 4),
                                                    (qint64(1) << 23) - 1));
        } else {
            const quint8 j = c.args[1];
            if (j >= predictions.size()) return false;
            const std::size_t offset = std::size_t(state) * 2;
            c.weights[offset] = clamp512k(qint64(c.weights[offset]) +
                                          roundDiv(error * predictions[j], 8192));
            c.weights[offset + 1] = clamp512k(qint64(c.weights[offset + 1]) + roundDiv(error, 32));
        }
        Q_UNUSED(context);
        Q_UNUSED(c8);
        return true;
    }
    case 4: {
        if (c.matchBit != bit) c.length = 0;
        const quint64 mask = quint64(c.buffer.size() - 1);
        quint8& output = c.buffer[std::size_t(c.position & mask)];
        output = quint8(output * 2 + bit);
        if (++c.bitPosition == 8) {
            ++c.position;
            c.bitPosition = 0;
            if (!c.length) {
                c.offset = quint32((c.position - c.indexes[c.cachedCell]) & mask);
                if (c.offset) {
                    while (c.length < 255) {
                        const quint64 left = (c.position - c.length - 1) & mask;
                        const quint64 right = (c.position - c.length - c.offset - 1) & mask;
                        if (c.buffer[std::size_t(left)] != c.buffer[std::size_t(right)]) break;
                        ++c.length;
                    }
                }
            } else if (c.length < 255) ++c.length;
            c.indexes[c.cachedCell] = quint32(c.position);
        }
        return true;
    }
    case 6: {
        const quint8 j = c.args[1], k = c.args[2], rate = c.args[3];
        const qint64 deltaError = floorDiv(error * rate, 32);
        const qint64 gradient = roundDiv(deltaError * (predictions[j] - predictions[k]), 8192);
        c.weights[c.cachedCell] = qint32(qBound<qint64>(0,
            qint64(c.weights[c.cachedCell]) + gradient, qint64(65535)));
        return true;
    }
    case 7: {
        const quint8 first = c.args[1], m = c.args[2], rate = c.args[3];
        const qint64 scaledError = floorDiv(error * rate, 16);
        for (quint8 j = 0; j < m; ++j) {
            qint32& weight = c.weights[std::size_t(c.cachedCell) * m + j];
            const qint64 adjustment = roundDiv(scaledError * predictions[first + j], 8192);
            weight = clamp512k(qint64(weight) + adjustment);
        }
        Q_UNUSED(context);
        Q_UNUSED(c8);
        return true;
    }
    case 9: {
        const quint32 cell = c.cachedCell;
        const qint64 rate = 131072 / (2 * qint64(c.counts[cell]) + 3);
        const qint64 tableError = qint64(bit) * 32767 - (c.table[cell] >> 7);
        const qint64 delta = floorDiv(tableError * rate, 512);
        c.table[cell] = quint32(qBound<qint64>(0, qint64(c.table[cell]) + delta,
                                               (qint64(1) << 22) - 1));
        const quint32 limit = quint32(c.args[3]) * 4;
        if (c.counts[cell] < limit) ++c.counts[cell];
        return true;
    }
    default:
        return false;
    }
}

} // namespace peare

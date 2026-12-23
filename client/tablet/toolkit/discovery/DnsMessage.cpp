#include "DnsMessage.h"
#include <optional>

namespace {

// RFC 6762 section 17 caps messages at 9000 bytes.
constexpr qsizetype largestResponse = 9000;
constexpr qsizetype largestQuery = 1472;
constexpr quint32 internetClass = 1;
constexpr quint32 cacheFlushBit = 0x8000;

// Reads message[at, end); any overrun or malformed field sets failed.
struct Cursor {
    const QByteArray &message;
    qsizetype at;
    qsizetype end;
    bool failed = false;

    QByteArrayView take(qsizetype size) {
        if (size > end - at) {
            failed = true;
            return {};
        }
        at += size;
        return QByteArrayView(message).sliced(at - size, size);
    }

    quint32 number(int bytes) {
        quint32 value = 0;
        for (const char byte : take(bytes))
            value = value << 8 | static_cast<uchar>(byte);
        return value;
    }

    // Compression pointers must point strictly backwards.
    DnsName name() {
        DnsName name;
        qsizetype start = at;
        std::optional<qsizetype> resume;
        quint32 length = 0;
        do {
            length = number(1);
            if (length >= 0xC0) {
                const qsizetype target = (length & 0x3F) << 8 | number(1);
                if (!resume) resume = at;
                if (target >= start) failed = true;
                at = start = target;
            } else {
                name.wire += static_cast<char>(length);
                name.wire += take(length);
                if (length > 63 || name.wire.size() > 255) failed = true;
            }
        } while (length && !failed);
        at = resume.value_or(at);
        return name;
    }

    DnsText text() {
        const qsizetype start = at;
        while (at < end && !failed)
            take(number(1));
        return {message.mid(start, at - start)};
    }

    // Empty for a record of another type or class.
    std::optional<DnsRecord> record() {
        DnsRecord record;
        record.name = name();
        const quint32 type = number(2);
        const quint32 recordClass = number(2);
        record.ttl = number(4);
        record.cacheFlush = recordClass & cacheFlushBit;
        const qsizetype size = number(2);
        Cursor data{message, at, at + size};
        take(size);
        if (failed || (recordClass & ~cacheFlushBit) != internetClass) return {};
        switch (static_cast<DnsType>(type)) {
        case DnsType::Address: record.data = QHostAddress(data.number(4)); break;
        case DnsType::Pointer: record.data = DnsPointer{data.name()}; break;
        case DnsType::Text: record.data = data.text(); break;
        case DnsType::Service: {
            data.number(4); // Priority and weight.
            const auto port = static_cast<quint16>(data.number(2));
            record.data = DnsService{data.name(), port};
            break;
        }
        default: return {};
        }
        failed = data.failed || data.at != data.end;
        return record;
    }
};

QByteArray bigEndian(quint16 value) { return QByteArray(1, static_cast<char>(value >> 8)) + static_cast<char>(value); }

} // namespace

QByteArray DnsText::value(QByteArrayView key) const {
    for (qsizetype at = 0; at < strings.size();) {
        const auto length = static_cast<uchar>(strings.at(at));
        const QByteArray string = strings.mid(at + 1, length);
        const qsizetype separator = string.indexOf('=');
        const QByteArray name = separator < 0 ? string : string.left(separator);
        if (name.compare(key, Qt::CaseInsensitive) == 0) return string.mid(name.size() + 1);
        at += 1 + length;
    }
    return {};
}

QList<DnsRecord> parseResponse(const QByteArray &datagram) {
    if (datagram.size() > largestResponse) return {};
    Cursor cursor{datagram, 0, datagram.size()};
    cursor.number(2); // ID.
    const quint32 flags = cursor.number(2);
    const quint32 questions = cursor.number(2);
    const quint32 records = cursor.number(2) + cursor.number(2) + cursor.number(2);
    // A response bit, with zero opcode and response code.
    if ((flags & 0xF80F) != 0x8000) return {};
    for (quint32 i = 0; i < questions && !cursor.failed; ++i) {
        cursor.name();
        cursor.number(4);
    }
    QList<DnsRecord> result;
    for (quint32 i = 0; i < records && !cursor.failed; ++i)
        if (const auto record = cursor.record()) result.append(*record);
    return cursor.failed ? QList<DnsRecord>() : result;
}

QByteArray buildQuery(const QList<DnsQuestion> &questions) {
    constexpr qsizetype headerSize = 12;
    QByteArray body;
    quint16 count = 0;
    for (const DnsQuestion &question : questions) {
        const QByteArray encoded =
            question.name.wire + bigEndian(static_cast<quint16>(question.type)) + bigEndian(internetClass);
        if (headerSize + body.size() + encoded.size() > largestQuery) break;
        body += encoded;
        ++count;
    }
    return QByteArray(4, '\0') + bigEndian(count) + QByteArray(6, '\0') + body;
}

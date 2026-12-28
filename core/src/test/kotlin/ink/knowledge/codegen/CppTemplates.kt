package ink.knowledge.codegen

internal val PRELUDE =
    """
    #include <QtCore/QJsonArray>
    #include <QtCore/QJsonDocument>
    #include <QtCore/QJsonObject>
    #include <QtCore/QJsonValue>
    #include <QtCore/QStringList>

    namespace api {
    namespace {
    struct Reader {
        QStringList path;
        QString error;
        bool fail(const QString &reason) {
            const QString at = path.join("");
            error = (at.startsWith('.') ? at.mid(1) : at.isEmpty() ? "$" : at) + ": " + reason;
            return false;
        }
    };

    bool read(Reader &r, const QJsonValue &json, QString &out) {
        if (!json.isString()) return r.fail("expected string");
        out = json.toString();
        return true;
    }
    bool read(Reader &r, const QJsonValue &json, bool &out) {
        if (!json.isBool()) return r.fail("expected boolean");
        out = json.toBool();
        return true;
    }
    bool read(Reader &r, const QJsonValue &json, double &out) {
        if (!json.isDouble()) return r.fail("expected number");
        out = json.toDouble();
        return true;
    }
    bool read(Reader &r, const QJsonValue &json, qint64 &out) {
        if (!json.isDouble() || json.toDouble() != double(json.toInteger())) return r.fail("expected integer");
        out = json.toInteger();
        return true;
    }
    bool read(Reader &r, const QJsonValue &json, int &out) {
        qint64 value = 0;
        if (!read(r, json, value)) return false;
        if (value != int(value)) return r.fail("integer out of range");
        out = int(value);
        return true;
    }
    template <typename T>
    bool lookup(Reader &r, const QJsonValue &json, const std::map<QString, T> &values, T &out) {
        const auto found = values.find(json.toString());
        if (!json.isString()) return r.fail("expected string");
        if (found == values.end()) return r.fail("unknown value \"" + json.toString() + "\"");
        out = found->second;
        return true;
    }
    """.trimIndent() + "\n"

internal val CONTAINERS =
    """
    template <typename T> struct IsOptional : std::false_type {};
    template <typename T> struct IsOptional<std::optional<T>> : std::true_type {};

    template <typename T> bool read(Reader &r, const QJsonValue &json, std::optional<T> &out) {
        if (json.isNull() || json.isUndefined()) { out.reset(); return true; }
        out.emplace();
        return read(r, json, *out);
    }
    template <typename T> bool read(Reader &r, const QJsonValue &json, std::vector<T> &out) {
        if (!json.isArray()) return r.fail("expected array");
        const QJsonArray array = json.toArray();
        out.resize(array.size());
        for (qsizetype i = 0; i < array.size(); ++i) {
            r.path.append(QString("[%1]").arg(i));
            if (!read(r, array[i], out[i])) return false;
            r.path.removeLast();
        }
        return true;
    }
    template <typename T> bool read(Reader &r, const QJsonValue &json, std::map<QString, T> &out) {
        if (!json.isObject()) return r.fail("expected object");
        const QJsonObject object = json.toObject();
        for (auto it = object.begin(); it != object.end(); ++it) {
            r.path.append("[\"" + it.key() + "\"]");
            if (!read(r, it.value(), out[it.key()])) return false;
            r.path.removeLast();
        }
        return true;
    }
    template <typename T> bool field(Reader &r, const QJsonObject &object, const char *name, T &out) {
        r.path.append(QString(".") + name);
        if (!object.contains(QLatin1String(name)) && !IsOptional<T>::value) return r.fail("missing");
        if (!read(r, object.value(QLatin1String(name)), out)) return false;
        r.path.removeLast();
        return true;
    }
    // Absent from a sender older than the field, as in a cached body.
    template <typename T> bool collection(Reader &r, const QJsonObject &object, const char *name, T &out) {
        return !object.contains(QLatin1String(name)) || field(r, object, name, out);
    }
    template <typename Subtype, typename Sealed> bool readAs(Reader &r, const QJsonValue &json, Sealed &out) {
        Subtype value;
        if (!read(r, json, value)) return false;
        out = std::move(value);
        return true;
    }
    """.trimIndent() + "\n"

internal val ENTRY =
    """

    template <typename T> std::optional<T> parse(const QByteArray &json, QString *error) {
        QJsonParseError syntax;
        const QJsonDocument document = QJsonDocument::fromJson(json, &syntax);
        Reader reader;
        T value;
        if (syntax.error != QJsonParseError::NoError) reader.fail(syntax.errorString());
        else if (read(reader, document.isArray() ? QJsonValue(document.array()) : QJsonValue(document.object()), value))
            return value;
        if (error) *error = reader.error;
        return std::nullopt;
    }
    """.trimIndent() + "\n"

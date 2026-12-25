#pragma once
#include "ApiModels.h"
#include "QueryClient.h"
#include <QtCore/QHash>
#include <QtCore/QObject>
#include <QtCore/QVariantMap>
#include <QtQml/qqmlregistration.h>

// Conflicts from the {"conflict", id} query, {id, path, hash, base, current, proposed}, and the decisions sent on them.
class ConflictStore : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Created in main.cpp")
    // Conflicts with a decision being sent.
    Q_PROPERTY(QStringList sending READ sending NOTIFY sendingChanged)
public:
    enum class Choice { KeepCurrent, ApplyMine, Edit };
    Q_ENUM(Choice)
    ConflictStore(HttpClient *http, QueryClient &client, int retryDelayMs = 1000, QObject *parent = nullptr);
    QStringList sending() const { return m_sending; }
    // Decides the comparison shown; replacement is the text an Edit writes.
    Q_INVOKABLE void resolve(const QVariantMap &conflict, Choice choice, const QString &replacement = {});
signals:
    void sendingChanged();
    void resolved(const QString &id);
    // The note changed since the comparison; this one needs a new decision.
    void changed(const QString &id, const QVariantMap &conflict);
    void failed(const QString &id, const QString &error);
private:
    void send(const QString &id, const QString &path, int failures);
    void settle(const QString &id, const QString &path, const HttpResponse &response);
    HttpClient *m_http;
    QueryClient &m_client;
    int m_retryDelayMs;
    QStringList m_sending;
    // Each conflict's unacknowledged decision; repeating it repeats its request ID.
    QHash<QString, api::ConflictResolution> m_decisions;
};

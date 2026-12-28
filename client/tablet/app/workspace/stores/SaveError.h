#pragma once
#include "HttpClient.h"
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonValue>

// Why core did not save a file.
inline QString errorOf(const HttpResponse &response) {
    if (!response.error.isEmpty()) return response.error;
    const QString message = QJsonDocument::fromJson(response.body)["message"].toString();
    return message.isEmpty() ? QString("HTTP %1").arg(response.status) : message;
}

// Another program was writing; any other conflict is final.
inline bool isBusy(const HttpResponse &response) {
    return response.error.isEmpty() && response.status == 409 && errorOf(response).contains("send it again");
}

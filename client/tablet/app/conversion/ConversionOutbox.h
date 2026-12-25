#pragma once
#include "HttpClient.h"
#include "InkStore.h"
#include <QtCore/QDeadlineTimer>
#include <QtCore/QTimer>
#include <map>

// Sends one note's submissions to core and records the answers.
// The ink state alone names the next step, so a restart resumes it.
class ConversionOutbox : public QObject {
    Q_OBJECT
public:
    // Deleted with ink; http must outlive it.
    ConversionOutbox(HttpClient &http, InkStore &ink);
    // Skips every wait, as once core is reachable again.
    void hurry();
private:
    // Whether a submission is with core, else when it goes next.
    struct Turn {
        bool inFlight = false;
        int retryMs = 1000;
        QDeadlineTimer next;
    };
    void wake();
    void advance();
    void send(const SubmissionId &request);
    void receive(const SubmissionId &request, const HttpResponse &response);
    void wait(const SubmissionId &request, bool answered);
    HttpClient &m_http;
    InkStore &m_ink;
    std::map<SubmissionId, Turn> m_turns;
    QTimer m_timer;
};

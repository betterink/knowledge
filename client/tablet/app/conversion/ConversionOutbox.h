#pragma once
#include "HttpClient.h"
#include "InkStore.h"
#include <QtCore/QDeadlineTimer>
#include <QtCore/QTimer>
#include <map>
#include <variant>
#include <vector>

// Sends one note's submissions and accepted edits to core and records the answers.
// The ink state alone names the next step, so a restart resumes it.
class ConversionOutbox : public QObject {
    Q_OBJECT
public:
    // Deleted with ink; http must outlive it.
    ConversionOutbox(HttpClient &http, InkStore &ink);
    // Skips every wait, as once core is reachable again.
    void hurry();
private:
    // What core has yet to settle.
    using Owed = std::variant<SubmissionId, ProposalId>;
    // Whether an owed item is with core, else when it goes next.
    struct Turn {
        bool inFlight = false;
        int retryMs = 1000;
        QDeadlineTimer next;
    };
    void wake();
    void advance();
    std::vector<Owed> owed() const;
    void send(const SubmissionId &request);
    void send(const ProposalId &proposal);
    void receive(const SubmissionId &request, const HttpResponse &response);
    void receive(const ProposalId &proposal, const HttpResponse &response);
    void wait(const Owed &owed, bool answered);
    HttpClient &m_http;
    InkStore &m_ink;
    std::map<Owed, Turn> m_turns;
    QTimer m_timer;
};

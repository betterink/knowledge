#pragma once
#include "HttpClient.h"
#include "InkStore.h"
#include <QtCore/QDeadlineTimer>
#include <QtCore/QTimer>
#include <map>
#include <variant>
#include <vector>

class FileInkStates;
class VaultEvents;

// Sends one note's submissions and accepted edits to core and records the answers.
// Edits that only delete struck text are accepted as they arrive.
// The ink state alone names the next step, so a restart resumes it.
class ConversionOutbox : public QObject {
    Q_OBJECT
public:
    // Deleted with ink; http must outlive it.
    ConversionOutbox(HttpClient &http, InkStore &ink);
    // Gives each file's ink an outbox, first the files an earlier run left unsettled.
    static void serve(FileInkStates &files, HttpClient &http, const VaultEvents &events);
    // Ends every wait and starts the next ones short, as once core is reachable again.
    void hurry();
private:
    // What core has yet to settle.
    using Owed = std::variant<SubmissionId, ProposalId, ApplicationId>;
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
    void send(const ApplicationId &request);
    // Asks core to apply proposals, together or one alone.
    void apply(const Owed &owed, const std::vector<ProposalId> &proposals, const QString &path, const QByteArray &body);
    void receive(const SubmissionId &request, const HttpResponse &response);
    void receive(const Owed &owed, const std::vector<ProposalId> &proposals, const HttpResponse &response);
    void wait(const Owed &owed, bool answered);
    HttpClient &m_http;
    InkStore &m_ink;
    std::map<Owed, Turn> m_turns;
    QTimer m_timer;
};

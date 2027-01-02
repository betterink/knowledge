#pragma once
#include "InkStore.h"
#include "PageEvidence.h"

// Sends ink and strikes on Convert, block edits at once.
class PageConversion : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(InkStore *inkStore READ inkStore WRITE setInkStore NOTIFY countChanged REQUIRED)
    Q_PROPERTY(PageEvidence *evidence MEMBER m_evidence REQUIRED)
    Q_PROPERTY(QString notePath MEMBER m_notePath REQUIRED)
    Q_PROPERTY(QString sourceHash MEMBER m_sourceHash NOTIFY sourceChanged REQUIRED)
    Q_PROPERTY(QString source MEMBER m_source REQUIRED)
    // Ink groups and strikes that a tap would send.
    Q_PROPERTY(int count READ count NOTIFY countChanged)
public:
    explicit PageConversion(QObject *parent = nullptr);
    InkStore *inkStore() const { return m_ink; }
    void setInkStore(InkStore *ink);
    int count() const;
    // Captures the ink in view first, then queues one request.
    Q_INVOKABLE void convert();
signals:
    void countChanged();
    void sourceChanged();
    // Groups a tap left behind because the page could not show them to core.
    void leftOut(int groups);
private:
    void queue();
    void sendBlockEdits();
    InkStore *m_ink = nullptr;
    PageEvidence *m_evidence = nullptr;
    QString m_notePath, m_sourceHash, m_source;
    bool m_converting = false;
};

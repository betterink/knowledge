#pragma once
#include "InkStore.h"
#include "PageEvidence.h"

// Asks core to read a page's ink when the writer taps Convert.
class PageConversion : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(InkStore *inkStore READ inkStore WRITE setInkStore NOTIFY countChanged REQUIRED)
    Q_PROPERTY(PageEvidence *evidence MEMBER m_evidence REQUIRED)
    Q_PROPERTY(QString notePath MEMBER m_notePath REQUIRED)
    Q_PROPERTY(QString sourceHash MEMBER m_sourceHash REQUIRED)
    // Ink groups that a tap would send.
    Q_PROPERTY(int count READ count NOTIFY countChanged)
public:
    explicit PageConversion(QObject *parent = nullptr) : QObject(parent) {}
    InkStore *inkStore() const { return m_ink; }
    void setInkStore(InkStore *ink);
    int count() const;
    // Captures the ink in view first, then queues one request.
    Q_INVOKABLE void convert();
signals:
    void countChanged();
    // Groups a tap left behind because the page could not show them to core.
    void leftOut(int groups);
private:
    void queue();
    InkStore *m_ink = nullptr;
    PageEvidence *m_evidence = nullptr;
    QString m_notePath, m_sourceHash;
    bool m_converting = false;
};

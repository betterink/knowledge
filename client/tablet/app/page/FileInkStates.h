#pragma once
#include "StateStore.h"
#include <QtCore/QHash>

class FileInkStates : public QObject {
    Q_OBJECT
    QML_ELEMENT
public:
    explicit FileInkStates(QObject *parent = nullptr) : QObject(parent) {}

    Q_INVOKABLE StateStore *forFile(const QString &path) {
        auto *&state = m_files[path];
        if (!state) state = new StateStore(this);
        return state;
    }

private:
    QHash<QString, StateStore *> m_files;
};

#pragma once
#include "InkStore.h"
#include <QtCore/QHash>

class FileInkStates : public QObject {
    Q_OBJECT
    QML_ELEMENT
public:
    explicit FileInkStates(QObject *parent = nullptr) : QObject(parent) {}

    Q_INVOKABLE InkStore *forFile(const QString &path) {
        auto *&state = m_files[path];
        if (!state) state = new InkStore(this);
        return state;
    }
    // Revisions a new source must be reached from.
    QStringList outstanding(const QString &path) const {
        const InkStore *state = m_files.value(path);
        return state ? state->outstanding() : QStringList();
    }

private:
    QHash<QString, InkStore *> m_files;
};

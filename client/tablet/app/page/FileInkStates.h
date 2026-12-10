#pragma once
#include "NoteInkState.h"
#include <QtCore/QHash>

class FileInkStates : public QObject {
    Q_OBJECT
    QML_ELEMENT
public:
    explicit FileInkStates(QObject *parent = nullptr) : QObject(parent) {}

    Q_INVOKABLE NoteInkState *forFile(const QString &path) {
        auto *&state = m_files[path];
        if (!state) state = new NoteInkState(this);
        return state;
    }

private:
    QHash<QString, NoteInkState *> m_files;
};

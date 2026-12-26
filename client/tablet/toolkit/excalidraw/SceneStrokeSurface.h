#pragma once
#include "StrokeSurface.h"
#include <QtQml/qqmlregistration.h>

struct SceneStrokeSurface {
    Q_GADGET
    QML_FOREIGN(StrokeSurface)
    QML_NAMED_ELEMENT(SceneStrokeSurface)
};

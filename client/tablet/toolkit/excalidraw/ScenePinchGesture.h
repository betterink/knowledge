#pragma once
#include "PinchGesture.h"
#include <QtQml/qqmlregistration.h>

struct ScenePinchGesture {
    Q_GADGET
    QML_FOREIGN(PinchGesture)
    QML_NAMED_ELEMENT(ScenePinchGesture)
};

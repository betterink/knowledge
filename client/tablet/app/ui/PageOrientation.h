#pragma once
#include "DeviceOrientation.h"
#include <QtQml/qqmlregistration.h>

struct PageOrientation {
    Q_GADGET
    QML_FOREIGN(DeviceOrientation)
    QML_NAMED_ELEMENT(DeviceOrientation)
};

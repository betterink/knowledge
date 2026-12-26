#pragma once
#include "EpaperDisplayControl.h"
#include <QtQml/qqmlregistration.h>

struct PageDisplay {
    Q_GADGET
    QML_FOREIGN(EpaperDisplayControl)
    QML_NAMED_ELEMENT(DisplayControl)
    QML_UNCREATABLE("Made by main")
};

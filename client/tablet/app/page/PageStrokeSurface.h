#pragma once
#include "StrokeSurface.h"
#include <QtQml/qqmlregistration.h>

struct PageStrokeSurface {
    Q_GADGET
    QML_FOREIGN(StrokeSurface)
    QML_NAMED_ELEMENT(PageStrokeSurface)
};
